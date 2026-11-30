#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace nexas {

// Minimal JSON value for saves and the UI query API (UTF-8 strings, numbers as double).
class Json {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };
    using Array = std::vector<Json>;
    using Object = std::map<std::string, Json>;

    Json() = default;
    Json(std::nullptr_t) {}
    Json(bool b) : type_(Type::Bool), bool_(b) {}
    Json(int v) : type_(Type::Number), num_(v) {}
    Json(int64_t v) : type_(Type::Number), num_(static_cast<double>(v)) {}
    Json(double v) : type_(Type::Number), num_(v) {}
    Json(const char* s) : type_(Type::String), str_(s) {}
    Json(std::string s) : type_(Type::String), str_(std::move(s)) {}
    Json(Array a) : type_(Type::Array), arr_(std::make_shared<Array>(std::move(a))) {}
    Json(Object o) : type_(Type::Object), obj_(std::make_shared<Object>(std::move(o))) {}

    static Json array() { return Json(Array{}); }
    static Json object() { return Json(Object{}); }
    static Json parse(std::string_view text, bool* ok = nullptr);

    Type type() const { return type_; }
    bool is_null() const { return type_ == Type::Null; }
    bool is_array() const { return type_ == Type::Array; }
    bool is_object() const { return type_ == Type::Object; }

    bool as_bool(bool fallback = false) const { return type_ == Type::Bool ? bool_ : fallback; }
    double as_double(double fallback = 0) const { return type_ == Type::Number ? num_ : fallback; }
    int as_int(int fallback = 0) const { return type_ == Type::Number ? static_cast<int>(num_) : fallback; }
    const std::string& as_string() const;

    // Arrays
    size_t size() const;
    const Json& operator[](size_t i) const;
    void push_back(Json v);
    const Array& items() const;

    // Objects
    const Json& operator[](const std::string& key) const;
    Json& operator[](const std::string& key); // inserts (turns null into an object)
    bool has(const std::string& key) const;
    const Object& members() const;

    std::string dump() const;

private:
    void dump_to(std::string& out) const;

    Type type_ = Type::Null;
    bool bool_ = false;
    double num_ = 0;
    std::string str_;
    std::shared_ptr<Array> arr_;
    std::shared_ptr<Object> obj_;
};

} // namespace nexas
