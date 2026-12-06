#ifndef LJON_TOOLS_JSON_H
#define LJON_TOOLS_JSON_H

// Minimal JSON reader and writer over ljon::Value, for the command-line tool
// and the test suite. Not part of the LJON library.
//
// JSON -> Value: an integer token that fits int64 is an int, every other
// number a float; object keys stay in order (a repeated key keeps its last
// value). Value -> JSON follows specification section 10: rows are objects,
// of duplicate keys the last value is kept at the position of the first.

#include "../ljon_parser.h"

#include <stdexcept>
#include <string>
#include <string_view>

namespace ljon_json {

class Reader {
public:
    explicit Reader(std::string_view text) : s_(text) {}

    ljon::Value read() {
        ljon::Value v = value(0);
        ws();
        if (p_ != s_.size()) fail("trailing characters");
        return v;
    }

private:
    std::string_view s_;
    size_t p_ = 0;

    [[noreturn]] void fail(const std::string& msg) const {
        throw std::runtime_error("JSON: " + msg + " at offset " + std::to_string(p_));
    }

    void ws() {
        while (p_ < s_.size() && (s_[p_] == ' ' || s_[p_] == '\n' || s_[p_] == '\r' || s_[p_] == '\t')) ++p_;
    }
    char peek() {
        ws();
        if (p_ >= s_.size()) fail("unexpected end");
        return s_[p_];
    }
    void expect(char c) {
        if (peek() != c) fail(std::string("expected '") + c + "'");
        ++p_;
    }
    bool literal(std::string_view word) {
        if (s_.substr(p_, word.size()) != word) return false;
        p_ += word.size();
        return true;
    }

    static void utf8(std::string& out, uint32_t cp) {
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }

    uint32_t hex4() {
        if (p_ + 4 > s_.size()) fail("bad \\u escape");
        uint32_t cp = 0;
        for (int i = 0; i < 4; i++) {
            int d = ljon::detail::hex_digit(s_[p_++]);
            if (d < 0) fail("bad \\u escape");
            cp = (cp << 4) | static_cast<uint32_t>(d);
        }
        return cp;
    }

    std::string string() {
        expect('"');
        std::string out;
        while (true) {
            if (p_ >= s_.size()) fail("unterminated string");
            char c = s_[p_++];
            if (c == '"') return out;
            if (c != '\\') {
                out += c;
                continue;
            }
            if (p_ >= s_.size()) fail("unterminated string");
            char e = s_[p_++];
            switch (e) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    uint32_t cp = hex4();
                    if (cp >= 0xD800 && cp <= 0xDBFF && s_.substr(p_, 2) == "\\u") {
                        p_ += 2;
                        uint32_t low = hex4();
                        if (low < 0xDC00 || low > 0xDFFF) fail("bad surrogate pair");
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                    } else if (cp >= 0xD800 && cp <= 0xDFFF) {
                        fail("lone surrogate");
                    }
                    utf8(out, cp);
                    break;
                }
                default: fail("bad escape");
            }
        }
    }

    ljon::Value number() {
        size_t start = p_;
        while (p_ < s_.size() && (s_[p_] == '-' || s_[p_] == '+' || s_[p_] == '.' || s_[p_] == 'e' ||
                                  s_[p_] == 'E' || (s_[p_] >= '0' && s_[p_] <= '9'))) {
            ++p_;
        }
        std::string_view tok = s_.substr(start, p_ - start);
        using namespace ljon::detail;
        if (match_int(tok)) {
            int64_t v = 0;
            if (parse_int64(tok, v)) return ljon::Value(v);
        } else if (!match_float(tok)) {
            fail("bad number");
        }
        double d = 0;
        if (!parse_double(tok, d)) fail("number out of range");
        return ljon::Value(d);
    }

    ljon::Value value(int depth) {
        if (depth > 512) fail("nesting too deep");
        char c = peek();
        if (c == '{') {
            ++p_;
            auto obj = std::make_shared<ljon::Object>();
            if (peek() == '}') {
                ++p_;
                return ljon::Value(obj);
            }
            while (true) {
                ws();
                std::string key = string();
                expect(':');
                obj->insert(key, value(depth + 1));
                if (peek() == ',') {
                    ++p_;
                    continue;
                }
                expect('}');
                return ljon::Value(obj);
            }
        }
        if (c == '[') {
            ++p_;
            auto arr = std::make_shared<ljon::Array>();
            if (peek() == ']') {
                ++p_;
                return ljon::Value(arr);
            }
            while (true) {
                arr->push_back(value(depth + 1));
                if (peek() == ',') {
                    ++p_;
                    continue;
                }
                expect(']');
                return ljon::Value(arr);
            }
        }
        if (c == '"') return ljon::Value(string());
        if (literal("true")) return ljon::Value(true);
        if (literal("false")) return ljon::Value(false);
        if (literal("null")) return ljon::Value();
        return number();
    }
};

inline ljon::Value parse(std::string_view text) { return Reader(text).read(); }

inline void dump_string(const std::string& s, std::string& out) {
    static const char* hex = "0123456789abcdef";
    out += '"';
    for (char c : s) {
        unsigned char u = static_cast<unsigned char>(c);
        if (c == '"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else if (u < 0x20) {
            out += "\\u00";
            out += hex[u >> 4];
            out += hex[u & 0xF];
        } else out += c;
    }
    out += '"';
}

// indent < 0: compact; otherwise that many spaces per level.
inline void dump(const ljon::Value& v, std::string& out, int indent = -1, int depth = 0) {
    auto newline = [&](int d) {
        if (indent < 0) return;
        out += '\n';
        out.append(static_cast<size_t>(d * indent), ' ');
    };
    if (v.is_null()) out += "null";
    else if (v.is_bool()) out += v.as_bool() ? "true" : "false";
    else if (v.is_int()) out += std::to_string(v.as_int());
    else if (v.is_float()) out += ljon::detail::format_double(v.as_float(), true);
    else if (v.is_string()) dump_string(v.as_string(), out);
    else if (v.is_array()) {
        const ljon::Array& arr = *v.as_array();
        out += '[';
        for (size_t i = 0; i < arr.size(); i++) {
            if (i) out += ',';
            newline(depth + 1);
            dump(arr[i], out, indent, depth + 1);
        }
        if (!arr.empty()) newline(depth);
        out += ']';
    } else {
        // Of duplicate keys the last value is kept, at the position of the first.
        ljon::Object unique;
        for (const auto& [key, value] : *v.as_object()) unique.insert(key, value);
        out += '{';
        bool first = true;
        for (const auto& [key, value] : unique) {
            if (!first) out += ',';
            first = false;
            newline(depth + 1);
            dump_string(key, out);
            out += indent < 0 ? ":" : ": ";
            dump(value, out, indent, depth + 1);
        }
        if (!unique.empty()) newline(depth);
        out += '}';
    }
}

inline std::string dump(const ljon::Value& v, int indent = -1) {
    std::string out;
    dump(v, out, indent);
    return out;
}

// The JSON-model view of a value: duplicates removed as dump() does, array
// types dropped. Two values with equal views are the same JSON data.
inline ljon::Value normalize(const ljon::Value& v) {
    if (v.is_array()) {
        auto arr = std::make_shared<ljon::Array>();
        for (const auto& e : *v.as_array()) arr->push_back(normalize(e));
        return ljon::Value(arr);
    }
    if (v.is_object()) {
        auto obj = std::make_shared<ljon::Object>();
        for (const auto& [key, value] : *v.as_object()) obj->insert(key, normalize(value));
        return ljon::Value(obj);
    }
    return v;
}

} // namespace ljon_json

#endif // LJON_TOOLS_JSON_H
