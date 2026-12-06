#ifndef LJON_PARSER_H
#define LJON_PARSER_H

/*
 * LJON v0.2 - Header-Only Reader and Writer
 * Line-based JSON-like Object Notation
 *
 * Dependency-free C++17 implementation of the LJON v0.2 specification
 * (see ljon_v0.2_specification.md).
 *
 * Usage:
 *   #include "ljon_parser.h"
 *   auto result = ljon::Parser::parse_file("data.ljon");
 *   if (!result) { std::cerr << result.error << "\n"; return; }
 *   const ljon::Value& value = result.object->get("key");
 *
 *   std::string text = ljon::Writer::to_string(*result.object);
 */

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <istream>
#include <locale>
#include <map>
#include <memory>
#include <optional>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#define LJON_VERSION_MAJOR 0
#define LJON_VERSION_MINOR 2
#define LJON_VERSION_PATCH 0

namespace ljon {

// Forward declarations
class Value;
class Object;
class Array;

// Type alias for the variant holding all possible value types
using ValueVariant = std::variant<
    std::monostate,           // null (absent)
    bool,                     // boolean
    int64_t,                  // integer
    double,                   // float
    std::string,              // string (also ISODATE)
    std::shared_ptr<Object>,  // object
    std::shared_ptr<Array>    // array
>;

// ============================================================================
// Type Descriptor - Represents LJON array type declarations
// ============================================================================
struct TypeDescriptor {
    enum class Kind {
        PREDEFINED,   // int, float, string, bool, ISODATE
        COMPOUND      // {field1<Type>,field2<Type>,...}
    };

    struct Field {
        std::string name;
        std::string type;   // always a predefined type name

        bool operator==(const Field& other) const {
            return name == other.name && type == other.type;
        }
        bool operator!=(const Field& other) const { return !(*this == other); }
    };

    Kind kind;
    std::string type_name;                 // For predefined types
    std::vector<Field> fields;             // For compound types
    std::string alias;                     // Alias name, empty if none

    TypeDescriptor() : kind(Kind::PREDEFINED) {}

    static TypeDescriptor predefined(const std::string& name) {
        TypeDescriptor td;
        td.kind = Kind::PREDEFINED;
        td.type_name = name;
        return td;
    }

    static TypeDescriptor compound(const std::vector<Field>& fields) {
        TypeDescriptor td;
        td.kind = Kind::COMPOUND;
        td.fields = fields;
        return td;
    }

    // Same descriptor, carrying an alias name (written as <Alias:Type>).
    TypeDescriptor with_alias(const std::string& name) const {
        TypeDescriptor td = *this;
        td.alias = name;
        return td;
    }

    bool is_compound() const { return kind == Kind::COMPOUND; }
    bool is_predefined() const { return kind == Kind::PREDEFINED; }

    // True when both describe the same type, whatever their alias names.
    bool same_type(const TypeDescriptor& other) const {
        return kind == other.kind && type_name == other.type_name && fields == other.fields;
    }

    static bool is_predefined_name(std::string_view name) {
        return name == "int" || name == "float" || name == "string" ||
               name == "bool" || name == "ISODATE";
    }
};

// ============================================================================
// Value Class - Represents any LJON value
// ============================================================================
class Value {
public:
    Value() : data_(std::monostate{}) {}
    Value(bool v) : data_(v) {}
    template<typename T,
             typename = std::enable_if_t<std::is_integral_v<T> && !std::is_same_v<T, bool>>>
    Value(T v) : data_(static_cast<int64_t>(v)) {}
    Value(double v) : data_(v) {}
    Value(const std::string& v) : data_(v) {}
    Value(std::string&& v) : data_(std::move(v)) {}
    Value(std::string_view v) : data_(std::string(v)) {}
    Value(const char* v) : data_(std::string(v)) {}
    Value(std::shared_ptr<Object> v) : data_(std::move(v)) {}
    Value(std::shared_ptr<Array> v) : data_(std::move(v)) {}

    // Type checking
    bool is_null() const { return std::holds_alternative<std::monostate>(data_); }
    bool is_bool() const { return std::holds_alternative<bool>(data_); }
    bool is_int() const { return std::holds_alternative<int64_t>(data_); }
    bool is_float() const { return std::holds_alternative<double>(data_); }
    bool is_string() const { return std::holds_alternative<std::string>(data_); }
    bool is_object() const { return std::holds_alternative<std::shared_ptr<Object>>(data_); }
    bool is_array() const { return std::holds_alternative<std::shared_ptr<Array>>(data_); }

    // Value extraction (throws std::runtime_error on type mismatch)
    bool as_bool() const {
        if (auto* v = std::get_if<bool>(&data_)) return *v;
        throw std::runtime_error("Value is not a boolean");
    }

    int64_t as_int() const {
        if (auto* v = std::get_if<int64_t>(&data_)) return *v;
        throw std::runtime_error("Value is not an integer");
    }

    double as_float() const {
        if (auto* v = std::get_if<double>(&data_)) return *v;
        if (auto* i = std::get_if<int64_t>(&data_)) return static_cast<double>(*i);
        throw std::runtime_error("Value is not a number");
    }

    const std::string& as_string() const {
        if (auto* v = std::get_if<std::string>(&data_)) return *v;
        throw std::runtime_error("Value is not a string");
    }

    std::shared_ptr<Object> as_object() const {
        if (auto* v = std::get_if<std::shared_ptr<Object>>(&data_)) return *v;
        throw std::runtime_error("Value is not an object");
    }

    std::shared_ptr<Array> as_array() const {
        if (auto* v = std::get_if<std::shared_ptr<Array>>(&data_)) return *v;
        throw std::runtime_error("Value is not an array");
    }

    // Optional extraction (returns default if wrong type)
    template<typename T>
    T value_or(const T& default_value) const {
        if constexpr (std::is_same_v<T, bool>) {
            if (auto* v = std::get_if<bool>(&data_)) return *v;
        } else if constexpr (std::is_integral_v<T>) {
            if (auto* v = std::get_if<int64_t>(&data_)) return static_cast<T>(*v);
        } else if constexpr (std::is_floating_point_v<T>) {
            if (auto* v = std::get_if<double>(&data_)) return static_cast<T>(*v);
            if (auto* i = std::get_if<int64_t>(&data_)) return static_cast<T>(*i);
        } else if constexpr (std::is_same_v<T, std::string>) {
            if (auto* v = std::get_if<std::string>(&data_)) return *v;
        }
        return default_value;
    }

    // Deep comparison: objects and arrays compare by content, not by pointer.
    bool equals(const Value& other) const;

private:
    friend class Object;

    // Moves a held object pointer out, leaving this value null.
    std::shared_ptr<Object> release_object() {
        std::shared_ptr<Object> out;
        if (auto* v = std::get_if<std::shared_ptr<Object>>(&data_)) {
            out = std::move(*v);
            data_ = std::monostate{};
        }
        return out;
    }

    ValueVariant data_;
};

inline bool operator==(const Value& a, const Value& b) { return a.equals(b); }
inline bool operator!=(const Value& a, const Value& b) { return !a.equals(b); }

namespace detail {
inline const Value& null_value() {
    static const Value v;
    return v;
}
} // namespace detail

// ============================================================================
// Array Class - Represents an LJON array
// ============================================================================
class Array {
public:
    Array() = default;
    Array(const TypeDescriptor& type) : type_(type) {}

    void set_type(const TypeDescriptor& type) { type_ = type; }
    const std::optional<TypeDescriptor>& get_type() const { return type_; }

    void push_back(const Value& value) { elements_.push_back(value); }
    void push_back(Value&& value) { elements_.push_back(std::move(value)); }

    size_t size() const { return elements_.size(); }
    bool empty() const { return elements_.empty(); }

    Value& operator[](size_t index) { return elements_[index]; }
    const Value& operator[](size_t index) const { return elements_[index]; }

    Value& at(size_t index) {
        if (index >= elements_.size()) {
            throw std::out_of_range("Array index out of range");
        }
        return elements_[index];
    }

    const Value& at(size_t index) const {
        if (index >= elements_.size()) {
            throw std::out_of_range("Array index out of range");
        }
        return elements_[index];
    }

    auto begin() { return elements_.begin(); }
    auto end() { return elements_.end(); }
    auto begin() const { return elements_.begin(); }
    auto end() const { return elements_.end(); }

private:
    std::vector<Value> elements_;
    std::optional<TypeDescriptor> type_;
};

// ============================================================================
// Object Class - Represents an LJON object
//
// Entries keep document order and duplicate keys are kept (specification
// section 11). Lookup by key is a linear scan and returns the LAST entry with
// that key.
// ============================================================================
class Object {
public:
    using Entry = std::pair<std::string, Value>;

    Object() = default;
    Object(const Object&) = default;
    Object(Object&&) = default;
    Object& operator=(const Object&) = default;
    Object& operator=(Object&&) = default;

    // Frees nested objects with a work list instead of recursion, so that
    // releasing a very deeply nested document cannot overflow the stack.
    ~Object() {
        std::vector<std::shared_ptr<Object>> pending;
        collect_children(pending);
        while (!pending.empty()) {
            std::shared_ptr<Object> child = std::move(pending.back());
            pending.pop_back();
            if (child.use_count() == 1) child->collect_children(pending);
        }
    }

    // Set: replaces the last entry with this key, or appends a new one.
    void insert(const std::string& key, const Value& value) {
        if (Value* existing = find(key)) {
            *existing = value;
        } else {
            entries_.emplace_back(key, value);
        }
    }

    // Always adds a new entry, even if the key already exists.
    void append(const std::string& key, Value value) {
        entries_.emplace_back(key, std::move(value));
    }

    bool contains(const std::string& key) const {
        return const_cast<Object*>(this)->find(key) != nullptr;
    }

    // Last value stored under key; a null Value when the key is absent.
    const Value& get(const std::string& key) const {
        const Value* v = const_cast<Object*>(this)->find(key);
        return v ? *v : detail::null_value();
    }

    // Every value stored under key, in document order.
    std::vector<Value> get_all(const std::string& key) const {
        std::vector<Value> out;
        for (const auto& e : entries_) {
            if (e.first == key) out.push_back(e.second);
        }
        return out;
    }

    Value& operator[](const std::string& key) {
        if (Value* existing = find(key)) return *existing;
        entries_.emplace_back(key, Value());
        return entries_.back().second;
    }

    // Removes every entry with this key; returns how many were removed.
    size_t erase(const std::string& key) {
        size_t removed = 0;
        for (size_t i = entries_.size(); i-- > 0;) {
            if (entries_[i].first == key) {
                entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(i));
                ++removed;
            }
        }
        return removed;
    }

    size_t size() const { return entries_.size(); }
    bool empty() const { return entries_.empty(); }

    const std::vector<Entry>& entries() const { return entries_; }

    auto begin() { return entries_.begin(); }
    auto end() { return entries_.end(); }
    auto begin() const { return entries_.begin(); }
    auto end() const { return entries_.end(); }

private:
    void collect_children(std::vector<std::shared_ptr<Object>>& out) {
        for (auto& e : entries_) {
            if (auto child = e.second.release_object()) out.push_back(std::move(child));
        }
    }

    Value* find(const std::string& key) {
        for (size_t i = entries_.size(); i-- > 0;) {
            if (entries_[i].first == key) return &entries_[i].second;
        }
        return nullptr;
    }

    std::vector<Entry> entries_;
};

inline bool Value::equals(const Value& other) const {
    if (data_.index() != other.data_.index()) return false;
    if (auto* o = std::get_if<std::shared_ptr<Object>>(&data_)) {
        const auto& p = std::get<std::shared_ptr<Object>>(other.data_);
        if (!*o || !p) return *o == p;
        if ((*o)->size() != p->size()) return false;
        auto a = (*o)->begin();
        auto b = p->begin();
        for (; a != (*o)->end(); ++a, ++b) {
            if (a->first != b->first || !a->second.equals(b->second)) return false;
        }
        return true;
    }
    if (auto* arr = std::get_if<std::shared_ptr<Array>>(&data_)) {
        const auto& p = std::get<std::shared_ptr<Array>>(other.data_);
        if (!*arr || !p) return *arr == p;
        if ((*arr)->size() != p->size()) return false;
        for (size_t i = 0; i < p->size(); i++) {
            if (!(**arr)[i].equals((*p)[i])) return false;
        }
        return true;
    }
    return data_ == other.data_;
}

// ============================================================================
// Parse Result - Contains parsed object or error
// ============================================================================
struct ParseResult {
    std::shared_ptr<Object> object;
    std::string error;      // "line N: message", empty on success
    size_t line = 0;        // 1-based line of the error, 0 if not line-related
    bool success = false;

    explicit operator bool() const { return success; }
};

struct ParseOptions {
    // Maximum nesting of open objects/arrays below the document root.
    size_t max_depth = 128;
};

struct WriteOptions {
    // Spaces of indentation per nesting level (cosmetic; LJON ignores it).
    unsigned indent = 2;
};

namespace detail {

struct ParseError : std::runtime_error {
    size_t line;
    ParseError(size_t l, const std::string& msg) : std::runtime_error(msg), line(l) {}
};

// ---- character classes (ASCII only, independent of the C locale) ----------

inline bool is_digit(char c) { return c >= '0' && c <= '9'; }
inline bool is_ident_start(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
inline bool is_ident_char(char c) { return is_ident_start(c) || is_digit(c); }
inline bool is_blank(char c) { return c == ' ' || c == '\t'; }
inline bool is_control(char c) {
    unsigned char u = static_cast<unsigned char>(c);
    return u < 0x20 || u == 0x7F;
}
inline bool is_reserved(char c) {
    return c == ':' || c == ';' || c == '[' || c == ']' || c == '<' || c == '>' || c == '#';
}

inline bool is_identifier(std::string_view s) {
    if (s.empty() || !is_ident_start(s[0])) return false;
    for (char c : s) {
        if (!is_ident_char(c)) return false;
    }
    return true;
}

inline bool valid_utf8(std::string_view s) {
    size_t i = 0;
    const size_t n = s.size();
    while (i < n) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) { ++i; continue; }
        size_t len;
        uint32_t cp, min;
        if ((c & 0xE0) == 0xC0)      { len = 2; cp = c & 0x1Fu; min = 0x80; }
        else if ((c & 0xF0) == 0xE0) { len = 3; cp = c & 0x0Fu; min = 0x800; }
        else if ((c & 0xF8) == 0xF0) { len = 4; cp = c & 0x07u; min = 0x10000; }
        else return false;
        if (i + len > n) return false;
        for (size_t k = 1; k < len; k++) {
            unsigned char d = static_cast<unsigned char>(s[i + k]);
            if ((d & 0xC0) != 0x80) return false;
            cp = (cp << 6) | (d & 0x3Fu);
        }
        if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return false;
        i += len;
    }
    return true;
}

inline void append_utf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

// ---- numbers ----------------------------------------------------------------

// int = [ "-" ] ( "0" | nonzero { digit } )
// Returns the length of the integer prefix of s, 0 if there is none.
inline size_t int_prefix(std::string_view s) {
    size_t i = 0;
    if (i < s.size() && s[i] == '-') ++i;
    if (i >= s.size() || !is_digit(s[i])) return 0;
    if (s[i] == '0') return i + 1;
    while (i < s.size() && is_digit(s[i])) ++i;
    return i;
}

inline bool match_int(std::string_view s) {
    size_t n = int_prefix(s);
    return n != 0 && n == s.size();
}

// float = int ( frac [ exp ] | exp ) ; frac = "." digit+ ; exp = ("e"|"E") ["+"|"-"] digit+
inline bool match_float(std::string_view s) {
    size_t i = int_prefix(s);
    if (i == 0 || i == s.size()) return false;
    bool has_frac = false;
    if (s[i] == '.') {
        ++i;
        size_t start = i;
        while (i < s.size() && is_digit(s[i])) ++i;
        if (i == start) return false;
        has_frac = true;
    }
    if (i == s.size()) return has_frac;
    if (s[i] != 'e' && s[i] != 'E') return false;
    ++i;
    if (i < s.size() && (s[i] == '+' || s[i] == '-')) ++i;
    size_t start = i;
    while (i < s.size() && is_digit(s[i])) ++i;
    return i != start && i == s.size();
}

inline bool parse_int64(std::string_view s, int64_t& out) {
    auto r = std::from_chars(s.data(), s.data() + s.size(), out);
    return r.ec == std::errc() && r.ptr == s.data() + s.size();
}

// s must already match the int or float grammar. False when the magnitude is
// not representable as an IEEE-754 binary64.
inline bool parse_double(std::string_view s, double& out) {
#if defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L
    auto r = std::from_chars(s.data(), s.data() + s.size(), out);
    return r.ec == std::errc() && r.ptr == s.data() + s.size();
#else
    std::istringstream in{std::string(s)};
    in.imbue(std::locale::classic());
    in >> out;
    return !in.fail() && out - out == 0;   // rejects inf
#endif
}

// Shortest text that reads back as exactly d. Always matches the float grammar.
inline std::string format_double(double d) {
    if (!(d - d == 0)) {
        throw std::runtime_error("LJON cannot represent a non-finite float");
    }
    std::string s;
#if defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L
    char buf[64];
    auto r = std::to_chars(buf, buf + sizeof(buf), d);
    s.assign(buf, r.ptr);
#else
    for (int prec = 1; prec <= 17; prec++) {
        std::ostringstream os;
        os.imbue(std::locale::classic());
        os.precision(prec);
        os << d;
        s = os.str();
        double back = 0;
        if (parse_double(s, back) && back == d) break;
    }
#endif
    if (s.find_first_of(".eE") == std::string::npos) s += ".0";
    return s;
}

// ---- reader -----------------------------------------------------------------

// Line-driven document builder: feed it one line at a time (without the line
// terminator), then call finish(). Uses an explicit stack, so input nesting
// never recurses on the C++ stack.
class Builder {
public:
    explicit Builder(const ParseOptions& options)
        : options_(options), root_(std::make_shared<Object>()) {
        stack_.push_back(Frame{root_.get(), nullptr, 0});
    }

    void line(std::string_view text) {
        ++line_no_;
        if (line_no_ == 1 && text.size() >= 3 && text.substr(0, 3) == "\xEF\xBB\xBF") {
            fail("a byte order mark is not allowed");
        }
        if (!text.empty() && text.back() == '\r') text.remove_suffix(1);
        if (!valid_utf8(text)) fail("invalid UTF-8");

        size_t i = 0;
        while (i < text.size() && is_blank(text[i])) ++i;
        std::string_view body = text.substr(i);
        if (body.empty() || body[0] == '#') return;   // blank line or comment
        if (is_blank(body.back())) fail("trailing whitespace");

        if (stack_.back().arr) {
            array_line(body);
        } else {
            object_line(body);
        }
    }

    std::shared_ptr<Object> finish() {
        if (stack_.size() > 1) {
            const Frame& f = stack_.back();
            fail(std::string("unclosed ") + (f.arr ? "array (missing ']')" : "object (missing ';')") +
                 ", opened at line " + std::to_string(f.line));
        }
        return root_;
    }

    size_t line_number() const { return line_no_; }

private:
    struct Frame {
        Object* obj;    // set for an object frame
        Array* arr;     // set for an array frame
        size_t line;    // line that opened it
    };

    ParseOptions options_;
    std::shared_ptr<Object> root_;
    std::vector<Frame> stack_;
    std::map<std::string, TypeDescriptor, std::less<>> aliases_;
    size_t line_no_ = 0;

    [[noreturn]] void fail(const std::string& msg) const {
        throw ParseError(line_no_, msg);
    }

    void push(Frame f) {
        if (stack_.size() > options_.max_depth) {
            fail("nesting deeper than " + std::to_string(options_.max_depth) + " levels");
        }
        stack_.push_back(f);
    }

    static std::string str(std::string_view s) { return std::string(s); }

    // -- statements inside an object ------------------------------------------

    void object_line(std::string_view body) {
        Object& obj = *stack_.back().obj;

        if (body == ";") {
            if (stack_.size() == 1) fail("';' without an open object");
            stack_.pop_back();
            return;
        }
        if (body == "]") fail("']' without an open array");

        if (!is_ident_start(body[0])) fail("expected a key");
        size_t k = 1;
        while (k < body.size() && is_ident_char(body[k])) ++k;
        std::string key = str(body.substr(0, k));
        if (k == body.size()) fail("expected ':' after key '" + key + "'");

        if (body[k] == ':') {
            std::string_view rest = body.substr(k + 1);
            if (rest.empty()) {
                auto child = std::make_shared<Object>();
                Object* raw = child.get();
                obj.append(key, Value(std::move(child)));
                push(Frame{raw, nullptr, line_no_});
            } else if (rest == "[") {
                fail("array '" + key + "' requires a type declaration, e.g. " + key + "<string>:[");
            } else {
                obj.append(key, inferred_scalar(rest));
            }
        } else if (body[k] == '<') {
            size_t pos = k + 1;
            TypeDescriptor type = parse_type(body, pos);
            if (body.substr(pos) != ":[") {
                fail("expected ':[' after the type declaration of '" + key +
                     "' (only arrays have a type declaration)");
            }
            auto child = std::make_shared<Array>(type);
            Array* raw = child.get();
            obj.append(key, Value(std::move(child)));
            push(Frame{nullptr, raw, line_no_});
        } else {
            fail("expected ':' after key '" + key + "'");
        }
    }

    // -- type declarations ------------------------------------------------------

    std::string_view read_identifier(std::string_view body, size_t& pos, const char* what) {
        if (pos >= body.size() || !is_ident_start(body[pos])) {
            fail(std::string("expected ") + what);
        }
        size_t start = pos;
        while (pos < body.size() && is_ident_char(body[pos])) ++pos;
        return body.substr(start, pos - start);
    }

    void expect(std::string_view body, size_t& pos, char c, const char* where) {
        if (pos >= body.size() || body[pos] != c) {
            fail(std::string("expected '") + c + "' " + where);
        }
        ++pos;
    }

    // pos is just after the opening '<'; on return it is just after the closing '>'.
    TypeDescriptor parse_type(std::string_view body, size_t& pos) {
        TypeDescriptor type;
        if (pos < body.size() && body[pos] == '{') {
            type = TypeDescriptor::compound(parse_fields(body, pos));
        } else {
            std::string_view name = read_identifier(body, pos, "a type name");
            if (pos < body.size() && body[pos] == ':') {
                ++pos;
                if (TypeDescriptor::is_predefined_name(name)) {
                    fail("alias name '" + str(name) + "' is a predefined type");
                }
                if (pos < body.size() && body[pos] == '{') {
                    type = TypeDescriptor::compound(parse_fields(body, pos));
                } else {
                    std::string_view target = read_identifier(body, pos, "a type after ':' in the alias definition");
                    if (!TypeDescriptor::is_predefined_name(target)) {
                        fail("alias '" + str(name) + "' must name a predefined or compound type, not '" +
                             str(target) + "'");
                    }
                    type = TypeDescriptor::predefined(str(target));
                }
                type.alias = str(name);
                aliases_.insert_or_assign(str(name), type);
            } else if (TypeDescriptor::is_predefined_name(name)) {
                type = TypeDescriptor::predefined(str(name));
            } else {
                auto it = aliases_.find(name);
                if (it == aliases_.end()) {
                    fail("unknown type or undefined alias '" + str(name) + "'");
                }
                type = it->second;
            }
        }
        expect(body, pos, '>', "to close the type declaration");
        return type;
    }

    // pos is at '{'; on return it is just after '}'.
    std::vector<TypeDescriptor::Field> parse_fields(std::string_view body, size_t& pos) {
        std::vector<TypeDescriptor::Field> fields;
        ++pos;
        while (true) {
            std::string_view name = read_identifier(body, pos, "a field name in the compound type");
            for (const auto& f : fields) {
                if (f.name == name) fail("duplicate field '" + str(name) + "' in compound type");
            }
            expect(body, pos, '<', "after the field name");
            std::string_view type = read_identifier(body, pos, "a field type");
            if (!TypeDescriptor::is_predefined_name(type)) {
                fail("field '" + str(name) + "' has unknown type '" + str(type) +
                     "' (fields take predefined types only)");
            }
            expect(body, pos, '>', "after the field type");
            fields.push_back({str(name), str(type)});
            if (pos < body.size() && body[pos] == ',') {
                ++pos;
                continue;
            }
            expect(body, pos, '}', "or ',' in the compound type");
            return fields;
        }
    }

    // -- array elements ---------------------------------------------------------

    void array_line(std::string_view body) {
        Array& arr = *stack_.back().arr;
        if (body == "]") {
            stack_.pop_back();
            return;
        }
        const TypeDescriptor& type = *arr.get_type();
        if (type.is_predefined()) {
            arr.push_back(typed_scalar(body, type.type_name));
            return;
        }

        auto row = std::make_shared<Object>();
        const size_t n = type.fields.size();
        size_t pos = 0;
        for (size_t f = 0; f < n; f++) {
            std::string_view token;
            bool quoted = pos < body.size() && body[pos] == '"';
            if (quoted) {
                size_t end = quoted_end(body, pos);
                token = body.substr(pos, end - pos);
                pos = end;
            } else {
                size_t comma = body.find(',', pos);
                size_t end = comma == std::string_view::npos ? body.size() : comma;
                token = body.substr(pos, end - pos);
                pos = end;
            }
            row->append(type.fields[f].name,
                        token.empty() ? Value() : typed_scalar(token, type.fields[f].type));

            if (f + 1 < n) {
                if (pos >= body.size()) {
                    fail("row has " + std::to_string(f + 1) + " field(s), expected " + std::to_string(n));
                }
                if (body[pos] != ',') fail("expected ',' after the quoted value");
                ++pos;
            } else if (pos < body.size()) {
                if (body[pos] == ',') fail("row has more than " + std::to_string(n) + " field(s)");
                fail("unexpected text after the quoted value");
            }
        }
        arr.push_back(Value(std::move(row)));
    }

    // -- scalars ----------------------------------------------------------------

    // Index just past the closing quote of the quoted value starting at pos.
    size_t quoted_end(std::string_view body, size_t pos) {
        size_t i = pos + 1;
        while (i < body.size()) {
            if (body[i] == '"') {
                if (i + 1 < body.size() && body[i + 1] == '"') {
                    i += 2;
                    continue;
                }
                return i + 1;
            }
            ++i;
        }
        fail("unterminated quoted value");
    }

    static int hex_digit(char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    // tok starts with '"' and must end with the matching closing quote.
    std::string unquote(std::string_view tok) {
        std::string out;
        size_t i = 1;
        while (true) {
            if (i >= tok.size()) fail("unterminated quoted value");
            char c = tok[i];
            if (c == '"') {
                if (i + 1 < tok.size() && tok[i + 1] == '"') {
                    out += '"';
                    i += 2;
                    continue;
                }
                if (i + 1 != tok.size()) fail("unexpected text after the closing quote");
                return out;
            }
            if (c == '\\') {
                if (i + 1 >= tok.size()) fail("unterminated quoted value");
                char e = tok[i + 1];
                if (e == 'n') { out += '\n'; i += 2; }
                else if (e == 'r') { out += '\r'; i += 2; }
                else if (e == 't') { out += '\t'; i += 2; }
                else if (e == '\\') { out += '\\'; i += 2; }
                else if (e == 'u') {
                    uint32_t cp = 0;
                    for (size_t k = 0; k < 4; k++) {
                        int h = i + 2 + k < tok.size() ? hex_digit(tok[i + 2 + k]) : -1;
                        if (h < 0) fail("\\u must be followed by four hexadecimal digits");
                        cp = (cp << 4) | static_cast<uint32_t>(h);
                    }
                    if (cp >= 0xD800 && cp <= 0xDFFF) fail("\\u escape names a surrogate");
                    append_utf8(out, cp);
                    i += 6;
                } else {
                    fail(std::string("invalid escape '\\") + e + "' (use \\\\ for a backslash)");
                }
                continue;
            }
            if (is_control(c)) fail("control character in quoted value (use an escape)");
            out += c;
            ++i;
        }
    }

    void check_bare(std::string_view tok) {
        if (is_blank(tok.front()) || is_blank(tok.back())) {
            fail("leading or trailing whitespace in an unquoted value (quote it to keep it)");
        }
        for (char c : tok) {
            if (is_reserved(c)) {
                fail(std::string("reserved character '") + c + "' in an unquoted value (quote the value)");
            }
            if (is_control(c)) fail("control character in an unquoted value");
        }
    }

    Value make_int(std::string_view tok) {
        int64_t v = 0;
        if (!parse_int64(tok, v)) fail("integer '" + str(tok) + "' does not fit in 64 bits");
        return Value(v);
    }

    Value make_float(std::string_view tok) {
        double v = 0;
        if (!parse_double(tok, v)) fail("float '" + str(tok) + "' is out of range");
        return Value(v);
    }

    // Value of an object entry: the type follows from the text.
    Value inferred_scalar(std::string_view tok) {
        if (tok[0] == '"') return Value(unquote(tok));
        check_bare(tok);
        if (tok == "true") return Value(true);
        if (tok == "false") return Value(false);
        if (match_int(tok)) return make_int(tok);
        if (match_float(tok)) return make_float(tok);
        return Value(tok);
    }

    // Array element or row field: the declared type decides.
    Value typed_scalar(std::string_view tok, const std::string& type) {
        const bool quoted = tok[0] == '"';
        if (type == "string" || type == "ISODATE") {
            if (quoted) return Value(unquote(tok));
            check_bare(tok);
            return Value(tok);
        }
        if (quoted) fail("quoted value where <" + type + "> is expected");
        check_bare(tok);
        if (type == "int") {
            if (!match_int(tok)) fail("'" + str(tok) + "' is not a valid int");
            return make_int(tok);
        }
        if (type == "float") {
            if (!match_int(tok) && !match_float(tok)) fail("'" + str(tok) + "' is not a valid float");
            return make_float(tok);
        }
        // bool
        if (tok == "true") return Value(true);
        if (tok == "false") return Value(false);
        fail("'" + str(tok) + "' is not a valid bool");
    }
};

// ---- writer -----------------------------------------------------------------

class Emitter {
public:
    Emitter(std::ostream& out, const WriteOptions& options) : out_(out), options_(options) {}

    void object(const Object& obj, size_t depth) {
        if (depth > kMaxDepth) throw std::runtime_error("LJON write: nesting too deep (cyclic data?)");
        for (const auto& [key, value] : obj) {
            if (!is_identifier(key)) {
                throw std::runtime_error("LJON write: '" + key + "' is not a valid key");
            }
            if (value.is_null()) continue;   // absence is null
            if (value.is_object()) {
                indent(depth);
                out_ << key << ":\n";
                if (auto child = value.as_object()) object(*child, depth + 1);
                indent(depth);
                out_ << ";\n";
            } else if (value.is_array()) {
                auto arr = value.as_array();
                if (arr) array(key, *arr, depth);
            } else {
                indent(depth);
                out_ << key << ':' << inferred_text(value) << '\n';
            }
        }
    }

private:
    static constexpr size_t kMaxDepth = 1024;

    std::ostream& out_;
    WriteOptions options_;
    std::map<std::string, TypeDescriptor> aliases_;

    void indent(size_t depth) {
        for (size_t i = 0; i < depth * options_.indent; i++) out_ << ' ';
    }

    static bool needs_quotes(const std::string& s, bool in_row) {
        if (s.empty() || is_blank(s.front()) || is_blank(s.back()) || s.front() == '"') return true;
        for (char c : s) {
            if (is_reserved(c) || is_control(c) || (in_row && c == ',')) return true;
        }
        return false;
    }

    static std::string quoted(const std::string& s) {
        static const char* hex = "0123456789abcdef";
        std::string out = "\"";
        for (char c : s) {
            if (c == '"') out += "\"\"";
            else if (c == '\\') out += "\\\\";
            else if (c == '\n') out += "\\n";
            else if (c == '\r') out += "\\r";
            else if (c == '\t') out += "\\t";
            else if (is_control(c)) {
                out += "\\u00";
                out += hex[(static_cast<unsigned char>(c) >> 4) & 0xF];
                out += hex[static_cast<unsigned char>(c) & 0xF];
            } else out += c;
        }
        out += '"';
        return out;
    }

    static std::string string_text(const std::string& s, bool in_row, bool inferred) {
        if (!valid_utf8(s)) throw std::runtime_error("LJON write: string is not valid UTF-8");
        bool quote = needs_quotes(s, in_row);
        if (!quote && inferred) {
            quote = s == "true" || s == "false" || match_int(s) || match_float(s);
        }
        return quote ? quoted(s) : s;
    }

    static std::string inferred_text(const Value& v) {
        if (v.is_bool()) return v.as_bool() ? "true" : "false";
        if (v.is_int()) return std::to_string(v.as_int());
        if (v.is_float()) return format_double(v.as_float());
        return string_text(v.as_string(), false, true);
    }

    static std::string typed_text(const Value& v, const std::string& type, bool in_row) {
        if (type == "int" && v.is_int()) return std::to_string(v.as_int());
        if (type == "float" && v.is_float()) return format_double(v.as_float());
        if (type == "float" && v.is_int()) return std::to_string(v.as_int());
        if (type == "bool" && v.is_bool()) return v.as_bool() ? "true" : "false";
        if ((type == "string" || type == "ISODATE") && v.is_string()) {
            return string_text(v.as_string(), in_row, false);
        }
        throw std::runtime_error("LJON write: array element does not match its declared type <" + type + ">");
    }

    static const char* scalar_type(const Value& v) {
        if (v.is_bool()) return "bool";
        if (v.is_int()) return "int";
        if (v.is_float()) return "float";
        if (v.is_string()) return "string";
        throw std::runtime_error("LJON write: arrays hold scalars or rows of scalars only");
    }

    // Widens `current` so that it also covers v; empty `current` means unknown.
    static void unify(std::string& current, const Value& v) {
        std::string t = scalar_type(v);
        if (current.empty() || current == t) { current = t; return; }
        if ((current == "int" && t == "float") || (current == "float" && t == "int")) {
            current = "float";
            return;
        }
        throw std::runtime_error("LJON write: cannot infer one type for an array of mixed values");
    }

    static TypeDescriptor infer(const Array& arr) {
        bool objects = false;
        for (const auto& v : arr) {
            if (v.is_object()) { objects = true; break; }
        }
        if (!objects) {
            std::string type;
            for (const auto& v : arr) {
                if (!v.is_null()) unify(type, v);
            }
            return TypeDescriptor::predefined(type.empty() ? "string" : type);
        }
        std::vector<TypeDescriptor::Field> fields;
        for (const auto& v : arr) {
            if (!v.is_object() || !v.as_object()) {
                throw std::runtime_error("LJON write: cannot infer one type for an array of mixed values");
            }
            for (const auto& [key, field] : *v.as_object()) {
                auto it = fields.begin();
                while (it != fields.end() && it->name != key) ++it;
                if (it == fields.end()) it = fields.insert(fields.end(), {key, ""});
                if (!field.is_null()) unify(it->type, field);
            }
        }
        for (auto& f : fields) {
            if (f.type.empty()) f.type = "string";
        }
        return TypeDescriptor::compound(fields);
    }

    static void validate(const TypeDescriptor& type) {
        if (type.is_predefined()) {
            if (!TypeDescriptor::is_predefined_name(type.type_name)) {
                throw std::runtime_error("LJON write: '" + type.type_name + "' is not a predefined type");
            }
        } else {
            if (type.fields.empty()) throw std::runtime_error("LJON write: compound type without fields");
            for (size_t i = 0; i < type.fields.size(); i++) {
                const auto& f = type.fields[i];
                if (!is_identifier(f.name) || !TypeDescriptor::is_predefined_name(f.type)) {
                    throw std::runtime_error("LJON write: invalid field '" + f.name + "<" + f.type + ">'");
                }
                for (size_t j = 0; j < i; j++) {
                    if (type.fields[j].name == f.name) {
                        throw std::runtime_error("LJON write: duplicate field '" + f.name + "'");
                    }
                }
            }
        }
        if (!type.alias.empty() &&
            (!is_identifier(type.alias) || TypeDescriptor::is_predefined_name(type.alias))) {
            throw std::runtime_error("LJON write: '" + type.alias + "' is not a valid alias name");
        }
    }

    static std::string definition(const TypeDescriptor& type) {
        if (type.is_predefined()) return type.type_name;
        std::string out = "{";
        for (size_t i = 0; i < type.fields.size(); i++) {
            if (i) out += ',';
            out += type.fields[i].name + "<" + type.fields[i].type + ">";
        }
        return out + "}";
    }

    void array(const std::string& key, const Array& arr, size_t depth) {
        TypeDescriptor type = arr.get_type() ? *arr.get_type() : infer(arr);
        validate(type);

        indent(depth);
        out_ << key << '<';
        if (type.alias.empty()) {
            out_ << definition(type);
        } else {
            auto it = aliases_.find(type.alias);
            if (it != aliases_.end() && it->second.same_type(type)) {
                out_ << type.alias;
            } else {
                out_ << type.alias << ':' << definition(type);
                aliases_.insert_or_assign(type.alias, type);
            }
        }
        out_ << ">:[\n";

        for (const auto& element : arr) {
            std::string text;
            if (type.is_predefined()) {
                text = typed_text(element, type.type_name, false);
            } else {
                if (!element.is_object() || !element.as_object()) {
                    throw std::runtime_error("LJON write: element of a compound array is not an object");
                }
                const Object& row = *element.as_object();
                for (const auto& [name, unused] : row) {
                    (void)unused;
                    bool known = false;
                    for (const auto& f : type.fields) known = known || f.name == name;
                    if (!known) {
                        throw std::runtime_error("LJON write: row field '" + name + "' is not in the array type");
                    }
                }
                for (size_t i = 0; i < type.fields.size(); i++) {
                    if (i) text += ',';
                    const Value& field = row.get(type.fields[i].name);
                    if (!field.is_null()) text += typed_text(field, type.fields[i].type, true);
                }
                if (text.empty()) {
                    throw std::runtime_error("LJON write: a row of one null field cannot be written");
                }
            }
            indent(depth + 1);
            out_ << text << '\n';
        }
        indent(depth);
        out_ << "]\n";
    }
};

} // namespace detail

// ============================================================================
// LJON Parser - Reads LJON text into an Object tree
// ============================================================================
class Parser {
public:
    // Reads the file line by line; the whole file is never held in memory.
    static ParseResult parse_file(const std::string& filename, const ParseOptions& options = {}) {
        std::ifstream file(filename, std::ios::binary);
        if (!file.is_open()) {
            ParseResult result;
            result.error = "Failed to open file: " + filename;
            return result;
        }
        return parse_stream(file, options);
    }

    static ParseResult parse_stream(std::istream& in, const ParseOptions& options = {}) {
        return run(options, [&](detail::Builder& builder) {
            std::string line;
            while (std::getline(in, line)) builder.line(line);
            if (in.bad()) throw detail::ParseError(0, "read error");
        });
    }

    static ParseResult parse_string(std::string_view content, const ParseOptions& options = {}) {
        return run(options, [&](detail::Builder& builder) {
            size_t pos = 0;
            while (pos < content.size()) {
                size_t nl = content.find('\n', pos);
                if (nl == std::string_view::npos) nl = content.size();
                builder.line(content.substr(pos, nl - pos));
                pos = nl + 1;
            }
        });
    }

private:
    template<typename Feed>
    static ParseResult run(const ParseOptions& options, Feed&& feed) {
        ParseResult result;
        try {
            detail::Builder builder(options);
            feed(builder);
            result.object = builder.finish();
            result.success = true;
        } catch (const detail::ParseError& e) {
            result.line = e.line;
            result.error = e.line ? "line " + std::to_string(e.line) + ": " + e.what() : e.what();
        } catch (const std::exception& e) {
            result.error = e.what();
        }
        return result;
    }
};

// ============================================================================
// LJON Writer - Serializes an Object tree as LJON text
//
// Throws std::runtime_error for data LJON cannot represent (see the README).
// Entries whose value is null are omitted: in LJON, absence is null.
// ============================================================================
class Writer {
public:
    static void write(std::ostream& out, const Object& root, const WriteOptions& options = {}) {
        detail::Emitter(out, options).object(root, 0);
    }

    static std::string to_string(const Object& root, const WriteOptions& options = {}) {
        std::ostringstream out;
        write(out, root, options);
        return out.str();
    }
};

} // namespace ljon

#endif // LJON_PARSER_H
