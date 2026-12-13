#include "json.h"
#include "text.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace nexas {

static const Json kNull;
static const std::string kEmpty;
static const Json::Array kEmptyArray;
static const Json::Object kEmptyObject;

const std::string& Json::as_string() const { return type_ == Type::String ? str_ : kEmpty; }

size_t Json::size() const {
    if (type_ == Type::Array) return arr_->size();
    if (type_ == Type::Object) return obj_->size();
    return 0;
}

const Json& Json::operator[](size_t i) const {
    return type_ == Type::Array && i < arr_->size() ? (*arr_)[i] : kNull;
}

void Json::push_back(Json v) {
    if (type_ != Type::Array) {
        type_ = Type::Array;
        arr_ = std::make_shared<Array>();
    } else if (arr_.use_count() > 1) {
        arr_ = std::make_shared<Array>(*arr_); // copy on write
    }
    arr_->push_back(std::move(v));
}

const Json::Array& Json::items() const { return type_ == Type::Array ? *arr_ : kEmptyArray; }

const Json& Json::operator[](const std::string& key) const {
    if (type_ != Type::Object) return kNull;
    auto it = obj_->find(key);
    return it == obj_->end() ? kNull : it->second;
}

Json& Json::operator[](const std::string& key) {
    if (type_ != Type::Object) {
        type_ = Type::Object;
        obj_ = std::make_shared<Object>();
    } else if (obj_.use_count() > 1) {
        obj_ = std::make_shared<Object>(*obj_); // copy on write
    }
    return (*obj_)[key];
}

bool Json::has(const std::string& key) const { return type_ == Type::Object && obj_->count(key) > 0; }

const Json::Object& Json::members() const { return type_ == Type::Object ? *obj_ : kEmptyObject; }

// --- Writing ---

static void dump_string(std::string& out, const std::string& s) {
    out += '"';
    for (unsigned char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                char buf[8];
                snprintf(buf, sizeof(buf), "\\u%04x", c);
                out += buf;
            } else {
                out += static_cast<char>(c);
            }
        }
    }
    out += '"';
}

void Json::dump_to(std::string& out) const {
    switch (type_) {
    case Type::Null: out += "null"; break;
    case Type::Bool: out += bool_ ? "true" : "false"; break;
    case Type::Number: {
        char buf[32];
        if (std::isfinite(num_) && num_ == std::floor(num_) && std::fabs(num_) < 9e15)
            snprintf(buf, sizeof(buf), "%.0f", num_);
        else
            snprintf(buf, sizeof(buf), "%.17g", std::isfinite(num_) ? num_ : 0.0);
        out += buf;
        break;
    }
    case Type::String: dump_string(out, str_); break;
    case Type::Array: {
        out += '[';
        bool first = true;
        for (const auto& v : *arr_) {
            if (!first) out += ',';
            first = false;
            v.dump_to(out);
        }
        out += ']';
        break;
    }
    case Type::Object: {
        out += '{';
        bool first = true;
        for (const auto& [k, v] : *obj_) {
            if (!first) out += ',';
            first = false;
            dump_string(out, k);
            out += ':';
            v.dump_to(out);
        }
        out += '}';
        break;
    }
    }
}

std::string Json::dump() const {
    std::string out;
    dump_to(out);
    return out;
}

// --- Parsing ---

namespace {
struct Parser {
    std::string_view s;
    size_t i = 0;
    bool ok = true;

    void ws() {
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i;
    }
    bool eat(char c) {
        ws();
        if (i < s.size() && s[i] == c) { ++i; return true; }
        return false;
    }
    Json fail() { ok = false; return Json(); }

    unsigned hex4() {
        if (i + 4 > s.size()) { ok = false; return 0; }
        unsigned v = 0;
        for (int k = 0; k < 4; ++k) {
            char c = s[i++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= c - '0';
            else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
            else ok = false;
        }
        return v;
    }

    std::string string() {
        std::string out;
        ++i; // opening quote
        while (i < s.size() && s[i] != '"') {
            char c = s[i++];
            if (c != '\\') { out += c; continue; }
            if (i >= s.size()) { ok = false; break; }
            char e = s[i++];
            switch (e) {
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'u': {
                char32_t cp = hex4();
                if (cp >= 0xD800 && cp < 0xDC00 && i + 6 <= s.size() && s[i] == '\\' && s[i + 1] == 'u') {
                    i += 2;
                    char32_t lo = hex4();
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                }
                append_utf8(out, cp);
                break;
            }
            default: out += e; break;
            }
        }
        if (i >= s.size()) ok = false;
        else ++i; // closing quote
        return out;
    }

    Json value(int depth) {
        if (depth > 64) return fail();
        ws();
        if (i >= s.size()) return fail();
        char c = s[i];
        if (c == '{') {
            ++i;
            Json obj = Json::object();
            if (eat('}')) return obj;
            do {
                ws();
                if (i >= s.size() || s[i] != '"') return fail();
                std::string key = string();
                if (!eat(':')) return fail();
                obj[key] = value(depth + 1);
                if (!ok) return Json();
            } while (eat(','));
            if (!eat('}')) return fail();
            return obj;
        }
        if (c == '[') {
            ++i;
            Json arr = Json::array();
            if (eat(']')) return arr;
            do {
                arr.push_back(value(depth + 1));
                if (!ok) return Json();
            } while (eat(','));
            if (!eat(']')) return fail();
            return arr;
        }
        if (c == '"') return Json(string());
        if (s.compare(i, 4, "true") == 0) { i += 4; return Json(true); }
        if (s.compare(i, 5, "false") == 0) { i += 5; return Json(false); }
        if (s.compare(i, 4, "null") == 0) { i += 4; return Json(); }
        size_t start = i;
        while (i < s.size() && (s[i] == '-' || s[i] == '+' || s[i] == '.' || s[i] == 'e' || s[i] == 'E' ||
                                (s[i] >= '0' && s[i] <= '9')))
            ++i;
        if (i == start) return fail();
        std::string num(s.substr(start, i - start));
        return Json(std::strtod(num.c_str(), nullptr));
    }
};
} // namespace

Json Json::parse(std::string_view text, bool* ok) {
    Parser p{text};
    Json v = p.value(0);
    p.ws();
    bool good = p.ok && p.i == text.size();
    if (ok) *ok = good;
    return good ? v : Json();
}

} // namespace nexas
