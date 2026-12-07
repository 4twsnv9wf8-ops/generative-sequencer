// genseq — minimal JSON value, parser and writer for scene files (non-real-time).
#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace genseq {

class Json {
public:
    enum class Type : uint8_t { Null, Bool, Int, Double, String, Array, Object };
    Json() = default;
    static Json null() { return {}; }
    static Json boolean(bool b) { Json j; j.t_ = Type::Bool; j.b_ = b; return j; }
    static Json integer(int64_t i) { Json j; j.t_ = Type::Int; j.i_ = i; return j; }
    static Json number(double d) { Json j; j.t_ = Type::Double; j.d_ = d; return j; }
    static Json string(std::string s) { Json j; j.t_ = Type::String; j.s_ = std::move(s); return j; }
    static Json array() { Json j; j.t_ = Type::Array; return j; }
    static Json object() { Json j; j.t_ = Type::Object; return j; }

    Type type() const { return t_; }
    bool isNull() const { return t_ == Type::Null; }
    bool isBool() const { return t_ == Type::Bool; }
    bool isNumber() const { return t_ == Type::Int || t_ == Type::Double; }
    bool isInt() const { return t_ == Type::Int; }
    bool isString() const { return t_ == Type::String; }
    bool isArray() const { return t_ == Type::Array; }
    bool isObject() const { return t_ == Type::Object; }

    bool asBool(bool def = false) const { return t_ == Type::Bool ? b_ : def; }
    // A double beyond the integers saturates, and NaN gives the default: a file can never make the conversion undefined.
    int64_t asInt(int64_t def = 0) const {
        if (t_ == Type::Int) return i_;
        if (t_ != Type::Double || d_ != d_) return def;
        if (d_ >= 9.2e18) return INT64_MAX;
        if (d_ <= -9.2e18) return INT64_MIN;
        return static_cast<int64_t>(d_);
    }
    double asDouble(double def = 0) const { return t_ == Type::Double ? d_ : (t_ == Type::Int ? static_cast<double>(i_) : def); }
    const std::string& asString() const { return s_; }

    // Arrays
    std::size_t size() const { return t_ == Type::Array ? arr_.size() : (t_ == Type::Object ? obj_.size() : 0); }
    // Past the end (or not an array): null, so a short list in a file reads as missing values, never out of bounds.
    const Json& operator[](std::size_t i) const { return i < arr_.size() ? arr_[i] : nullValue(); }
    Json& push(Json v) { arr_.push_back(std::move(v)); return arr_.back(); }
    const std::vector<Json>& items() const { return arr_; }
    // Objects (insertion order preserved)
    const Json* get(std::string_view key) const;
    Json& set(std::string key, Json v);
    // For a parser that tracks its keys itself: a member appended without the search, and a member by its position.
    void append(std::string key, Json v) { t_ = Type::Object; obj_.emplace_back(std::move(key), std::move(v)); }
    Json& memberValue(std::size_t i) { return obj_[i].second; }
    const std::vector<std::pair<std::string, Json>>& members() const { return obj_; }

    std::string dump(int indent = 2) const;
    static bool parse(std::string_view text, Json& out, std::string* error = nullptr);

private:
    static const Json& nullValue();
    void dumpTo(std::string& o, int indent, int depth) const;
    Type t_ = Type::Null;
    bool b_ = false;
    int64_t i_ = 0;
    double d_ = 0;
    std::string s_;
    std::vector<Json> arr_;
    std::vector<std::pair<std::string, Json>> obj_;
};

} // namespace genseq
