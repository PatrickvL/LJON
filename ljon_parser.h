#ifndef LJON_PARSER_H
#define LJON_PARSER_H

/*
 * LJON v0.3 - Header-Only Reader and Writer
 * Line-based JSON-like Object Notation
 *
 * Dependency-free C++17 implementation of the LJON v0.3 specification
 * (see ljon_v0.3_specification.md).
 *
 *   auto result = ljon::Parser::parse_file("data.ljon");
 *   if (!result) { std::cerr << result.error << "\n"; return; }
 *   const ljon::Value& value = result.object->get("key");
 *
 *   std::string text = ljon::Writer::to_string(*result.object);
 *
 * Also here: an event interface (ljon::Handler, Parser::parse_events), an
 * incremental writer (ljon::StreamWriter) and a formatter (ljon::format).
 */

#include <charconv>
#include <clocale>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <istream>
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
#define LJON_VERSION_MINOR 3
#define LJON_VERSION_PATCH 0

// Floating-point <charconv> is used when the standard library has it;
// otherwise strtod/snprintf, independent of the C locale's decimal point.
#if !defined(LJON_NO_FP_CHARCONV) && defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L
#define LJON_HAS_FP_CHARCONV 1
#else
#define LJON_HAS_FP_CHARCONV 0
#endif

namespace ljon {

class Value;
class Object;
class Array;

using ValueVariant = std::variant<
    std::monostate,           // null
    bool,                     // boolean
    int64_t,                  // integer
    double,                   // float
    std::string,              // string (also decimal and ISODATE)
    std::shared_ptr<Object>,  // object
    std::shared_ptr<Array>    // array
>;

// ============================================================================
// Type Descriptor - an array type declaration (specification section 6)
// ============================================================================
struct TypeDescriptor {
    enum class Kind {
        PREDEFINED,   // a scalar type: any, int, float, decimal, string, bool, ISODATE
        COMPOUND      // {field,field<Type>,...}
    };

    struct Field;

    Kind kind = Kind::PREDEFINED;
    std::string type_name = "any";        // scalar types
    bool nullable = false;                // scalar types: "?"
    std::string min, max;                 // range bounds as written; empty = none
    std::vector<std::string> members;     // string enum members; empty = none
    std::vector<Field> fields;            // compound types
    std::string alias;                    // alias name, empty if none

    TypeDescriptor() = default;

    static TypeDescriptor predefined(const std::string& name, bool nullable = false) {
        TypeDescriptor td;
        td.type_name = name;
        td.nullable = nullable;
        return td;
    }

    static TypeDescriptor compound(const std::vector<Field>& fields);

    // Same descriptor, carrying an alias name (written as <Alias:Type>).
    TypeDescriptor with_alias(const std::string& name) const {
        TypeDescriptor td = *this;
        td.alias = name;
        return td;
    }

    bool is_compound() const { return kind == Kind::COMPOUND; }
    bool is_predefined() const { return kind == Kind::PREDEFINED; }
    bool is_any() const { return is_predefined() && type_name == "any"; }

    // True when both describe the same type, whatever their alias names.
    bool same_type(const TypeDescriptor& other) const;

    // Number of cells a row of this type has (1 for a scalar type).
    size_t leaf_count() const;

    static bool is_scalar_name(std::string_view name) {
        return name == "any" || name == "int" || name == "float" || name == "decimal" ||
               name == "string" || name == "bool" || name == "ISODATE";
    }
    static bool is_predefined_name(std::string_view name) { return is_scalar_name(name); }
};

struct TypeDescriptor::Field {
    std::string name;
    TypeDescriptor type;

    Field() = default;
    Field(std::string field_name) : name(std::move(field_name)) {}
    Field(std::string field_name, const char* type_name)
        : name(std::move(field_name)), type(TypeDescriptor::predefined(type_name)) {}
    Field(std::string field_name, const std::string& type_name)
        : name(std::move(field_name)), type(TypeDescriptor::predefined(type_name)) {}
    Field(std::string field_name, TypeDescriptor field_type)
        : name(std::move(field_name)), type(std::move(field_type)) {}
};

inline TypeDescriptor TypeDescriptor::compound(const std::vector<Field>& fields) {
    TypeDescriptor td;
    td.kind = Kind::COMPOUND;
    td.type_name.clear();
    td.fields = fields;
    return td;
}

inline bool TypeDescriptor::same_type(const TypeDescriptor& other) const {
    if (kind != other.kind) return false;
    if (is_predefined()) {
        return type_name == other.type_name && nullable == other.nullable && min == other.min &&
               max == other.max && members == other.members;
    }
    if (fields.size() != other.fields.size()) return false;
    for (size_t i = 0; i < fields.size(); i++) {
        if (fields[i].name != other.fields[i].name || !fields[i].type.same_type(other.fields[i].type)) {
            return false;
        }
    }
    return true;
}

inline size_t TypeDescriptor::leaf_count() const {
    if (is_predefined()) return 1;
    size_t n = 0;
    for (const auto& f : fields) n += f.type.leaf_count();
    return n;
}

// ============================================================================
// Value - any LJON value
// ============================================================================
class Value {
public:
    Value() : data_(std::monostate{}) {}
    Value(std::nullptr_t) : data_(std::monostate{}) {}
    Value(bool v) : data_(v) {}
    template<typename T,
             typename = std::enable_if_t<std::is_integral_v<T> && !std::is_same_v<T, bool>>>
    Value(T v) : data_(static_cast<int64_t>(v)) {}
    Value(double v) : data_(v) {}
    Value(const std::string& v) : data_(v) {}
    Value(std::string&& v) : data_(std::move(v)) {}
    Value(std::string_view v) : data_(std::string(v)) {}
    Value(const char* v) : data_(std::string(v)) {}
    Value(std::shared_ptr<Object> v) {
        if (v) data_ = std::move(v);
    }
    Value(std::shared_ptr<Array> v) {
        if (v) data_ = std::move(v);
    }

    bool is_null() const { return std::holds_alternative<std::monostate>(data_); }
    bool is_bool() const { return std::holds_alternative<bool>(data_); }
    bool is_int() const { return std::holds_alternative<int64_t>(data_); }
    bool is_float() const { return std::holds_alternative<double>(data_); }
    bool is_string() const { return std::holds_alternative<std::string>(data_); }
    bool is_object() const { return std::holds_alternative<std::shared_ptr<Object>>(data_); }
    bool is_array() const { return std::holds_alternative<std::shared_ptr<Array>>(data_); }
    bool is_scalar() const { return !is_object() && !is_array(); }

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
    // An int and a float are different values, as in the format.
    bool equals(const Value& other) const;

private:
    friend class Object;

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
// Array
// ============================================================================
class Array {
public:
    Array() = default;
    Array(const TypeDescriptor& type) : type_(type) {}

    // The declared type. An array without one is written with an inferred type.
    void set_type(const TypeDescriptor& type) { type_ = type; }
    const std::optional<TypeDescriptor>& get_type() const { return type_; }

    void push_back(const Value& value) { elements_.push_back(value); }
    void push_back(Value&& value) { elements_.push_back(std::move(value)); }

    size_t size() const { return elements_.size(); }
    bool empty() const { return elements_.empty(); }

    Value& operator[](size_t index) { return elements_[index]; }
    const Value& operator[](size_t index) const { return elements_[index]; }

    Value& at(size_t index) {
        if (index >= elements_.size()) throw std::out_of_range("Array index out of range");
        return elements_[index];
    }
    const Value& at(size_t index) const {
        if (index >= elements_.size()) throw std::out_of_range("Array index out of range");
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
// Object - entries in document order; duplicate keys are kept. Lookup by key
// is a linear scan and returns the LAST entry with that key.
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
    void append(const std::string& key, Value value) { entries_.emplace_back(key, std::move(value)); }

    bool contains(const std::string& key) const { return const_cast<Object*>(this)->find(key) != nullptr; }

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
    if (is_object()) {
        const Object& a = *as_object();
        const Object& b = *other.as_object();
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); i++) {
            if (a.entries()[i].first != b.entries()[i].first ||
                !a.entries()[i].second.equals(b.entries()[i].second)) {
                return false;
            }
        }
        return true;
    }
    if (is_array()) {
        const Array& a = *as_array();
        const Array& b = *other.as_array();
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); i++) {
            if (!a[i].equals(b[i])) return false;
        }
        return true;
    }
    return data_ == other.data_;
}

// ============================================================================
// Results, options, events
// ============================================================================
struct ParseResult {
    Value value;                      // the root: an object, an array or a scalar
    std::shared_ptr<Object> object;   // the root object; null when the root is not an object
    std::string error;                // "line N: message", empty on success
    size_t line = 0;                  // 1-based line of the error, 0 if not line-related
    bool success = false;

    explicit operator bool() const { return success; }
};

struct ParseOptions {
    // Maximum nesting of open objects/arrays below the document root.
    size_t max_depth = 128;
};

struct WriteOptions {
    unsigned indent = 2;    // spaces per open block (cosmetic)
    bool counts = false;    // write closers as ]N
    bool typed = true;      // false: the untyped canonical variant (section 10)
};

// Thrown by the reader internals and by format(); line is 1-based, 0 if none.
struct ParseError : std::runtime_error {
    size_t line;
    ParseError(size_t l, const std::string& msg) : std::runtime_error(msg), line(l) {}
};

// Receives a document as a stream of events, in document order.
// A null key means: array element, or the root value.
struct Handler {
    virtual ~Handler() = default;
    virtual void entry(const std::string& key, const Value& value) = 0;   // scalar entry of an object
    virtual void begin_object(const std::string* key) = 0;
    virtual void end_object() = 0;
    virtual void begin_array(const std::string* key, const TypeDescriptor& type) = 0;
    virtual void element(const Value& value) = 0;   // scalar element; a row arrives as an object value
    virtual void end_array() = 0;
    virtual void root_scalar(const Value& value) = 0;
};

namespace detail {

constexpr size_t npos = std::string_view::npos;

// ---- character classes (ASCII only, independent of the C locale) ----------

inline bool is_digit(char c) { return c >= '0' && c <= '9'; }
inline bool is_ident_start(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
inline bool is_ident_char(char c) { return is_ident_start(c) || is_digit(c); }
inline bool is_blank(char c) { return c == ' ' || c == '\t'; }
inline bool is_control(char c) {
    unsigned char u = static_cast<unsigned char>(c);
    return u < 0x20 || u == 0x7F;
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

// Length of the int prefix of s: [ "-" ] ( "0" | nonzero { digit } ); 0 if none.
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

// decimal = int [ frac ]
inline bool match_decimal(std::string_view s) {
    size_t i = int_prefix(s);
    if (i == 0) return false;
    if (i == s.size()) return true;
    if (s[i] != '.') return false;
    ++i;
    size_t start = i;
    while (i < s.size() && is_digit(s[i])) ++i;
    return i != start && i == s.size();
}

// float = int ( frac [ exp ] | exp )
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

// s matches the int or float grammar. False when the magnitude is too large
// for an IEEE-754 binary64; underflow reads as 0 or a subnormal.
inline bool parse_double(std::string_view s, double& out) {
#if LJON_HAS_FP_CHARCONV
    auto r = std::from_chars(s.data(), s.data() + s.size(), out);
    if (r.ec == std::errc()) return true;
#endif
    std::string text(s);
    const char* point = std::localeconv()->decimal_point;
    if (point && point[0] != '.' && point[0] != '\0') {
        size_t dot = text.find('.');
        if (dot != std::string::npos) text.replace(dot, 1, point);
    }
    out = std::strtod(text.c_str(), nullptr);
    return out - out == 0;   // false for an overflow to infinity
}

// Shortest digits d1 d2 ... dn with d = d1.d2...dn * 10^exp10 (d finite, > 0).
inline void shortest_digits(double d, std::string& digits, int& exp10) {
    char buf[64];
#if LJON_HAS_FP_CHARCONV
    auto r = std::to_chars(buf, buf + sizeof(buf) - 1, d, std::chars_format::scientific);
    *r.ptr = '\0';
#else
    // snprintf and strtod share the C locale, so the text reads back as written.
    for (int precision = 0; precision <= 17; precision++) {
        std::snprintf(buf, sizeof(buf), "%.*e", precision, d);
        if (std::strtod(buf, nullptr) == d) break;
    }
#endif
    std::string_view text(buf);
    size_t e = text.find('e');
    digits.clear();
    for (char c : text.substr(0, e)) {
        if (is_digit(c)) digits += c;
    }
    while (digits.size() > 1 && digits.back() == '0') digits.pop_back();
    exp10 = std::atoi(buf + e + 1);
}

// Canonical float text (specification section 10). keep_float appends ".0" to
// an integer-valued result in plain notation, so that it reads back as a float.
inline std::string format_double(double d, bool keep_float) {
    if (!(d - d == 0)) throw std::runtime_error("LJON cannot represent a non-finite float");
    if (d == 0) return keep_float ? "0.0" : "0";
    std::string digits;
    int exp10 = 0;
    shortest_digits(d < 0 ? -d : d, digits, exp10);
    std::string out = d < 0 ? "-" : "";
    const int n = static_cast<int>(digits.size());
    if (exp10 >= -6 && exp10 <= 20) {
        if (exp10 < 0) {
            out += "0.";
            out.append(static_cast<size_t>(-exp10 - 1), '0');
            out += digits;
        } else if (n <= exp10 + 1) {
            out += digits;
            out.append(static_cast<size_t>(exp10 + 1 - n), '0');
            if (keep_float) out += ".0";
        } else {
            out.append(digits, 0, static_cast<size_t>(exp10 + 1));
            out += '.';
            out.append(digits, static_cast<size_t>(exp10 + 1), std::string::npos);
        }
    } else {
        out += digits[0];
        if (n > 1) {
            out += '.';
            out.append(digits, 1, std::string::npos);
        }
        out += 'e';
        out += exp10 < 0 ? '-' : '+';
        out += std::to_string(exp10 < 0 ? -exp10 : exp10);
    }
    return out;
}

// Exact comparison of two texts matching the decimal grammar: -1, 0 or 1.
inline int compare_decimal(std::string_view a, std::string_view b) {
    auto split = [](std::string_view s, bool& negative, std::string_view& whole, std::string_view& frac) {
        negative = !s.empty() && s[0] == '-';
        if (negative) s.remove_prefix(1);
        size_t dot = s.find('.');
        whole = s.substr(0, dot);
        frac = dot == npos ? std::string_view() : s.substr(dot + 1);
        while (!frac.empty() && frac.back() == '0') frac.remove_suffix(1);
        if (whole == "0" && frac.empty()) negative = false;
    };
    bool na, nb;
    std::string_view wa, fa, wb, fb;
    split(a, na, wa, fa);
    split(b, nb, wb, fb);
    if (na != nb) return na ? -1 : 1;
    int c = 0;
    if (wa.size() != wb.size()) c = wa.size() < wb.size() ? -1 : 1;
    else if (wa != wb) c = wa < wb ? -1 : 1;
    else if (fa != fb) c = fa < fb ? -1 : 1;
    return na ? -c : c;
}

// ---- dates (specification section 5.6) ---------------------------------------

inline bool valid_isodate(std::string_view s) {
    auto num = [&](size_t at, size_t len, int& out) {
        if (at + len > s.size()) return false;
        out = 0;
        for (size_t i = at; i < at + len; i++) {
            if (!is_digit(s[i])) return false;
            out = out * 10 + (s[i] - '0');
        }
        return true;
    };
    int y, m, d;
    if (!num(0, 4, y) || s.size() < 10 || s[4] != '-' || !num(5, 2, m) || s[7] != '-' || !num(8, 2, d)) return false;
    static const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m < 1 || m > 12 || d < 1) return false;
    bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
    if (d > days[m - 1] + (m == 2 && leap ? 1 : 0)) return false;
    if (s.size() == 10) return true;
    int hh, mm, ss;
    if (s[10] != 'T' || !num(11, 2, hh) || s.size() < 16 || s[13] != ':' || !num(14, 2, mm)) return false;
    if (hh > 23 || mm > 59) return false;
    size_t i = 16;
    if (i < s.size() && s[i] == ':') {
        if (!num(i + 1, 2, ss) || ss > 60) return false;
        i += 3;
        if (i < s.size() && s[i] == '.') {
            size_t start = ++i;
            while (i < s.size() && is_digit(s[i])) ++i;
            if (i == start) return false;
        }
    }
    if (i == s.size()) return true;
    if (s[i] == 'Z') return i + 1 == s.size();
    if (s[i] != '+' && s[i] != '-') return false;
    return i + 6 == s.size() && num(i + 1, 2, hh) && s[i + 3] == ':' && num(i + 4, 2, mm) && hh <= 23 && mm <= 59;
}

// ---- quoted values -------------------------------------------------------------

// Index just past the closing quote of the quoted value starting at pos; npos
// if it is not terminated.
inline size_t quoted_end(std::string_view s, size_t pos) {
    size_t i = pos + 1;
    while (i < s.size()) {
        if (s[i] == '"') {
            if (i + 1 < s.size() && s[i + 1] == '"') {
                i += 2;
                continue;
            }
            return i + 1;
        }
        ++i;
    }
    return npos;
}

inline int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// tok starts with '"' and must end with the matching closing quote. Returns an
// error message, or an empty string on success.
inline std::string unquote(std::string_view tok, std::string& out) {
    out.clear();
    size_t i = 1;
    while (true) {
        if (i >= tok.size()) return "unterminated quoted value";
        char c = tok[i];
        if (c == '"') {
            if (i + 1 < tok.size() && tok[i + 1] == '"') {
                out += '"';
                i += 2;
                continue;
            }
            if (i + 1 != tok.size()) return "unexpected text after the closing quote";
            return "";
        }
        if (c == '\\') {
            if (i + 1 >= tok.size()) return "unterminated quoted value";
            char e = tok[i + 1];
            if (e == 'n') out += '\n';
            else if (e == 'r') out += '\r';
            else if (e == 't') out += '\t';
            else if (e == '\\') out += '\\';
            else if (e == 'u') {
                uint32_t cp = 0;
                for (size_t k = 0; k < 4; k++) {
                    int h = i + 2 + k < tok.size() ? hex_digit(tok[i + 2 + k]) : -1;
                    if (h < 0) return "\\u must be followed by four hexadecimal digits";
                    cp = (cp << 4) | static_cast<uint32_t>(h);
                }
                if (cp >= 0xD800 && cp <= 0xDFFF) return "\\u escape names a surrogate";
                append_utf8(out, cp);
                i += 4;
            } else {
                return std::string("invalid escape '\\") + e + "' (use \\\\ for a backslash)";
            }
            i += 2;
            continue;
        }
        if (is_control(c)) return "control character in quoted value (use an escape)";
        out += c;
        ++i;
    }
}

inline std::string quote(std::string_view s) {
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

// "]" or "]" followed only by digits.
inline bool is_closer_shaped(std::string_view s) {
    if (s.empty() || s[0] != ']') return false;
    for (size_t i = 1; i < s.size(); i++) {
        if (!is_digit(s[i])) return false;
    }
    return true;
}

// ---- types ---------------------------------------------------------------------

// Checks v against the scalar type t (typing already done). Returns an error
// message, or an empty string.
inline std::string check_constraints(const TypeDescriptor& t, const Value& v) {
    if (v.is_null() || t.is_any()) return "";
    if (!t.members.empty()) {
        for (const auto& m : t.members) {
            if (v.is_string() && m == v.as_string()) return "";
        }
        return "'" + v.as_string() + "' is not one of the allowed values";
    }
    if (t.min.empty() && t.max.empty()) return "";
    int below = 0, above = 0;   // sign of value-min and value-max
    if (t.type_name == "int") {
        int64_t n = v.as_int(), bound = 0;
        if (!t.min.empty()) { parse_int64(t.min, bound); below = n < bound ? -1 : 0; }
        if (!t.max.empty()) { parse_int64(t.max, bound); above = n > bound ? 1 : 0; }
    } else if (t.type_name == "float") {
        double n = v.as_float(), bound = 0;
        if (!t.min.empty()) { parse_double(t.min, bound); below = n < bound ? -1 : 0; }
        if (!t.max.empty()) { parse_double(t.max, bound); above = n > bound ? 1 : 0; }
    } else {
        if (!t.min.empty()) below = compare_decimal(v.as_string(), t.min) < 0 ? -1 : 0;
        if (!t.max.empty()) above = compare_decimal(v.as_string(), t.max) > 0 ? 1 : 0;
    }
    if (below < 0) return "value is below the minimum " + t.min;
    if (above > 0) return "value is above the maximum " + t.max;
    return "";
}

// Text of a type as written inside < >, without any alias.
inline std::string type_text(const TypeDescriptor& t);

inline std::string key_text(const std::string& key) { return is_identifier(key) ? key : quote(key); }

inline std::string type_text(const TypeDescriptor& t) {
    if (t.is_predefined()) {
        std::string out = t.type_name;
        if (!t.members.empty()) {
            out += '(';
            for (size_t i = 0; i < t.members.size(); i++) {
                if (i) out += '|';
                out += t.members[i];
            }
            out += ')';
        } else if (!t.min.empty() || !t.max.empty()) {
            out += '(' + t.min + ".." + t.max + ')';
        }
        if (t.nullable) out += '?';
        return out;
    }
    std::string out = "{";
    for (size_t i = 0; i < t.fields.size(); i++) {
        if (i) out += ',';
        out += key_text(t.fields[i].name);
        if (!t.fields[i].type.is_any()) out += '<' + type_text(t.fields[i].type) + '>';
    }
    return out + "}";
}

// Parses type declarations and keeps the alias registry.
class TypeParser {
public:
    // body[pos] is just after '<'. Parses up to and including the closing '>'.
    // definition is set when the declaration defined an alias.
    // Throws std::runtime_error with a message (no line).
    TypeDescriptor parse(std::string_view body, size_t& pos, bool* definition = nullptr) {
        TypeDescriptor t = expression(body, pos, true, definition);
        expect(body, pos, '>', "to close the type declaration");
        return t;
    }

    // A key at body[pos]: an identifier or a quoted value. False if there is none.
    static bool key(std::string_view body, size_t& pos, std::string& out) {
        if (pos < body.size() && body[pos] == '"') {
            size_t end = quoted_end(body, pos);
            if (end == npos) throw std::runtime_error("unterminated quoted value");
            std::string err = unquote(body.substr(pos, end - pos), out);
            if (!err.empty()) throw std::runtime_error(err);
            pos = end;
            return true;
        }
        if (pos >= body.size() || !is_ident_start(body[pos])) return false;
        size_t start = pos;
        while (pos < body.size() && is_ident_char(body[pos])) ++pos;
        out = std::string(body.substr(start, pos - start));
        return true;
    }

private:
    std::map<std::string, TypeDescriptor, std::less<>> aliases_;

    [[noreturn]] static void fail(const std::string& msg) { throw std::runtime_error(msg); }

    static void expect(std::string_view body, size_t& pos, char c, const char* where) {
        if (pos >= body.size() || body[pos] != c) fail(std::string("expected '") + c + "' " + where);
        ++pos;
    }

    static std::string_view identifier(std::string_view body, size_t& pos, const char* what) {
        if (pos >= body.size() || !is_ident_start(body[pos])) fail(std::string("expected ") + what);
        size_t start = pos;
        while (pos < body.size() && is_ident_char(body[pos])) ++pos;
        return body.substr(start, pos - start);
    }

    TypeDescriptor expression(std::string_view body, size_t& pos, bool top, bool* definition) {
        if (pos < body.size() && body[pos] == '{') return compound(body, pos);
        std::string_view name = identifier(body, pos, "a type name");
        if (top && pos < body.size() && body[pos] == ':') {
            ++pos;
            if (TypeDescriptor::is_scalar_name(name)) fail("alias name '" + std::string(name) + "' is a predefined type");
            TypeDescriptor t;
            if (pos < body.size() && body[pos] == '{') {
                t = compound(body, pos);
            } else {
                std::string_view target = identifier(body, pos, "a type after ':' in the alias definition");
                if (!TypeDescriptor::is_scalar_name(target)) {
                    fail("alias '" + std::string(name) + "' must name a predefined or compound type, not '" +
                         std::string(target) + "'");
                }
                t = scalar(target, body, pos);
            }
            t.alias = std::string(name);
            aliases_.insert_or_assign(std::string(name), t);
            if (definition) *definition = true;
            return t;
        }
        if (TypeDescriptor::is_scalar_name(name)) return scalar(name, body, pos);
        auto it = aliases_.find(name);
        if (it == aliases_.end()) fail("unknown type or undefined alias '" + std::string(name) + "'");
        return it->second;
    }

    static TypeDescriptor scalar(std::string_view name, std::string_view body, size_t& pos) {
        TypeDescriptor t = TypeDescriptor::predefined(std::string(name));
        if (pos < body.size() && body[pos] == '(') {
            size_t close = body.find(')', pos);
            if (close == npos) fail("expected ')' to close the constraint");
            std::string_view inner = body.substr(pos + 1, close - pos - 1);
            pos = close + 1;
            if (name == "string") {
                size_t start = 0;
                while (true) {
                    size_t bar = inner.find('|', start);
                    std::string_view member = inner.substr(start, bar == npos ? npos : bar - start);
                    if (member.empty()) fail("empty member in the list of allowed values");
                    for (char c : member) {
                        if (!is_ident_char(c) && c != '.' && c != '-') {
                            fail("invalid character in allowed value '" + std::string(member) + "'");
                        }
                    }
                    t.members.emplace_back(member);
                    if (bar == npos) break;
                    start = bar + 1;
                }
            } else if (name == "int" || name == "float" || name == "decimal") {
                size_t dots = inner.find("..");
                if (dots == npos) fail("expected a range 'min..max'");
                t.min = std::string(inner.substr(0, dots));
                t.max = std::string(inner.substr(dots + 2));
                if (t.min.empty() && t.max.empty()) fail("a range needs at least one bound");
                for (const std::string* bound : {&t.min, &t.max}) {
                    if (bound->empty()) continue;
                    bool ok = name == "int" ? match_int(*bound)
                              : name == "decimal" ? match_decimal(*bound)
                              : match_int(*bound) || match_float(*bound);
                    int64_t i = 0;
                    double d = 0;
                    if (ok && name == "int") ok = parse_int64(*bound, i);
                    if (ok && name == "float") ok = parse_double(*bound, d);
                    if (!ok) fail("'" + *bound + "' is not a valid " + std::string(name) + " bound");
                }
                if (!t.min.empty() && !t.max.empty()) {
                    bool ordered;
                    if (name == "int") {
                        int64_t a = 0, b = 0;
                        parse_int64(t.min, a);
                        parse_int64(t.max, b);
                        ordered = a <= b;
                    } else if (name == "float") {
                        double a = 0, b = 0;
                        parse_double(t.min, a);
                        parse_double(t.max, b);
                        ordered = a <= b;
                    } else {
                        ordered = compare_decimal(t.min, t.max) <= 0;
                    }
                    if (!ordered) fail("range minimum is above its maximum");
                }
            } else {
                fail("type '" + std::string(name) + "' takes no constraint");
            }
        }
        if (pos < body.size() && body[pos] == '?') {
            if (name == "any") fail("'any' is always nullable and takes no '?'");
            t.nullable = true;
            ++pos;
        }
        return t;
    }

    TypeDescriptor compound(std::string_view body, size_t& pos) {
        std::vector<TypeDescriptor::Field> fields;
        ++pos;   // '{'
        while (true) {
            TypeDescriptor::Field field;
            if (!key(body, pos, field.name)) fail("expected a field name in the compound type");
            for (const auto& f : fields) {
                if (f.name == field.name) fail("duplicate field '" + field.name + "' in compound type");
            }
            if (pos < body.size() && body[pos] == '<') {
                ++pos;
                field.type = expression(body, pos, false, nullptr);
                field.type.alias.clear();
                expect(body, pos, '>', "after the field type");
            }
            fields.push_back(std::move(field));
            if (pos < body.size() && body[pos] == ',') {
                ++pos;
                continue;
            }
            expect(body, pos, '}', "or ',' in the compound type");
            return TypeDescriptor::compound(fields);
        }
    }
};

// ---- reader ----------------------------------------------------------------------

// Line-driven reader: feed it one line at a time (without the terminator),
// then call finish(). Events go to the handler. Uses an explicit stack, so
// input nesting never recurses on the C++ stack.
class LineReader {
public:
    LineReader(Handler& handler, const ParseOptions& options) : handler_(handler), options_(options) {
        stack_.push_back(Frame{false, TypeDescriptor(), 0, 0});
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
        if (root_ == Root::Done) fail("content after the end of the root value");

        try {
            if (root_ == Root::Unknown && !decide_root(body)) return;
            if (stack_.back().is_array) {
                array_line(body);
            } else {
                object_line(body);
            }
        } catch (const ParseError&) {
            throw;
        } catch (const std::runtime_error& e) {
            fail(e.what());   // from the type parser
        }
    }

    void finish() {
        if (stack_.size() > 1) {
            const Frame& f = stack_.back();
            // Reported at the line that opened the innermost unclosed block (section 8).
            throw ParseError(f.line, std::string("unclosed ") +
                                         (f.is_array ? "array (missing ']')" : "object (missing ';')"));
        }
    }

    // What the document's root turned out to be.
    bool root_is_object() const { return root_ == Root::Unknown || root_ == Root::Object; }

private:
    struct Frame {
        bool is_array;
        TypeDescriptor type;   // arrays
        size_t count;          // arrays: elements seen
        size_t line;           // line that opened it
    };
    enum class Root { Unknown, Object, Array, Done };

    Handler& handler_;
    ParseOptions options_;
    std::vector<Frame> stack_;
    TypeParser types_;
    Root root_ = Root::Unknown;
    size_t line_no_ = 0;

    [[noreturn]] void fail(const std::string& msg) const { throw ParseError(line_no_, msg); }

    void push(Frame f) {
        if (stack_.size() > options_.max_depth) {
            fail("nesting deeper than " + std::to_string(options_.max_depth) + " levels");
        }
        stack_.push_back(std::move(f));
    }

    void pop() {
        stack_.pop_back();
        if (stack_.size() == 1 && root_ == Root::Array) root_ = Root::Done;
    }

    // Decides the root form from the first content line. False when the line
    // was consumed here.
    bool decide_root(std::string_view body) {
        if (body[0] == '<') {
            if (body.back() == '>') return true;   // a type definition; the root is still open
            root_ = Root::Array;
            open_array(body, 1, nullptr);
            return false;
        }
        size_t pos = 0;
        std::string key;
        bool has_key = false;
        try {
            has_key = TypeParser::key(body, pos, key);
        } catch (const std::runtime_error&) {
            has_key = false;   // not a key; reported when read as a value
        }
        if (has_key && pos < body.size() && (body[pos] == ':' || body[pos] == '<')) {
            root_ = Root::Object;
            return true;
        }
        if (body[0] == ';' || body[0] == ']' ||
            (body[0] != '"' && body.find_first_of(":<") != npos)) {
            root_ = Root::Object;   // not a root scalar: reported as a malformed statement
            return true;
        }
        handler_.root_scalar(inferred(body));
        root_ = Root::Done;
        return false;
    }

    // body[pos] is just after '<' of an array opener; key is null when keyless.
    void open_array(std::string_view body, size_t pos, const std::string* key) {
        TypeDescriptor type = types_.parse(body, pos);
        if (body.substr(pos) != ":[") {
            fail(key ? "expected ':[' after the type declaration of '" + *key +
                           "' (only arrays have a type declaration)"
                     : std::string("expected ':[' after the type declaration"));
        }
        handler_.begin_array(key, type);
        push(Frame{true, std::move(type), 0, line_no_});
    }

    void object_line(std::string_view body) {
        if (body == ";") {
            if (stack_.size() == 1) fail("';' without an open object");
            pop();
            handler_.end_object();
            return;
        }
        if (is_closer_shaped(body)) fail("']' without an open array");
        if (body[0] == '<') {
            if (body.back() != '>') fail("an array needs a key here");
            size_t pos = 1;
            bool definition = false;
            types_.parse(body, pos, &definition);
            if (pos != body.size()) fail("unexpected text after the type definition");
            if (!definition) fail("expected a type definition '<Alias:Type>'");
            return;
        }

        size_t pos = 0;
        std::string key;
        if (!TypeParser::key(body, pos, key)) fail("expected a key");
        if (pos == body.size()) fail("expected ':' after key '" + key + "'");

        if (body[pos] == ':') {
            std::string_view rest = body.substr(pos + 1);
            if (rest.empty()) {
                handler_.begin_object(&key);
                push(Frame{false, TypeDescriptor(), 0, line_no_});
            } else if (rest == "[") {
                fail("array '" + key + "' requires a type declaration, e.g. " + key_text(key) + "<any>:[");
            } else {
                handler_.entry(key, inferred(rest));
            }
        } else if (body[pos] == '<') {
            open_array(body, pos + 1, &key);
        } else {
            fail("expected ':' after key '" + key + "'");
        }
    }

    void array_line(std::string_view body) {
        Frame& frame = stack_.back();
        if (is_closer_shaped(body)) {
            if (body.size() > 1) {
                if (body[1] == '0' && body.size() > 2) fail("closer count has a leading zero");
                if (body.substr(1) != std::to_string(frame.count)) {
                    fail("array has " + std::to_string(frame.count) + " element(s), its closer says " +
                         std::string(body.substr(1)));
                }
            }
            pop();
            handler_.end_array();
            return;
        }
        ++frame.count;
        if (frame.type.is_compound()) {
            row(body, frame.type);
        } else if (frame.type.is_any() && body == ":") {
            handler_.begin_object(nullptr);
            push(Frame{false, TypeDescriptor(), 0, line_no_});
        } else if (frame.type.is_any() && body[0] == '<') {
            open_array(body, 1, nullptr);
        } else {
            handler_.element(typed(body, frame.type));
        }
    }

    void row(std::string_view body, const TypeDescriptor& type) {
        std::vector<std::string_view> cells;
        size_t pos = 0;
        while (true) {
            size_t end;
            if (pos < body.size() && body[pos] == '"') {
                end = quoted_end(body, pos);
                if (end == npos) fail("unterminated quoted value");
                if (end < body.size() && body[end] != ',') fail("expected ',' after the quoted value");
            } else {
                end = body.find(',', pos);
                if (end == npos) end = body.size();
            }
            cells.push_back(body.substr(pos, end - pos));
            if (end == body.size()) break;
            pos = end + 1;
        }
        const size_t leaves = type.leaf_count();
        if (cells.size() != leaves) {
            fail("row has " + std::to_string(cells.size()) + " cell(s), expected " + std::to_string(leaves));
        }
        size_t k = 0;
        handler_.element(row_object(type, cells, k));
    }

    Value row_object(const TypeDescriptor& type, const std::vector<std::string_view>& cells, size_t& k) {
        auto obj = std::make_shared<Object>();
        for (const auto& f : type.fields) {
            if (f.type.is_compound()) {
                obj->append(f.name, row_object(f.type, cells, k));
            } else {
                std::string_view cell = cells[k++];
                if (cell.empty()) fail("empty cell (write ~ for null or \"\" for an empty string)");
                obj->append(f.name, typed(cell, f.type));
            }
        }
        return Value(std::move(obj));
    }

    // ---- scalars ---------------------------------------------------------------

    std::string unquoted(std::string_view tok) const {
        std::string out;
        std::string err = unquote(tok, out);
        if (!err.empty()) fail(err);
        return out;
    }

    void check_bare(std::string_view tok) const {
        if (is_blank(tok.front()) || is_blank(tok.back())) {
            fail("leading or trailing whitespace in an unquoted value (quote it to keep it)");
        }
        for (char c : tok) {
            if (is_control(c)) fail("control character in an unquoted value");
        }
    }

    Value make_int(std::string_view tok) const {
        int64_t v = 0;
        if (!parse_int64(tok, v)) fail("integer '" + std::string(tok) + "' does not fit in 64 bits");
        return Value(v);
    }

    Value make_float(std::string_view tok) const {
        double v = 0;
        if (!parse_double(tok, v)) fail("float '" + std::string(tok) + "' is out of range");
        return Value(v);
    }

    // Typed by its text (specification section 5.3).
    Value inferred(std::string_view tok) const {
        if (tok[0] == '"') return Value(unquoted(tok));
        check_bare(tok);
        if (tok == "~") return Value();
        if (tok == "true") return Value(true);
        if (tok == "false") return Value(false);
        if (match_int(tok)) return make_int(tok);
        if (match_float(tok)) return make_float(tok);
        return Value(tok);
    }

    // Typed by the declared scalar type (specification section 5.4).
    Value typed(std::string_view tok, const TypeDescriptor& type) const {
        if (type.is_any()) return inferred(tok);
        const std::string& name = type.type_name;
        const bool quoted = tok[0] == '"';
        Value v;
        if (!quoted && tok == "~") {
            if (!type.nullable) fail("null where <" + type_text(type) + "> is expected (the type is not nullable)");
            return v;
        }
        if (name == "string" || name == "ISODATE") {
            if (quoted) {
                v = Value(unquoted(tok));
            } else {
                check_bare(tok);
                v = Value(tok);
            }
            if (name == "ISODATE" && !valid_isodate(v.as_string())) {
                fail("'" + v.as_string() + "' is not a valid ISODATE");
            }
        } else {
            if (quoted) fail("quoted value where <" + name + "> is expected");
            check_bare(tok);
            if (name == "int") {
                if (!match_int(tok)) fail("'" + std::string(tok) + "' is not a valid int");
                v = make_int(tok);
            } else if (name == "float") {
                if (!match_int(tok) && !match_float(tok)) fail("'" + std::string(tok) + "' is not a valid float");
                v = make_float(tok);
            } else if (name == "decimal") {
                if (!match_decimal(tok)) fail("'" + std::string(tok) + "' is not a valid decimal");
                v = Value(tok);
            } else {
                if (tok != "true" && tok != "false") fail("'" + std::string(tok) + "' is not a valid bool");
                v = Value(tok == "true");
            }
        }
        std::string err = check_constraints(type, v);
        if (!err.empty()) fail(err);
        return v;
    }
};

// Builds a Value tree from events.
class TreeBuilder : public Handler {
public:
    void entry(const std::string& key, const Value& value) override { object().append(key, value); }

    void begin_object(const std::string* key) override {
        auto child = std::make_shared<Object>();
        Object* raw = child.get();
        add(key, Value(std::move(child)));
        stack_.push_back(Frame{raw, nullptr});
    }
    void end_object() override { stack_.pop_back(); }

    void begin_array(const std::string* key, const TypeDescriptor& type) override {
        auto child = std::make_shared<Array>(type);
        Array* raw = child.get();
        add(key, Value(std::move(child)));
        stack_.push_back(Frame{nullptr, raw});
    }
    void element(const Value& value) override { stack_.back().arr->push_back(value); }
    void end_array() override { stack_.pop_back(); }

    void root_scalar(const Value& value) override {
        root_ = value;
        has_root_ = true;
    }

    // The finished root; an empty object if the document had no content.
    Value take_root() {
        if (!has_root_) return Value(root_object());
        return root_;
    }

private:
    struct Frame {
        Object* obj;
        Array* arr;
    };
    std::vector<Frame> stack_;
    std::shared_ptr<Object> root_object_;
    Value root_;
    bool has_root_ = false;

    std::shared_ptr<Object> root_object() {
        if (!root_object_) root_object_ = std::make_shared<Object>();
        return root_object_;
    }

    Object& object() { return stack_.empty() ? *root_object() : *stack_.back().obj; }

    void add(const std::string* key, Value v) {
        if (stack_.empty()) {
            if (key) {
                root_object()->append(*key, std::move(v));
            } else {
                root_ = std::move(v);   // root array
                has_root_ = true;
            }
        } else if (stack_.back().arr) {
            stack_.back().arr->push_back(std::move(v));
        } else {
            stack_.back().obj->append(*key, std::move(v));
        }
    }
};

} // namespace detail

// ============================================================================
// Parser - reads LJON text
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
        detail::TreeBuilder tree;
        ParseResult result = parse_events(in, tree, options);
        finish(result, tree);
        return result;
    }

    static ParseResult parse_string(std::string_view content, const ParseOptions& options = {}) {
        detail::TreeBuilder tree;
        ParseResult result = parse_events(content, tree, options);
        finish(result, tree);
        return result;
    }

    // Event interface: the document is reported to the handler as it is read,
    // without building a tree. On failure, events already delivered stand.
    static ParseResult parse_events(std::istream& in, Handler& handler, const ParseOptions& options = {}) {
        return run(handler, options, [&](detail::LineReader& reader) {
            std::string line;
            while (std::getline(in, line)) reader.line(line);
            if (in.bad()) throw ParseError(0, "read error");
        });
    }

    static ParseResult parse_events(std::string_view content, Handler& handler, const ParseOptions& options = {}) {
        return run(handler, options, [&](detail::LineReader& reader) {
            size_t pos = 0;
            while (pos < content.size()) {
                size_t nl = content.find('\n', pos);
                if (nl == std::string_view::npos) nl = content.size();
                reader.line(content.substr(pos, nl - pos));
                pos = nl + 1;
            }
        });
    }

private:
    static void finish(ParseResult& result, detail::TreeBuilder& tree) {
        if (!result.success) return;
        result.value = tree.take_root();
        if (result.value.is_object()) result.object = result.value.as_object();
    }

    template<typename Feed>
    static ParseResult run(Handler& handler, const ParseOptions& options, Feed&& feed) {
        ParseResult result;
        try {
            detail::LineReader reader(handler, options);
            feed(reader);
            reader.finish();
            result.success = true;
        } catch (const ParseError& e) {
            result.line = e.line;
            result.error = e.line ? "line " + std::to_string(e.line) + ": " + e.what() : e.what();
        } catch (const std::exception& e) {
            result.error = e.what();
        }
        return result;
    }
};

// ============================================================================
// StreamWriter - writes a document incrementally, one statement at a time.
//
// Nothing is buffered beyond the current line, so arrays of any length can be
// written as their elements become available; with WriteOptions::counts the
// closer states how many were written. Throws std::runtime_error on misuse
// and for data that cannot be represented.
// ============================================================================
class StreamWriter {
public:
    explicit StreamWriter(std::ostream& out, const WriteOptions& options = {}) : out_(out), options_(options) {}

    // A scalar entry of the current object.
    void entry(const std::string& key, const Value& value) {
        need_object("entry");
        if (!value.is_scalar()) fail("entry() takes a scalar value");
        line(detail::key_text(checked(key)) + ":" + inferred_text(value, Position::Entry));
    }

    // Opens a nested object: with a key inside an object, without inside an `any` array.
    void begin_object(const std::string& key) {
        need_object("begin_object(key)");
        line(detail::key_text(checked(key)) + ":");
        push(false, TypeDescriptor());
    }
    void begin_object() {
        need_any("begin_object()");
        ++stack_.back().count;
        line(":");
        push(false, TypeDescriptor());
    }
    void end_object() {
        if (stack_.empty() || stack_.back().is_array) fail("end_object() without an open object");
        stack_.pop_back();
        line(";");
    }

    // Opens an array: with a key inside an object, without inside an `any`
    // array or as the root of the document.
    void begin_array(const std::string& key, const TypeDescriptor& type) {
        need_object("begin_array(key, type)");
        line(detail::key_text(checked(key)) + "<" + declaration(type) + ">:[");
        push(true, type);
    }
    void begin_array(const TypeDescriptor& type) {
        if (stack_.empty()) {
            if (started_) fail("a root array must be the first statement");
            root_closed_ = true;
        } else {
            need_any("begin_array(type)");
            ++stack_.back().count;
        }
        line("<" + declaration(type) + ">:[");
        push(true, type);
    }

    // One element of the current array: a scalar, or for a compound array an
    // object holding the row.
    void element(const Value& value) {
        if (stack_.empty() || !stack_.back().is_array) fail("element() without an open array");
        Frame& frame = stack_.back();
        std::string text;
        if (frame.type.is_compound()) {
            if (!value.is_object()) fail("element of a compound array is not an object");
            bool first = true;
            row(frame.type, *value.as_object(), text, first);
        } else {
            if (!value.is_scalar()) fail("element() takes a scalar; use begin_object()/begin_array() for nested values");
            text = typed_text(value, frame.type, Position::Element);
        }
        ++frame.count;
        line(text);
    }

    void end_array() {
        if (stack_.empty() || !stack_.back().is_array) fail("end_array() without an open array");
        size_t count = stack_.back().count;
        stack_.pop_back();
        line(options_.counts ? "]" + std::to_string(count) : "]");
    }

    // A document that is a single scalar.
    void root_scalar(const Value& value) {
        if (started_ || !value.is_scalar()) fail("a root scalar must be the only statement");
        root_closed_ = true;
        line(inferred_text(value, Position::Root));
    }

    // Defines an alias up front: <Alias:Type>.
    void define(const TypeDescriptor& type) {
        need_object("define");
        if (type.alias.empty()) fail("define() needs a type with an alias");
        validate(type);
        aliases_.insert_or_assign(type.alias, type);
        const bool started = started_;
        line("<" + type.alias + ":" + detail::type_text(type) + ">");
        started_ = started;   // a definition is not content
    }

    // Checks that every block was closed.
    void finish() {
        if (!stack_.empty()) fail("document finished with an open block");
    }

private:
    enum class Position { Entry, Element, Cell, Root };
    struct Frame {
        bool is_array;
        TypeDescriptor type;
        size_t count;
    };

    std::ostream& out_;
    WriteOptions options_;
    std::vector<Frame> stack_;
    std::map<std::string, TypeDescriptor> aliases_;
    bool started_ = false;
    bool root_closed_ = false;   // the root is an array or a scalar

    [[noreturn]] static void fail(const std::string& msg) { throw std::runtime_error("LJON write: " + msg); }

    void line(const std::string& text) {
        for (size_t i = 0; i < stack_.size() * options_.indent; i++) out_ << ' ';
        out_ << text << '\n';
        started_ = true;
    }

    void push(bool is_array, TypeDescriptor type) {
        if (stack_.size() >= 1024) fail("nesting too deep (cyclic data?)");
        stack_.push_back(Frame{is_array, std::move(type), 0});
    }

    void need_object(const char* what) const {
        if (stack_.empty() ? root_closed_ : stack_.back().is_array) {
            fail(std::string(what) + " is valid only inside an object");
        }
    }
    void need_any(const char* what) const {
        if (stack_.empty() || !stack_.back().is_array || !stack_.back().type.is_any()) {
            fail(std::string(what) + " is valid only inside an `any` array");
        }
    }

    static const std::string& checked(const std::string& s) {
        if (!detail::valid_utf8(s)) fail("string is not valid UTF-8");
        return s;
    }

    static void validate(const TypeDescriptor& type) {
        if (type.is_predefined()) {
            if (!TypeDescriptor::is_scalar_name(type.type_name)) fail("'" + type.type_name + "' is not a predefined type");
            if (type.is_any() && (type.nullable || !type.min.empty() || !type.max.empty() || !type.members.empty())) {
                fail("'any' takes neither a constraint nor '?'");
            }
        } else {
            if (type.fields.empty()) fail("compound type without fields");
            for (size_t i = 0; i < type.fields.size(); i++) {
                checked(type.fields[i].name);
                validate(type.fields[i].type);
                for (size_t j = 0; j < i; j++) {
                    if (type.fields[j].name == type.fields[i].name) fail("duplicate field '" + type.fields[i].name + "'");
                }
            }
        }
        if (!type.alias.empty() &&
            (!detail::is_identifier(type.alias) || TypeDescriptor::is_scalar_name(type.alias))) {
            fail("'" + type.alias + "' is not a valid alias name");
        }
    }

    // The text between < and > of an opener: alias reference, definition, or plain type.
    std::string declaration(const TypeDescriptor& type) {
        validate(type);
        if (type.alias.empty()) return detail::type_text(type);
        auto it = aliases_.find(type.alias);
        if (it != aliases_.end() && it->second.same_type(type)) return type.alias;
        aliases_.insert_or_assign(type.alias, type);
        return type.alias + ":" + detail::type_text(type);
    }

    static std::string string_text(const std::string& s, Position position, bool inferred, bool any_array) {
        using namespace detail;
        checked(s);
        bool q = s.empty() || is_blank(s.front()) || is_blank(s.back()) || s.front() == '"';
        for (char c : s) q = q || is_control(c);
        if (inferred) {
            q = q || s == "~" || s == "true" || s == "false" || match_int(s) || match_float(s);
        } else {
            q = q || s == "~";
        }
        if (!q) {
            switch (position) {
                case Position::Entry: q = s == "["; break;
                case Position::Element:
                    q = s[0] == '#' || s[0] == ']' || (any_array && (s == ":" || s[0] == '<'));
                    break;
                case Position::Cell: q = s[0] == '#' || s[0] == ']' || s.find(',') != std::string::npos; break;
                case Position::Root:
                    q = s[0] == '#' || s[0] == ';' || s[0] == ']' || s.find(':') != std::string::npos ||
                        s.find('<') != std::string::npos || s.compare(0, 3, "\xEF\xBB\xBF") == 0;
                    break;
            }
        }
        return q ? quote(s) : s;
    }

    static std::string inferred_text(const Value& v, Position position, bool any_array = false) {
        if (v.is_null()) return "~";
        if (v.is_bool()) return v.as_bool() ? "true" : "false";
        if (v.is_int()) return std::to_string(v.as_int());
        if (v.is_float()) return detail::format_double(v.as_float(), true);
        return string_text(v.as_string(), position, true, any_array);
    }

    static std::string typed_text(const Value& v, const TypeDescriptor& type, Position position) {
        if (type.is_any()) return inferred_text(v, position, true);
        const std::string& name = type.type_name;
        if (v.is_null()) {
            if (!type.nullable) fail("null in a non-nullable <" + detail::type_text(type) + ">");
            return "~";
        }
        std::string text;
        if (name == "int" && v.is_int()) text = std::to_string(v.as_int());
        else if (name == "float" && v.is_float()) text = detail::format_double(v.as_float(), false);
        else if (name == "float" && v.is_int()) text = std::to_string(v.as_int());
        else if (name == "bool" && v.is_bool()) text = v.as_bool() ? "true" : "false";
        else if (name == "string" && v.is_string()) text = string_text(v.as_string(), position, false, false);
        else if (name == "decimal" && v.is_string() && detail::match_decimal(v.as_string())) text = v.as_string();
        else if (name == "ISODATE" && v.is_string() && detail::valid_isodate(v.as_string())) text = v.as_string();
        else fail("value does not match its declared type <" + detail::type_text(type) + ">");
        std::string err = detail::check_constraints(type, name == "float" && v.is_int() ? Value(v.as_float()) : v);
        if (!err.empty()) fail(err);
        return text;
    }

    void row(const TypeDescriptor& type, const Object& obj, std::string& text, bool& first) {
        for (const auto& entry : obj) {
            bool known = false;
            for (const auto& f : type.fields) known = known || f.name == entry.first;
            if (!known) fail("row field '" + entry.first + "' is not in the array type");
        }
        for (const auto& f : type.fields) {
            const Value& v = obj.get(f.name);
            if (f.type.is_compound()) {
                if (!v.is_object()) fail("field '" + f.name + "' must hold an object");
                row(f.type, *v.as_object(), text, first);
            } else {
                if (!v.is_scalar()) fail("field '" + f.name + "' must hold a scalar");
                if (!first) text += ',';
                first = false;
                text += typed_text(v, f.type, Position::Cell);
            }
        }
    }
};

namespace detail {

// Replays events into a StreamWriter.
class WriteHandler : public Handler {
public:
    explicit WriteHandler(StreamWriter& writer) : w_(writer) {}
    void entry(const std::string& key, const Value& value) override { w_.entry(key, value); }
    void begin_object(const std::string* key) override { key ? w_.begin_object(*key) : w_.begin_object(); }
    void end_object() override { w_.end_object(); }
    void begin_array(const std::string* key, const TypeDescriptor& type) override {
        key ? w_.begin_array(*key, type) : w_.begin_array(type);
    }
    void element(const Value& value) override { w_.element(value); }
    void end_array() override { w_.end_array(); }
    void root_scalar(const Value& value) override { w_.root_scalar(value); }

private:
    StreamWriter& w_;
};

// ---- canonical type inference (specification section 10) ---------------------

// Widens `kind` ("" = none yet) to cover scalar v. False when kinds are mixed.
inline bool widen(std::string& kind, const Value& v) {
    std::string k = v.is_bool() ? "bool" : v.is_int() ? "int" : v.is_float() ? "float" : "string";
    if (kind.empty() || kind == k) { kind = k; return true; }
    if ((kind == "int" && k == "float") || (kind == "float" && k == "int")) { kind = "float"; return true; }
    return false;
}

// The scalar type of a column or array of scalars (rule 2).
inline TypeDescriptor scalar_type_of(const std::vector<const Value*>& values, bool typed) {
    std::string kind;
    bool has_null = false, mixed = false;
    for (const Value* v : values) {
        if (v->is_null()) has_null = true;
        else if (!widen(kind, *v)) mixed = true;
    }
    if (!typed || mixed || kind.empty()) return TypeDescriptor::predefined("any");
    return TypeDescriptor::predefined(kind, has_null);
}

// Rule 3: fills `type` when the objects share one uniform shape.
inline bool uniform_type(const std::vector<const Object*>& objects, bool typed, TypeDescriptor& type) {
    const Object& first = *objects[0];
    if (first.empty()) return false;
    std::vector<TypeDescriptor::Field> fields;
    for (const Object* o : objects) {
        if (o->size() != first.size()) return false;
    }
    for (size_t i = 0; i < first.size(); i++) {
        const std::string& name = first.entries()[i].first;
        for (size_t j = 0; j < i; j++) {
            if (first.entries()[j].first == name) return false;   // duplicate key
        }
        std::vector<const Value*> column;
        std::vector<const Object*> children;
        bool scalars = true, objs = true;
        for (const Object* o : objects) {
            if (!o->contains(name)) return false;
            const Value& v = o->get(name);
            column.push_back(&v);
            if (v.is_object()) {
                scalars = false;
                children.push_back(v.as_object().get());
            } else if (v.is_scalar()) {
                objs = false;
            } else {
                return false;
            }
        }
        TypeDescriptor::Field field(name);
        if (scalars) {
            field.type = scalar_type_of(column, typed);
        } else if (!objs || !uniform_type(children, typed, field.type)) {
            return false;
        }
        fields.push_back(std::move(field));
    }
    type = TypeDescriptor::compound(fields);
    return true;
}

inline TypeDescriptor infer_type(const Array& arr, bool typed) {
    if (arr.empty()) return TypeDescriptor::predefined("any");
    std::vector<const Value*> scalars;
    std::vector<const Object*> objects;
    for (const Value& v : arr) {
        if (v.is_scalar()) scalars.push_back(&v);
        else if (v.is_object()) objects.push_back(v.as_object().get());
    }
    if (scalars.size() == arr.size()) return scalar_type_of(scalars, typed);
    TypeDescriptor type;
    if (objects.size() == arr.size() && uniform_type(objects, typed, type)) return type;
    return TypeDescriptor::predefined("any");
}

// Writes a Value tree through a StreamWriter.
class TreeWriter {
public:
    TreeWriter(StreamWriter& writer, const WriteOptions& options) : w_(writer), options_(options) {}

    void root(const Value& v) {
        if (v.is_object()) fields(*v.as_object());
        else if (v.is_array()) array(nullptr, *v.as_array());
        else w_.root_scalar(v);
    }

    void fields(const Object& obj) {
        for (const auto& [key, value] : obj) {
            if (value.is_object()) {
                w_.begin_object(key);
                fields(*value.as_object());
                w_.end_object();
            } else if (value.is_array()) {
                array(&key, *value.as_array());
            } else {
                w_.entry(key, value);
            }
        }
    }

private:
    StreamWriter& w_;
    WriteOptions options_;

    void array(const std::string* key, const Array& arr) {
        TypeDescriptor type = arr.get_type() ? *arr.get_type() : infer_type(arr, options_.typed);
        key ? w_.begin_array(*key, type) : w_.begin_array(type);
        for (const Value& v : arr) {
            if (type.is_any() && v.is_object()) {
                w_.begin_object();
                fields(*v.as_object());
                w_.end_object();
            } else if (type.is_any() && v.is_array()) {
                array(nullptr, *v.as_array());
            } else {
                w_.element(v);
            }
        }
        w_.end_array();
    }
};

} // namespace detail

// ============================================================================
// Writer - serializes a Value tree as LJON text
//
// An Array that carries a TypeDescriptor is written with it; one without gets
// the canonical type of specification section 10. Throws std::runtime_error
// for data LJON cannot represent.
// ============================================================================
class Writer {
public:
    static void write(std::ostream& out, const Value& root, const WriteOptions& options = {}) {
        StreamWriter writer(out, options);
        detail::TreeWriter(writer, options).root(root);
        writer.finish();
    }
    static void write(std::ostream& out, const Object& root, const WriteOptions& options = {}) {
        StreamWriter writer(out, options);
        detail::TreeWriter(writer, options).fields(root);
        writer.finish();
    }

    static std::string to_string(const Value& root, const WriteOptions& options = {}) {
        std::ostringstream out;
        write(out, root, options);
        return out.str();
    }
    static std::string to_string(const Object& root, const WriteOptions& options = {}) {
        std::ostringstream out;
        write(out, root, options);
        return out.str();
    }
};

// ============================================================================
// format - re-indents a document and removes whitespace the format forbids,
// keeping comments and blank lines. Unlike the reader it tolerates spaces
// after ':' and around ',' and trailing whitespace. The result is validated;
// throws ParseError if the document is still not valid LJON.
// ============================================================================
inline std::string format(std::string_view text, unsigned indent = 2) {
    using namespace detail;
    enum class Kind { Object, Scalars, Rows, Any };
    std::vector<Kind> stack;
    TypeParser types;
    std::string out;
    size_t line_no = 0;

    // Removes blanks outside quoted values (for openers and type definitions).
    auto squeeze = [](std::string_view s) {
        std::string r;
        for (size_t i = 0; i < s.size();) {
            if (s[i] == '"') {
                size_t end = quoted_end(s, i);
                if (end == npos) end = s.size();
                r.append(s.substr(i, end - i));
                i = end;
            } else {
                if (!is_blank(s[i])) r += s[i];
                ++i;
            }
        }
        return r;
    };
    auto trim = [](std::string_view s) {
        while (!s.empty() && is_blank(s.front())) s.remove_prefix(1);
        while (!s.empty() && is_blank(s.back())) s.remove_suffix(1);
        return s;
    };
    auto emit = [&](size_t depth, std::string_view body) {
        out.append(depth * indent, ' ');
        out.append(body);
        out += '\n';
    };
    // Opens the array declared by a squeezed opener; pos is just after '<'.
    auto open = [&](const std::string& opener, size_t pos) {
        TypeDescriptor t = types.parse(opener, pos);
        stack.push_back(t.is_compound() ? Kind::Rows : t.is_any() ? Kind::Any : Kind::Scalars);
    };

    size_t start = 0;
    try {
        while (start < text.size()) {
            size_t nl = text.find('\n', start);
            if (nl == npos) nl = text.size();
            std::string_view body = text.substr(start, nl - start);
            start = nl + 1;
            ++line_no;
            if (!body.empty() && body.back() == '\r') body.remove_suffix(1);
            body = trim(body);
            const size_t depth = stack.size();
            if (body.empty()) {
                out += '\n';
                continue;
            }
            if (body[0] == '#') {
                emit(depth, body);
                continue;
            }
            Kind kind = stack.empty() ? Kind::Object : stack.back();
            std::string closer = squeeze(body);
            if (kind != Kind::Object && is_closer_shaped(closer)) {
                stack.pop_back();
                emit(depth - 1, closer);
            } else if (kind == Kind::Object && body == ";" && !stack.empty()) {
                stack.pop_back();
                emit(depth - 1, body);
            } else if (body[0] == '<' && (kind == Kind::Object || kind == Kind::Any)) {
                std::string opener = squeeze(body);
                if (opener.size() > 2 && opener.compare(opener.size() - 2, 2, ":[") == 0) {
                    open(opener, 1);
                } else {
                    size_t pos = 1;
                    types.parse(opener, pos);   // a type definition
                }
                emit(depth, opener);
            } else if (kind == Kind::Any && body == ":") {
                stack.push_back(Kind::Object);
                emit(depth, body);
            } else if (kind == Kind::Object) {
                size_t pos = 0;
                std::string key;
                bool has_key = false;
                try {
                    has_key = TypeParser::key(body, pos, key);
                } catch (const std::runtime_error&) {
                    has_key = false;
                }
                std::string_view after = has_key ? trim(body.substr(pos)) : std::string_view();
                if (stack.empty() && (after.empty() || (after[0] != '<' && after[0] != ':'))) {
                    emit(depth, body);   // a root scalar, or an error the validation reports
                } else if (!has_key) {
                    throw std::runtime_error("expected a key");
                } else if (!after.empty() && after[0] == '<') {
                    std::string opener = std::string(body.substr(0, pos)) + squeeze(after);
                    open(opener, pos + 1);
                    emit(depth, opener);
                } else if (!after.empty() && after[0] == ':') {
                    std::string_view value = trim(after.substr(1));
                    emit(depth, std::string(body.substr(0, pos)) + ":" + std::string(value));
                    if (value.empty()) stack.push_back(Kind::Object);
                } else {
                    throw std::runtime_error("expected ':' after key '" + key + "'");
                }
            } else if (kind == Kind::Rows) {
                std::string row;
                size_t pos = 0;
                while (true) {
                    while (pos < body.size() && is_blank(body[pos])) ++pos;
                    size_t end;
                    if (pos < body.size() && body[pos] == '"') {
                        end = quoted_end(body, pos);
                        if (end == npos) throw std::runtime_error("unterminated quoted value");
                        row.append(body.substr(pos, end - pos));
                        while (end < body.size() && is_blank(body[end])) ++end;
                        if (end < body.size() && body[end] != ',') {
                            throw std::runtime_error("expected ',' after the quoted value");
                        }
                    } else {
                        end = body.find(',', pos);
                        if (end == npos) end = body.size();
                        row.append(trim(body.substr(pos, end - pos)));
                    }
                    if (end >= body.size()) break;
                    row += ',';
                    pos = end + 1;
                }
                emit(depth, row);
            } else {
                emit(depth, body);
            }
        }
    } catch (const std::runtime_error& e) {
        throw ParseError(line_no, e.what());
    }

    struct Ignore : Handler {
        void entry(const std::string&, const Value&) override {}
        void begin_object(const std::string*) override {}
        void end_object() override {}
        void begin_array(const std::string*, const TypeDescriptor&) override {}
        void element(const Value&) override {}
        void end_array() override {}
        void root_scalar(const Value&) override {}
    } ignore;
    ParseResult check = Parser::parse_events(out, ignore);
    if (!check) throw ParseError(check.line, check.error.substr(check.error.find(": ") == std::string::npos
                                                                    ? 0 : check.error.find(": ") + 2));
    return out;
}

} // namespace ljon

#endif // LJON_PARSER_H
