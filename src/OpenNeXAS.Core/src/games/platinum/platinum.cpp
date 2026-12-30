// Platinum's files: scripts, tables, fonts and the chips its windows are made of (platinum.h).
#include "platinum.h"
#include "force.h"

#include "fnt_font.h"
#include "opcodes.h"
#include "text.h"

#include <algorithm>
#include <cstring>
#include <set>
#include <unordered_map>

namespace nexas {
namespace {

int32_t le32(const uint8_t* p) { return static_cast<int32_t>(p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24); }

void put32(std::vector<uint8_t>& out, int32_t v) {
    for (int s = 0; s < 32; s += 8) out.push_back(static_cast<uint8_t>(static_cast<uint32_t>(v) >> s));
}

// A text in a cell of a table, `size` bytes with zeros behind.
void put_text(std::vector<uint8_t>& out, const std::string& bytes, size_t size) {
    const size_t n = std::min(bytes.size(), size - 1);
    out.insert(out.end(), bytes.begin(), bytes.begin() + n);
    out.insert(out.end(), size - n, 0);
}

std::string cell(const std::vector<uint8_t>& data, size_t at, size_t size) {
    std::string s;
    for (size_t i = at; i < at + size && i < data.size() && data[i] != 0; ++i) s += static_cast<char>(data[i]);
    return s;
}

std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return s;
}

bool ends_with(const std::string& s, const char* end) {
    const size_t n = std::strlen(end);
    return s.size() >= n && s.compare(s.size() - n, n, end) == 0;
}

// The files of an archive with this ending, in the order that numbers them.
std::vector<std::string> sorted(std::vector<std::string> names, const char* ending) {
    for (auto& n : names) n = lower(n);
    names.erase(std::remove_if(names.begin(), names.end(), [&](const std::string& n) { return !ends_with(n, ending); }), names.end());
    std::sort(names.begin(), names.end());
    names.erase(std::unique(names.begin(), names.end()), names.end());
    return names;
}

// --- The scripts ---

// The instructions: a 16-bit opcode and a 32-bit value; a text's value is its length and its bytes follow.
enum : uint16_t {
    Return = 0x02, Jump = 0x05, JumpIfFalse = 0x06, JumpIfTrue = 0x07, Drop = 0x08, Text = 0x0b, Number = 0x0c, Add = 0x15,
    Local = 0x0d, Assign = 0x0f, Subtract = 0x10, Multiply = 0x11, Divide = 0x14, // BALDR FORCE
    Less = 0x1b, LessEqual = 0x1c, Greater = 0x1d, GreaterEqual = 0x1e, // 0x41c642
    Equal = 0x1f, NotEqual = 0x20, And = 0x21, Or = 0x24, Builtin = 0x400
};

struct Code {
    std::vector<uint32_t> ops, operands;
    void add(uint32_t op, uint32_t operand) { ops.push_back(op), operands.push_back(operand); }
    void add(const Code& c) {
        ops.insert(ops.end(), c.ops.begin(), c.ops.end());
        operands.insert(operands.end(), c.operands.begin(), c.operands.end());
    }
};

// What lies on the stack: the code that leaves it in R0.
struct Value {
    Code code;
    bool text = false, acts = false; // acts: a builtin is called on the way
    int local = 0, at = 0;           // the variable it is; where in the file
};

} // namespace

std::unique_ptr<ScriptProgram> parse_platinum_script(const std::string& name, const uint8_t* data, size_t size, bool force) {
    // DATA: 0, 0, the functions, the bytes of code; where each function starts in the code (-1: none); the code.
    if (size < 16) return nullptr;
    const int32_t count = le32(data + 8), length = le32(data + 12);
    if (count < 0 || length < 0 || static_cast<size_t>(count) > (size - 16) / 4) return nullptr;
    const size_t start = 16 + 4 * static_cast<size_t>(count);
    if (start + static_cast<size_t>(length) > size) return nullptr;
    const uint8_t* code = data + start;

    std::unordered_map<int, std::vector<int>> functions;
    for (int i = 0; i < count; ++i)
        if (const int at = le32(data + 16 + 4 * i); at >= 0) functions[at].push_back(i);
    std::set<int> targets;
    for (int at = 0; at + 6 <= length;) {
        const uint16_t op = static_cast<uint16_t>(code[at] | code[at + 1] << 8);
        const int32_t v = le32(code + at + 2);
        if (op == Text && (v < 0 || v > length - at - 6)) return nullptr;
        if (op == Jump || op == JumpIfFalse || (force && op == JumpIfTrue)) targets.insert(v);
        at += 6 + (op == Text ? v : 0);
    }

    auto program = std::make_unique<ScriptProgram>();
    program->name = name;
    TextEncoding encoding(false);
    std::vector<std::string> texts;
    std::vector<Value> stack;
    Code out;
    auto pop = [&] {
        Value v;
        if (!stack.empty()) v = std::move(stack.back()), stack.pop_back();
        else v.code.add(op::LoadImm, 0);
        return v;
    };
    // The end of a statement: what BALDR FORCE's compiler leaves on the stack was called all the same.
    auto statement = [&] {
        if (!force) return;
        for (const Value& v : stack)
            if (v.acts) out.add(op::Line, static_cast<uint32_t>(v.at)), out.add(v.code);
        stack.clear();
    };
    auto call = [](Value& value, const Code& first, const Code* second, uint32_t id) { // a builtin with one or two numbers
        value.acts = true;
        value.code = first;
        value.code.add(op::PushArg, 0);
        if (second) value.code.add(*second), value.code.add(op::PushArg, 0);
        value.code.add(op::Call, (second ? 2u : 1u) << 16 | id);
    };
    auto constant = [](int v) {
        Code c;
        c.add(op::LoadImm, static_cast<uint32_t>(v));
        return c;
    };
    for (int at = 0; at + 6 <= length;) {
        const uint16_t op = static_cast<uint16_t>(code[at] | code[at + 1] << 8);
        const int32_t v = le32(code + at + 2);
        if (functions.count(at) || targets.count(at)) statement();
        if (auto f = functions.find(at); f != functions.end())
            for (int number : f->second) {
                program->functions.emplace(number, static_cast<int>(out.ops.size()));
                program->function_starts.push_back(static_cast<int>(out.ops.size()));
                out.add(op::FuncStart, static_cast<uint32_t>(number));
            }
        if (targets.count(at)) out.add(op::Label41, static_cast<uint32_t>(at)), out.add(op::FwdLabel, static_cast<uint32_t>(at));
        const int here = at;
        at += 6;
        switch (op) {
        case Number:
        case Text: {
            Value value;
            value.text = op == Text;
            if (op == Text) {
                texts.push_back(cell({code + at, code + at + v}, 0, static_cast<size_t>(v)));
                encoding.add(texts.back());
                at += v;
            }
            value.code.add(op::LoadImm, static_cast<uint32_t>(op == Text ? static_cast<int32_t>(texts.size()) - 1 : v));
            stack.push_back(std::move(value));
            break;
        }
        case Drop:
            if (Value value = pop(); value.acts) {
                statement();
                out.add(op::Line, static_cast<uint32_t>(here)); // the place in the file tells which lines were read
                out.add(value.code);
            }
            break;
        case Jump:
            statement();
            out.add(op::Jump41, static_cast<uint32_t>(v));
            break;
        case JumpIfTrue: case JumpIfFalse: {
            if (op == JumpIfTrue && !force) return nullptr;
            const Value value = pop();
            statement();
            out.add(value.code);
            if (op == JumpIfTrue) out.add(op::LogicNot, 0);
            out.add(op::JumpFwdIfZero, static_cast<uint32_t>(v)); // DATA: they all go forward
            break;
        }
        case Return:
            statement();
            out.add(op::Return, 0);
            break;
        case Local: {
            if (!force) return nullptr;
            Value value;
            call(value, constant(v), nullptr, force::LocalGet);
            value.acts = false;
            value.local = v;
            stack.push_back(std::move(value));
            break;
        }
        case Assign: {
            if (!force) return nullptr;
            const Value what = pop(), where = pop();
            const Code place = constant(where.local);
            Value value;
            call(value, what.code, &place, force::LocalSet);
            value.at = here;
            stack.push_back(std::move(value));
            break;
        }
        case Subtract: case Multiply: case Divide:
            if (!force) return nullptr;
            [[fallthrough]];
        case Add: case Less: case LessEqual: case Greater: case GreaterEqual: case Equal: case NotEqual:
        case And: case Or: {
            const Value b = pop(), a = pop();
            Value value;
            value.acts = a.acts || b.acts;
            value.at = here;
            value.code = a.code;
            value.code.add(op::Push, 0);
            value.code.add(b.code);
            value.code.add(op::Pop, 1);
            // R1 is the left side here.
            value.code.add(op == Add ? op::Add : op == Subtract ? op::Sub : op == Multiply ? op::Mul : op == Divide ? op::Div : op == Less ? op::CmpGt : op == LessEqual ? op::CmpGe : op == Greater ? op::CmpLt
                           : op == GreaterEqual ? op::CmpLe : op == Equal ? op::CmpEq : op == NotEqual ? op::CmpNe : op == And ? op::LogicAnd : op::LogicOr, 0);
            stack.push_back(std::move(value));
            break;
        }
        default: {
            if (op < Builtin || v < 0 || v > 32) return nullptr;
            std::vector<Value> args(static_cast<size_t>(v));
            for (int i = v - 1; i >= 0; --i) args[i] = pop();
            Value value;
            value.acts = true;
            value.at = here;
            for (const Value& a : args) {
                value.code.add(a.code);
                value.code.add(op::PushArg, a.text ? 1 : 0);
            }
            value.code.add(op::Call, static_cast<uint32_t>(v) << 16 | (op - Builtin));
            // BALDR FORCE: a choice's line goes into the flag of the first argument, the answer of the title and its kind
            // into force::Result.
            const int id = op - Builtin;
            const bool chosen = id == 0x58 || id == 0x5b, answered = id == 0x02 || id == 0x04 || id == 0x18;
            if (force && ((chosen && !args.empty()) || answered)) {
                value.code.add(op::Push, 0);
                value.code.add(chosen ? args[0].code : constant(force::Result));
                value.code.add(op::PushArg, 0);
                value.code.add(op::Pop, 0);
                value.code.add(op::PushArg, 0);
                value.code.add(op::Call, 2u << 16 | 0x61);
            }
            if (!force && op == Builtin + 0x2c && !args.empty()) { // a choice: its line goes into the flag of the first argument
                value.code.add(op::Push, 0);
                value.code.add(args[0].code);
                value.code.add(op::PushArg, 0);
                value.code.add(op::Pop, 0);
                value.code.add(op::PushArg, 0);
                value.code.add(op::Call, 2u << 16 | 0x0f);
            }
            stack.push_back(std::move(value));
            break;
        }
        }
    }
    out.add(op::Return, 0);
    program->ops = std::move(out.ops);
    program->operands = std::move(out.operands);
    for (const auto& t : texts) program->strings.push_back(encoding.decode(t));
    return program;
}

std::unique_ptr<ScriptProgram> platinum_front_script() {
    auto program = std::make_unique<ScriptProgram>();
    program->name = "System.bin";
    auto add = [&](uint32_t op, uint32_t operand) { program->ops.push_back(op), program->operands.push_back(operand); };
    auto function = [&](int number) {
        program->functions.emplace(number, static_cast<int>(program->ops.size()));
        program->function_starts.push_back(static_cast<int>(program->ops.size()));
        add(op::FuncStart, static_cast<uint32_t>(number));
    };
    // 0x40db50: the maker's name comes out of the black and goes into the white, then the film.
    program->strings = {"Giga.bmp"};
    function(0);
    add(op::LoadImm, 0), add(op::PushArg, 1), add(op::Call, 1u << 16 | 0x12);
    add(op::Call, 0x14);
    add(op::LoadImm, 96), add(op::PushArg, 0), add(op::Call, 1u << 16 | 0x2d);
    add(op::Call, 0x17);
    add(op::Call, 0x13);
    add(op::Call, platinum::PlayOpening);
    function(1);
    add(op::Call, platinum::ShowTitle);
    add(op::Return, 0);
    return program;
}

// --- The tables ---

std::vector<uint8_t> platinum_table(const std::string& name,
                                    const std::function<std::vector<std::string>(const std::string&)>& files,
                                    const std::function<std::optional<std::vector<uint8_t>>(const std::string&)>& read) {
    std::vector<uint8_t> out;
    // The scripts name the pictures by their files: the pictures of the backgrounds, then those of the events.
    std::vector<std::string> pictures = sorted(files("bg"), ".bmp");
    for (auto& n : sorted(files("visual"), ".bmp")) pictures.push_back(n);
    if (name == "VisualInfo.dat") {
        for (const auto& n : pictures) {
            for (int i = 0; i < 3; ++i) put32(out, 255);
            put_text(out, n, 64);
            put_text(out, "", 64);
            put32(out, 0), put32(out, 0);
        }
    } else if (name == "StandInfo.dat") {
        for (const auto& n : sorted(files("stand"), ".ani")) {
            put32(out, 0);
            put_text(out, "", 64), put_text(out, "", 64), put_text(out, n, 64), put_text(out, "", 64);
            put32(out, 0), put32(out, 0);
        }
    } else if (name == "BGMInfo.dat") {
        // 36 bytes: the file, and where it goes on after its end in 1/100 s (0x4173a0), -1 = it ends.
        const auto table = read("BGMInfo.dat");
        for (size_t at = 0; table && at + 36 <= table->size(); at += 36) {
            const std::string file = cell(*table, at, 32);
            int32_t loop = le32(&(*table)[at + 32]);
            if (loop > 0) {
                const auto wave = read(sjis_to_utf8(file));
                const int64_t rate = wave && wave->size() > 28 ? le32(&(*wave)[24]) : 44100;
                loop = static_cast<int32_t>(loop * rate / 100);
            }
            put_text(out, file, 64);
            put_text(out, "", 64);
            put32(out, loop);
            put32(out, 100);
        }
    } else if (name == "CGInfo.dat") {
        const auto table = read("CGInfo.dat");
        for (size_t at = 0; table && at + 32 <= table->size(); at += 32) {
            const std::string file = lower(cell(*table, at, 32));
            const auto it = std::find(pictures.begin(), pictures.end(), file);
            put32(out, file.empty() || it == pictures.end() ? -1 : static_cast<int32_t>(it - pictures.begin()));
        }
    } else if (name == "SceneInfo.dat") {
        for (int row = 0; row < platinum::Scenes; ++row)
            for (int i = 0; i < 16; ++i) put32(out, i == 0 ? row : -1);
    }
    return out;
}

int platinum::option_default(int option) {
    // 0x405110: what the settings go back to.
    static constexpr int colours[Colours] = {0x80ffff, 0xa0a0ff, 0xff4080, 0xff8040, 0x00ff80, 0xffc000, 0xffffff, 0xa0a0a0};
    if (option >= FirstColour && option < FirstColour + Colours) return colours[option - FirstColour];
    switch (option) {
    case RightClick: return 1;
    case WindowColour: return 0x0000ff;
    case WindowAlpha: return 128;
    case TextSize: return 1;
    case TextDecoration: return 2;
    case TextGradation: return 2;
    case TextSpeed: return 1;
    default: return 0;
    }
}

// --- The fonts ---

std::unique_ptr<PlatinumFont> PlatinumFont::parse(std::vector<uint8_t> data) {
    // 0x41a870: "FNT", the name of the system's font, at 36 the width of a letter of one byte, the height and the size of
    // the glyphs; 256 offsets for one byte, 8192 for the first bytes 0x80-0x9f, 8192 for 0xe0-0xff; the glyphs.
    constexpr size_t Head = 48, Tables = 1024 + 2 * 32768;
    if (data.size() < Head + Tables || std::memcmp(data.data(), "FNT", 4) != 0) return nullptr;
    auto font = std::make_unique<PlatinumFont>();
    font->width_ = le32(&data[36]);
    font->height_ = le32(&data[40]);
    if (font->width_ <= 0 || font->width_ > 64 || font->height_ <= 0 || font->height_ > 64) return nullptr;
    font->data_ = std::move(data);
    return font;
}

// Each character's bytes in Shift-JIS, first byte high.
static const std::unordered_map<char32_t, int>& codes() {
    static const std::unordered_map<char32_t, int> numbers = [] {
        std::unordered_map<char32_t, int> m;
        auto put = [&](const std::string& bytes, int code) {
            const std::u32string c = utf8_to_utf32(sjis_to_utf8(bytes));
            if (c.size() == 1 && c[0] != 0xfffd) m.emplace(c[0], code);
        };
        for (int c = 0x20; c < 0xe0; ++c)
            if (c < 0x7f || c > 0xa0) put(std::string(1, static_cast<char>(c)), c);
        for (int lead = 0x81; lead < 0xfd; ++lead) {
            if (lead == 0xa0) lead = 0xe0;
            for (int t = 0x40; t < 0xfd; ++t)
                if (t != 0x7f) put({static_cast<char>(lead), static_cast<char>(t)}, lead << 8 | t);
        }
        return m;
    }();
    return numbers;
}

int sjis_code(char32_t c) {
    const auto it = codes().find(c);
    return it != codes().end() ? it->second : -1;
}

static int bytes_of(char32_t c) { return c < 0x80 || (c >= 0xff61 && c <= 0xff9f) ? 1 : 2; }

int platinum_text_bytes(const std::string& utf8) {
    int n = 0;
    for (char32_t c : utf8_to_utf32(utf8)) n += bytes_of(c);
    return n;
}

std::vector<uint8_t> PlatinumFont::draw(const std::string& text, uint32_t rgb, int decoration, int gradation) const {
    const int w = std::max(1, platinum_text_bytes(text) * width_), h = height_;
    std::vector<uint8_t> out(static_cast<size_t>(w) * h * 4);
    // 0x41ace0: 64 less and 64 more of each colour; 0x4241f0 from the first to the second, 0x424770 there and back.
    std::vector<std::array<uint8_t, 3>> rows(h);
    for (int y = 0; y < h; ++y)
        for (int i = 0; i < 3; ++i) {
            const int c = static_cast<int>(rgb >> (16 - 8 * i) & 0xff), dark = std::max(0, c - 64), light = std::min(255, c + 64);
            const int part = gradation == 1 ? y : 2 * std::min(y, h - y);
            rows[y][i] = static_cast<uint8_t>(gradation == 0 ? c : dark + (light - dark) * part / h);
        }
    constexpr size_t Table = 48, Glyphs = Table + 1024 + 2 * 32768;
    int x = 0;
    for (char32_t c : utf8_to_utf32(text)) {
        const int cells = width_ * bytes_of(c);
        const auto it = codes().find(c);
        if (it != codes().end()) {
            const int code = it->second, lead = code >> 8;
            const size_t entry = lead == 0 ? code : lead < 0xa0 ? 256 + code - 0x8000 : 256 + 8192 + code - 0xe000;
            const size_t from = Glyphs + static_cast<uint32_t>(le32(&data_[Table + 4 * entry])), stride = (cells + 3) / 4;
            for (int y = 0; y < h && from + stride * (y + 1) <= data_.size(); ++y)
                for (int gx = 0; gx < cells; ++gx) {
                    const int level = data_[from + stride * (h - 1 - y) + gx / 4] >> (gx % 4 * 2) & 3;
                    uint8_t* d = &out[(static_cast<size_t>(y) * w + x + gx) * 4];
                    if (level == 3) {
                        std::copy(rows[y].begin(), rows[y].end(), d);
                        d[3] = 255;
                    } else if (decoration == 2 ? level != 0 : decoration == 1 && (level & 2)) { // the edge, the shadow
                        d[0] = d[1] = d[2] = 1;
                        d[3] = 255;
                    }
                }
        }
        x += cells;
    }
    return rgba_png(out, w, h);
}

// --- The windows ---

std::vector<uint8_t> platinum_window(const std::vector<uint8_t>& chips, int shape, int frame, int w, int h, uint32_t rgb, int alpha) {
    if (chips.size() < 54 || w <= 0 || h <= 0 || w > 1024 || h > 1024) return {};
    const int cw = le32(&chips[18]), ch = le32(&chips[22]);
    const size_t from = static_cast<uint32_t>(le32(&chips[10])), stride = (static_cast<size_t>(cw) * 3 + 3) & ~size_t{3};
    if (cw <= 0 || ch <= 0 || from + stride * ch > chips.size() || (chips[28] | chips[29] << 8) != 24) return {};
    std::vector<uint8_t> out(static_cast<size_t>(w) * h * 4);
    const int ox = 208 * (frame & 1), oy = 80 * (frame >> 1);
    // Black is clear; what is magenta becomes the window's colour (0x40d1d0).
    auto put = [&](int sx, int sy, int sw, int sh, int dx, int dy) {
        for (int y = 0; y < sh; ++y)
            for (int x = 0; x < sw; ++x) {
                const int px = ox + sx + x, py = oy + sy + y;
                if (px >= cw || py >= ch || dx + x < 0 || dy + y < 0 || dx + x >= w || dy + y >= h) continue;
                const uint8_t* s = &chips[from + stride * (ch - 1 - py) + static_cast<size_t>(px) * 3];
                uint8_t* d = &out[(static_cast<size_t>(dy + y) * w + dx + x) * 4];
                if (s[2] == 255 && s[1] == 0 && s[0] == 255) {
                    for (int i = 0; i < 3; ++i) d[i] = static_cast<uint8_t>(rgb >> (16 - 8 * i));
                    d[3] = static_cast<uint8_t>(std::clamp(alpha, 0, 255));
                } else {
                    d[0] = s[2], d[1] = s[1], d[2] = s[0];
                    d[3] = (s[0] | s[1] | s[2]) == 0 ? 0 : 255;
                }
            }
    };
    if (shape == 0) {
        for (int y = 16; y < h - 16; y += 16)
            for (int x = 16; x < w - 16; x += 16) put(96, 48, 16, 16, x, y);
        for (int x = 16; x < w - 16; x += 16) put(96, 32, 16, 16, x, 0), put(96, 64, 16, 16, x, h - 16);
        for (int y = 16; y < h - 16; y += 16) put(80, 48, 16, 16, 0, y), put(112, 48, 16, 16, w - 16, y);
        put(80, 32, 16, 16, 0, 0), put(112, 32, 16, 16, w - 16, 0);
        put(80, 64, 16, 16, 0, h - 16), put(112, 64, 16, 16, w - 16, h - 16);
    } else if (shape <= 2) {
        const int left = shape == 1 ? 0 : 128;
        for (int x = 32; x < w - 32; x += 16) put(left + 32, 32, 16, 48, x, 0);
        put(left, 32, 32, 48, 0, 0), put(left + 48, 32, 32, 48, w - 32, 0);
    } else {
        const int button = shape - 3;
        put(button == 0 ? 0 : 16 + 32 * button, 0, button == 0 ? 48 : 32, 32, 0, 0);
    }
    return rgba_png(out, w, h);
}

} // namespace nexas
