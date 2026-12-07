#include "genseq/json.hpp"
#include <cmath>
#include <cstdio>
#include <cerrno>
#include <cstdlib>
#include <string>
#include <unordered_map>

namespace genseq {

const Json& Json::nullValue() { static const Json n; return n; }

const Json* Json::get(std::string_view key) const {
    if (t_ != Type::Object) return nullptr;
    for (const auto& [k, v] : obj_) if (k == key) return &v;
    return nullptr;
}
Json& Json::set(std::string key, Json v) {
    t_ = Type::Object;
    for (auto& [k, x] : obj_) if (k == key) { x = std::move(v); return x; }
    obj_.emplace_back(std::move(key), std::move(v));
    return obj_.back().second;
}

static void escape(std::string& o, const std::string& s) {
    o += '"';
    for (unsigned char c : s) {
        switch (c) {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;
            case '\t': o += "\\t"; break;
            case '\r': o += "\\r"; break;
            default:
                if (c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); o += b; }
                else o += static_cast<char>(c);
        }
    }
    o += '"';
}

void Json::dumpTo(std::string& o, int indent, int depth) const {
    auto nl = [&](int d) { if (indent > 0) { o += '\n'; o.append(static_cast<std::size_t>(d * indent), ' '); } };
    switch (t_) {
        case Type::Null: o += "null"; break;
        case Type::Bool: o += b_ ? "true" : "false"; break;
        case Type::Int: o += std::to_string(i_); break;
        case Type::Double: {
            char b[32];
            if (!std::isfinite(d_)) { o += "null"; break; }   // JSON has no infinity or NaN: written so it reads back
            std::snprintf(b, sizeof b, "%.17g", d_);
            o += b;
            break;
        }
        case Type::String: escape(o, s_); break;
        case Type::Array: {
            // short arrays of scalars stay on one line
            bool flat = arr_.size() <= 32;
            for (const auto& x : arr_) if (x.isArray() || x.isObject()) flat = false;
            o += '[';
            for (std::size_t i = 0; i < arr_.size(); ++i) {
                if (i) o += flat ? ", " : ",";
                if (!flat) nl(depth + 1);
                arr_[i].dumpTo(o, indent, depth + 1);
            }
            if (!flat && !arr_.empty()) nl(depth);
            o += ']';
            break;
        }
        case Type::Object: {
            o += '{';
            for (std::size_t i = 0; i < obj_.size(); ++i) {
                if (i) o += ',';
                nl(depth + 1);
                escape(o, obj_[i].first);
                o += indent > 0 ? ": " : ":";
                obj_[i].second.dumpTo(o, indent, depth + 1);
            }
            if (!obj_.empty()) nl(depth);
            o += '}';
            break;
        }
    }
}
std::string Json::dump(int indent) const { std::string o; dumpTo(o, indent, 0); return o; }

namespace {
struct Parser {
    std::string_view s;
    std::size_t p = 0;
    std::string err;
    void ws() {
        for (;;) {
            while (p < s.size() && (s[p] == ' ' || s[p] == '\n' || s[p] == '\t' || s[p] == '\r')) ++p;
            if (p + 1 < s.size() && s[p] == '/' && s[p + 1] == '/') { while (p < s.size() && s[p] != '\n') ++p; continue; }
            break;
        }
    }
    bool fail(const char* m) {
        if (err.empty()) {
            int line = 1;
            for (std::size_t i = 0; i < p && i < s.size(); ++i) if (s[i] == '\n') ++line;
            err = std::string(m) + " at line " + std::to_string(line);
        }
        return false;
    }
    bool hex4(unsigned& cp) {
        if (p + 4 > s.size()) return false;
        cp = 0;
        for (int k = 0; k < 4; ++k) {
            const char h = s[p++];
            cp <<= 4;
            if (h >= '0' && h <= '9') cp |= static_cast<unsigned>(h - '0');
            else if (h >= 'a' && h <= 'f') cp |= static_cast<unsigned>(h - 'a' + 10);
            else if (h >= 'A' && h <= 'F') cp |= static_cast<unsigned>(h - 'A' + 10);
            else return false;
        }
        return true;
    }
    bool lit(std::string_view w) { if (s.substr(p, w.size()) == w) { p += w.size(); return true; } return false; }
    bool str(std::string& out) {
        if (p >= s.size() || s[p] != '"') return fail("expected string");
        ++p;
        while (p < s.size() && s[p] != '"') {
            char c = s[p++];
            if (c == '\\') {
                if (p >= s.size()) return fail("bad escape");
                char e = s[p++];
                switch (e) {
                    case 'n': out += '\n'; break; case 't': out += '\t'; break; case 'r': out += '\r'; break;
                    case 'b': out += '\b'; break; case 'f': out += '\f'; break;
                    case 'u': {
                        unsigned cp = 0;
                        if (!hex4(cp)) return fail("bad unicode escape");
                        if (cp >= 0xD800 && cp < 0xDC00) {               // a surrogate pair: one code point
                            unsigned lo = 0;
                            if (!(p + 1 < s.size() && s[p] == '\\' && s[p + 1] == 'u')) return fail("bad unicode escape");
                            p += 2;
                            if (!hex4(lo) || lo < 0xDC00 || lo >= 0xE000) return fail("bad unicode escape");
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        } else if (cp >= 0xDC00 && cp < 0xE000) return fail("bad unicode escape");
                        if (cp == 0) return fail("a string may not hold \\u0000");
                        if (cp >= 0x10000) {
                            out += static_cast<char>(0xF0 | (cp >> 18)); out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
                            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); out += static_cast<char>(0x80 | (cp & 0x3F));
                        } else if (cp < 0x80) out += static_cast<char>(cp);
                        else if (cp < 0x800) { out += static_cast<char>(0xC0 | (cp >> 6)); out += static_cast<char>(0x80 | (cp & 0x3F)); }
                        else { out += static_cast<char>(0xE0 | (cp >> 12)); out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); out += static_cast<char>(0x80 | (cp & 0x3F)); }
                        break;
                    }
                    case '"': case '\\': case '/': out += e; break;
                    default: return fail("bad escape");
                }
            } else out += c;
        }
        if (p >= s.size()) return fail("unterminated string");
        ++p;
        return true;
    }
    bool value(Json& out, int depth) {
        if (depth > 64) return fail("nesting too deep");
        ws();
        if (p >= s.size()) return fail("unexpected end");
        char c = s[p];
        if (c == '{') {
            ++p; out = Json::object(); ws();
            if (p < s.size() && s[p] == '}') { ++p; return true; }
            std::unordered_map<std::string, std::size_t> seen;   // keys already set: a large object parses in linear time
            for (;;) {
                ws(); std::string k;
                if (!str(k)) return false;
                ws(); if (p >= s.size() || s[p] != ':') return fail("expected ':'");
                ++p;
                Json v; if (!value(v, depth + 1)) return false;
                if (auto it = seen.find(k); it != seen.end()) out.memberValue(it->second) = std::move(v);   // the last one wins
                else { seen.emplace(k, out.size()); out.append(std::move(k), std::move(v)); }
                ws();
                if (p < s.size() && s[p] == ',') { ++p; ws(); if (p < s.size() && s[p] == '}') { ++p; return true; } continue; }
                if (p < s.size() && s[p] == '}') { ++p; return true; }
                return fail("expected ',' or '}'");
            }
        }
        if (c == '[') {
            ++p; out = Json::array(); ws();
            if (p < s.size() && s[p] == ']') { ++p; return true; }
            for (;;) {
                Json v; if (!value(v, depth + 1)) return false;
                out.push(std::move(v));
                ws();
                if (p < s.size() && s[p] == ',') { ++p; ws(); if (p < s.size() && s[p] == ']') { ++p; return true; } continue; }
                if (p < s.size() && s[p] == ']') { ++p; return true; }
                return fail("expected ',' or ']'");
            }
        }
        if (c == '"') { std::string x; if (!str(x)) return false; out = Json::string(std::move(x)); return true; }
        if (lit("true")) { out = Json::boolean(true); return true; }
        if (lit("false")) { out = Json::boolean(false); return true; }
        if (lit("null")) { out = Json::null(); return true; }
        // a number, as JSON writes one: -?digits(.digits)?([eE][+-]?digits)?
        const std::size_t st = p;
        auto digits = [&] { const std::size_t a = p; while (p < s.size() && s[p] >= '0' && s[p] <= '9') ++p; return p > a; };
        if (s[p] == '-') ++p;
        if (!digits()) return fail(p == st ? "unexpected character" : "bad number");
        bool isF = false;
        if (p < s.size() && s[p] == '.') { ++p; isF = true; if (!digits()) return fail("bad number"); }
        if (p < s.size() && (s[p] == 'e' || s[p] == 'E')) {
            ++p; isF = true;
            if (p < s.size() && (s[p] == '+' || s[p] == '-')) ++p;
            if (!digits()) return fail("bad number");
        }
        const std::string num(s.substr(st, p - st));
        errno = 0;
        if (!isF) {
            const long long v = std::strtoll(num.c_str(), nullptr, 10);
            if (errno != ERANGE) { out = Json::integer(v); return true; }
            errno = 0;                                   // too large for an integer: as a number
        }
        const double d = std::strtod(num.c_str(), nullptr);
        if (!std::isfinite(d)) return fail("number out of range");
        out = Json::number(d);
        return true;
    }
};
} // namespace

bool Json::parse(std::string_view text, Json& out, std::string* error) {
    Parser ps{text, 0, {}};
    bool ok = ps.value(out, 0);
    if (ok) { ps.ws(); if (ps.p != text.size()) ok = ps.fail("trailing characters"); }
    if (!ok && error) *error = ps.err;
    return ok;
}

} // namespace genseq
