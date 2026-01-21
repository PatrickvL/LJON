#ifndef LJON_PARSER_H
#define LJON_PARSER_H

/*
 * LJON Parser v0.1.0 - Header-Only Standalone Implementation
 * Line-based JSON-like Object Notation Parser
 * 
 * A minimal, dependency-free parser for the LJON v0.1 format.
 * Specification: LJON v0.1 - Line-based JSON-like Object Notation
 * 
 * Usage:
 *   #include "ljon_parser.h"
 *   auto result = ljon::Parser::parse_file("data.ljon");
 *   if (result.object) {
 *       auto value = result.object->get("key");
 *   }
 */

#include <string>
#include <vector>
#include <map>
#include <memory>
#include <variant>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <cctype>
#include <cstdint>
#include <optional>

namespace ljon {

// Forward declarations
class Value;
class Object;
class Array;
struct TypeDescriptor;

// Type alias for the variant holding all possible value types
using ValueVariant = std::variant<
    std::monostate,           // null/empty
    bool,                     // boolean
    int64_t,                  // integer
    double,                   // float
    std::string,              // string
    std::shared_ptr<Object>,  // object
    std::shared_ptr<Array>    // array
>;

// ============================================================================
// Type Descriptor - Represents LJON type declarations
// ============================================================================
struct TypeDescriptor {
    enum class Kind {
        PREDEFINED,   // int, float, string, bool, ISODATE, etc.
        COMPOUND      // {field1<Type>,field2<Type>,...}
    };

    struct Field {
        std::string name;
        std::string type;
    };

    Kind kind;
    std::string type_name;                 // For predefined types
    std::vector<Field> fields;             // For compound types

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

    bool is_compound() const { return kind == Kind::COMPOUND; }
    bool is_predefined() const { return kind == Kind::PREDEFINED; }
};

// ============================================================================
// Value Class - Represents any LJON value
// ============================================================================
class Value {
public:
    Value() : data_(std::monostate{}) {}
    Value(bool v) : data_(v) {}
    Value(int64_t v) : data_(v) {}
    Value(int v) : data_(static_cast<int64_t>(v)) {}
    Value(double v) : data_(v) {}
    Value(const std::string& v) : data_(v) {}
    Value(const char* v) : data_(std::string(v)) {}
    Value(std::shared_ptr<Object> v) : data_(v) {}
    Value(std::shared_ptr<Array> v) : data_(v) {}

    // Type checking
    bool is_null() const { return std::holds_alternative<std::monostate>(data_); }
    bool is_bool() const { return std::holds_alternative<bool>(data_); }
    bool is_int() const { return std::holds_alternative<int64_t>(data_); }
    bool is_float() const { return std::holds_alternative<double>(data_); }
    bool is_string() const { return std::holds_alternative<std::string>(data_); }
    bool is_object() const { return std::holds_alternative<std::shared_ptr<Object>>(data_); }
    bool is_array() const { return std::holds_alternative<std::shared_ptr<Array>>(data_); }

    // Value extraction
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

    std::string as_string() const {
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

private:
    ValueVariant data_;
};

// ============================================================================
// Array Class - Represents an LJON array
// ============================================================================
class Array {
public:
    Array() = default;
    Array(const TypeDescriptor& type) : type_(type) {}

    void set_type(const TypeDescriptor& type) { type_ = type; }
    const std::optional<TypeDescriptor>& get_type() const { return type_; }

    void push_back(const Value& value) {
        elements_.push_back(value);
    }

    size_t size() const {
        return elements_.size();
    }

    bool empty() const {
        return elements_.empty();
    }

    Value& operator[](size_t index) {
        return elements_[index];
    }

    const Value& operator[](size_t index) const {
        return elements_[index];
    }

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
// ============================================================================
class Object {
public:
    Object() = default;

    void insert(const std::string& key, const Value& value) {
        data_[key] = value;
    }

    bool contains(const std::string& key) const {
        return data_.find(key) != data_.end();
    }

    Value get(const std::string& key) const {
        auto it = data_.find(key);
        if (it != data_.end()) {
            return it->second;
        }
        return Value(); // Return null value
    }

    Value& operator[](const std::string& key) {
        return data_[key];
    }

    const std::map<std::string, Value>& get_map() const {
        return data_;
    }

    auto begin() { return data_.begin(); }
    auto end() { return data_.end(); }
    auto begin() const { return data_.begin(); }
    auto end() const { return data_.end(); }

private:
    std::map<std::string, Value> data_;
};

// ============================================================================
// Parse Result - Contains parsed object or error
// ============================================================================
struct ParseResult {
    std::shared_ptr<Object> object;
    std::string error;
    bool success = false;

    operator bool() const { return success; }
};

// ============================================================================
// LJON Lexer - Tokenizes LJON input
// ============================================================================
class Lexer {
public:
    enum class TokenType {
        END_OF_FILE,
        NEWLINE,
        IDENTIFIER,
        STRING,
        NUMBER,
        COLON,
        SEMICOLON,
        COMMA,
        LEFT_BRACKET,
        RIGHT_BRACKET,
        LEFT_ANGLE,
        RIGHT_ANGLE,
        LEFT_BRACE,
        RIGHT_BRACE
    };

    struct Token {
        TokenType type;
        std::string value;
        int line;
        int column;
    };

    Lexer(const std::string& input) 
        : input_(input), pos_(0), line_(1), column_(1) {}

    Token next_token() {
        if (pos_ >= input_.size()) {
            return make_token(TokenType::END_OF_FILE, "");
        }

        char ch = input_[pos_];

        // Newline
        if (ch == '\n') {
            pos_++;
            int saved_line = line_;
            line_++;
            column_ = 1;
            return Token{TokenType::NEWLINE, "\n", saved_line, 1};
        }

        // Skip carriage return
        if (ch == '\r') {
            pos_++;
            column_++;
            return next_token();
        }

        // Skip inline whitespace (spaces and tabs) except at start of line
        if (ch == ' ' || ch == '\t') {
            skip_inline_whitespace();
            if (pos_ >= input_.size()) {
                return make_token(TokenType::END_OF_FILE, "");
            }
            return next_token();
        }

        // Comment (starts with #)
        if (ch == '#') {
            skip_until_newline();
            return next_token();
        }

        // String (quoted)
        if (ch == '"') {
            return read_quoted_string();
        }

        // Single character tokens
        if (ch == ':') {
            pos_++;
            column_++;
            return make_token(TokenType::COLON, ":");
        }
        if (ch == ';') {
            pos_++;
            column_++;
            return make_token(TokenType::SEMICOLON, ";");
        }
        if (ch == ',') {
            pos_++;
            column_++;
            return make_token(TokenType::COMMA, ",");
        }
        if (ch == '[') {
            pos_++;
            column_++;
            return make_token(TokenType::LEFT_BRACKET, "[");
        }
        if (ch == ']') {
            pos_++;
            column_++;
            return make_token(TokenType::RIGHT_BRACKET, "]");
        }
        if (ch == '<') {
            pos_++;
            column_++;
            return make_token(TokenType::LEFT_ANGLE, "<");
        }
        if (ch == '>') {
            pos_++;
            column_++;
            return make_token(TokenType::RIGHT_ANGLE, ">");
        }
        if (ch == '{') {
            pos_++;
            column_++;
            return make_token(TokenType::LEFT_BRACE, "{");
        }
        if (ch == '}') {
            pos_++;
            column_++;
            return make_token(TokenType::RIGHT_BRACE, "}");
        }

        // Number (including negative)
        if (std::isdigit(ch) || (ch == '-' && pos_ + 1 < input_.size() && std::isdigit(input_[pos_ + 1]))) {
            return read_number();
        }

        // Identifier or bare value
        if (std::isalpha(ch) || ch == '_') {
            return read_identifier();
        }

        // Unknown - try to read as bare value
        return read_bare_value();
    }

    int get_line_indentation() {
        size_t saved_pos = pos_;
        int indent = 0;
        
        while (pos_ < input_.size() && (input_[pos_] == ' ' || input_[pos_] == '\t')) {
            if (input_[pos_] == ' ') {
                indent++;
            } else if (input_[pos_] == '\t') {
                indent += 4; // Tab counts as 4 spaces
            }
            pos_++;
        }
        
        // Reset position
        pos_ = saved_pos;
        return indent;
    }

    void consume_indentation(int expected) {
        int consumed = 0;
        while (consumed < expected && pos_ < input_.size() && (input_[pos_] == ' ' || input_[pos_] == '\t')) {
            if (input_[pos_] == ' ') {
                consumed++;
            } else if (input_[pos_] == '\t') {
                consumed += 4;
            }
            pos_++;
            column_++;
        }
    }

    void skip_empty_lines() {
        while (pos_ < input_.size()) {
            // Skip whitespace
            size_t start = pos_;
            while (pos_ < input_.size() && (input_[pos_] == ' ' || input_[pos_] == '\t')) {
                pos_++;
            }
            
            // If we hit a newline, consume it and continue
            if (pos_ < input_.size() && input_[pos_] == '\n') {
                pos_++;
                line_++;
                column_ = 1;
                continue;
            }
            
            // If we hit content or EOF, restore position and break
            pos_ = start;
            break;
        }
    }

private:
    std::string input_;
    size_t pos_;
    int line_;
    int column_;
    
    Token make_token(TokenType type, const std::string& value) {
        return Token{type, value, line_, column_};
    }

    void skip_inline_whitespace() {
        while (pos_ < input_.size() && (input_[pos_] == ' ' || input_[pos_] == '\t')) {
            pos_++;
            column_++;
        }
    }

    void skip_until_newline() {
        while (pos_ < input_.size() && input_[pos_] != '\n') {
            pos_++;
        }
    }

    Token read_quoted_string() {
        std::string result;
        pos_++; // Skip opening quote
        column_++;

        while (pos_ < input_.size()) {
            char ch = input_[pos_];
            
            if (ch == '"') {
                // Check for doubled quote (escape)
                if (pos_ + 1 < input_.size() && input_[pos_ + 1] == '"') {
                    result += '"';
                    pos_ += 2;
                    column_ += 2;
                } else {
                    // End of string
                    pos_++;
                    column_++;
                    return make_token(TokenType::STRING, result);
                }
            } else {
                result += ch;
                pos_++;
                column_++;
                if (ch == '\n') {
                    line_++;
                    column_ = 1;
                }
            }
        }

        throw std::runtime_error("Unterminated string at line " + std::to_string(line_));
    }

    Token read_number() {
        std::string result;
        bool is_float = false;

        if (input_[pos_] == '-') {
            result += '-';
            pos_++;
            column_++;
        }

        while (pos_ < input_.size()) {
            char ch = input_[pos_];
            if (std::isdigit(ch)) {
                result += ch;
                pos_++;
                column_++;
            } else if (ch == '.' && !is_float) {
                is_float = true;
                result += ch;
                pos_++;
                column_++;
            } else if ((ch == 'e' || ch == 'E') && !is_float) {
                is_float = true;
                result += ch;
                pos_++;
                column_++;
                if (pos_ < input_.size() && (input_[pos_] == '+' || input_[pos_] == '-')) {
                    result += input_[pos_];
                    pos_++;
                    column_++;
                }
            } else {
                break;
            }
        }

        return make_token(TokenType::NUMBER, result);
    }

    Token read_identifier() {
        std::string result;
        while (pos_ < input_.size()) {
            char ch = input_[pos_];
            if (std::isalnum(ch) || ch == '_') {
                result += ch;
                pos_++;
                column_++;
            } else {
                break;
            }
        }
        return make_token(TokenType::IDENTIFIER, result);
    }

    Token read_bare_value() {
        std::string result;
        // Reserved characters: : ; [ ] < >
        while (pos_ < input_.size()) {
            char ch = input_[pos_];
            if (ch == ':' || ch == ';' || ch == '[' || ch == ']' || 
                ch == '<' || ch == '>' || ch == '\n' || ch == '\r' ||
                ch == '#' || ch == ',') {
                break;
            }
            result += ch;
            pos_++;
            column_++;
        }

        // Trim trailing whitespace
        while (!result.empty() && (result.back() == ' ' || result.back() == '\t')) {
            result.pop_back();
        }

        return make_token(TokenType::STRING, result);
    }
};

// ============================================================================
// LJON Parser - Parses tokenized LJON input
// ============================================================================
class Parser {
public:
    static ParseResult parse_file(const std::string& filename) {
        std::ifstream file(filename);
        if (!file.is_open()) {
            ParseResult result;
            result.error = "Failed to open file: " + filename;
            result.success = false;
            return result;
        }

        std::stringstream buffer;
        buffer << file.rdbuf();
        return parse_string(buffer.str());
    }

    static ParseResult parse_string(const std::string& content) {
        ParseResult result;
        try {
            Lexer lexer(content);
            AliasRegistry aliases;
            result.object = parse_object(lexer, 0, aliases);
            result.success = true;
        } catch (const std::exception& e) {
            result.error = e.what();
            result.success = false;
        }
        return result;
    }

private:
    // Type alias registry for tracking defined aliases
    using AliasRegistry = std::map<std::string, TypeDescriptor>;

    // Predefined type names that cannot be used as aliases
    static bool is_predefined_type(const std::string& name) {
        return name == "int" || name == "float" || name == "string" ||
               name == "bool" || name == "ISODATE";
    }

private:
    static std::shared_ptr<Object> parse_object(Lexer& lexer, int base_indent, AliasRegistry& aliases) {
        auto obj = std::make_shared<Object>();
        
        while (true) {
            lexer.skip_empty_lines();
            
            // Check indentation
            int current_indent = lexer.get_line_indentation();
            
            // If indentation is less than expected, exit this object
            if (current_indent < base_indent) {
                break;
            }
            
            // Consume expected indentation
            lexer.consume_indentation(base_indent);
            
            // Get key token
            Lexer::Token token = lexer.next_token();
            
            // Check for end conditions
            if (token.type == Lexer::TokenType::END_OF_FILE) {
                break;
            }
            
            if (token.type == Lexer::TokenType::NEWLINE) {
                continue;
            }
            
            // Check for semicolon (object closure)
            if (token.type == Lexer::TokenType::SEMICOLON) {
                break;
            }
            
            // Parse key
            if (token.type != Lexer::TokenType::IDENTIFIER && 
                token.type != Lexer::TokenType::STRING) {
                throw std::runtime_error("Expected key at line " + std::to_string(token.line));
            }
            
            std::string key = token.value;
            
            // Check for array type declaration or colon
            token = lexer.next_token();
            
            std::optional<TypeDescriptor> array_type;
            
            // Check for type declaration: key<Type>:
            if (token.type == Lexer::TokenType::LEFT_ANGLE) {
                array_type = parse_type(lexer, aliases);
                token = lexer.next_token();
            }
            
            // Expect colon
            if (token.type != Lexer::TokenType::COLON) {
                throw std::runtime_error("Expected ':' after key '" + key + "' at line " + std::to_string(token.line));
            }
            
            // Get next token to determine value type
            token = lexer.next_token();
            
            // Array declaration: key<Type>:[
            if (token.type == Lexer::TokenType::LEFT_BRACKET) {
                if (!array_type) {
                    throw std::runtime_error("Array '" + key + "' requires type declaration at line " + std::to_string(token.line));
                }
                
                token = lexer.next_token();
                if (token.type != Lexer::TokenType::NEWLINE) {
                    throw std::runtime_error("Expected newline after '[' at line " + std::to_string(token.line));
                }
                
                auto arr = parse_array(lexer, base_indent + 2, *array_type, aliases);
                obj->insert(key, Value(arr));
                
                // Expect closing bracket
                lexer.skip_empty_lines();
                lexer.consume_indentation(base_indent);
                token = lexer.next_token();
                if (token.type != Lexer::TokenType::RIGHT_BRACKET) {
                    throw std::runtime_error("Expected ']' to close array at line " + std::to_string(token.line));
                }
                
                // Consume newline after ]
                token = lexer.next_token();
            }
            // Nested object: key:\n
            else if (token.type == Lexer::TokenType::NEWLINE) {
                if (array_type) {
                    throw std::runtime_error("Objects cannot have type declarations at line " + std::to_string(token.line));
                }
                auto nested = parse_object(lexer, base_indent + 2, aliases);
                obj->insert(key, Value(nested));
                
                // Look for semicolon closure
                lexer.skip_empty_lines();
                int indent = lexer.get_line_indentation();
                if (indent == base_indent) {
                    lexer.consume_indentation(base_indent);
                    Lexer::Token semi = lexer.next_token();
                    if (semi.type == Lexer::TokenType::SEMICOLON) {
                        lexer.next_token(); // consume newline
                    }
                }
            }
            // Simple value: key:value
            else {
                if (array_type) {
                    throw std::runtime_error("Simple values cannot have type declarations at line " + std::to_string(token.line));
                }
                Value value = parse_value(token, lexer);
                obj->insert(key, value);
                
                // Consume newline
                token = lexer.next_token();
            }
        }
        
        return obj;
    }

    static TypeDescriptor parse_type(Lexer& lexer, AliasRegistry& aliases) {
        Lexer::Token token = lexer.next_token();
        
        // Check for alias definition: AliasName:Type or AliasName:{...}
        if (token.type == Lexer::TokenType::IDENTIFIER) {
            std::string first_identifier = token.value;
            
            // Peek at next token to determine what this is
            Lexer::Token next_token = lexer.next_token();
            
            // If followed by colon, it's an alias definition
            if (next_token.type == Lexer::TokenType::COLON) {
                // This is an alias definition: AliasName:Type
                // Validate alias name doesn't collide with predefined types
                if (is_predefined_type(first_identifier)) {
                    throw std::runtime_error("Alias name '" + first_identifier + "' cannot be a predefined type");
                }
                
                // Parse the actual type after the colon
                next_token = lexer.next_token();
                
                TypeDescriptor actual_type;
                
                // Check if it's a compound type or predefined type
                if (next_token.type == Lexer::TokenType::LEFT_BRACE) {
                    // Compound type definition
                    std::vector<TypeDescriptor::Field> fields;
                    
                    while (true) {
                        Lexer::Token field_token = lexer.next_token();
                        
                        if (field_token.type == Lexer::TokenType::RIGHT_BRACE) {
                            break;
                        }
                        
                        if (field_token.type != Lexer::TokenType::IDENTIFIER) {
                            throw std::runtime_error("Expected field name in compound type at line " + std::to_string(field_token.line));
                        }
                        
                        std::string field_name = field_token.value;
                        
                        // Expect <
                        field_token = lexer.next_token();
                        if (field_token.type != Lexer::TokenType::LEFT_ANGLE) {
                            throw std::runtime_error("Expected '<' after field name at line " + std::to_string(field_token.line));
                        }
                        
                        // Get type
                        field_token = lexer.next_token();
                        if (field_token.type != Lexer::TokenType::IDENTIFIER) {
                            throw std::runtime_error("Expected type name at line " + std::to_string(field_token.line));
                        }
                        
                        std::string field_type = field_token.value;
                        
                        // Expect >
                        field_token = lexer.next_token();
                        if (field_token.type != Lexer::TokenType::RIGHT_ANGLE) {
                            throw std::runtime_error("Expected '>' after type at line " + std::to_string(field_token.line));
                        }
                        
                        fields.push_back({field_name, field_type});
                        
                        // Check for comma or closing brace
                        field_token = lexer.next_token();
                        if (field_token.type == Lexer::TokenType::RIGHT_BRACE) {
                            break;
                        }
                        if (field_token.type != Lexer::TokenType::COMMA) {
                            throw std::runtime_error("Expected ',' or '}' in compound type at line " + std::to_string(field_token.line));
                        }
                    }
                    
                    actual_type = TypeDescriptor::compound(fields);
                } else if (next_token.type == Lexer::TokenType::IDENTIFIER) {
                    // Predefined type
                    actual_type = TypeDescriptor::predefined(next_token.value);
                } else {
                    throw std::runtime_error("Expected type after ':' in alias definition at line " + std::to_string(next_token.line));
                }
                
                // Store alias in registry
                aliases[first_identifier] = actual_type;
                
                // Expect >
                next_token = lexer.next_token();
                if (next_token.type != Lexer::TokenType::RIGHT_ANGLE) {
                    throw std::runtime_error("Expected '>' to close type declaration at line " + std::to_string(next_token.line));
                }
                
                return actual_type;
            } else if (next_token.type == Lexer::TokenType::RIGHT_ANGLE) {
                // Could be either a predefined type or an alias reference
                
                // Check if it's a predefined type first
                if (is_predefined_type(first_identifier)) {
                    return TypeDescriptor::predefined(first_identifier);
                }
                
                // Otherwise, it's an alias reference: look up alias in registry
                auto it = aliases.find(first_identifier);
                if (it == aliases.end()) {
                    throw std::runtime_error("Undefined alias '" + first_identifier + "' at line " + std::to_string(token.line));
                }
                return it->second;
            } else {
                throw std::runtime_error("Unexpected token after identifier in type declaration at line " + std::to_string(next_token.line));
            }
        }
        
        // Check for compound type: {field1<type1>,field2<type2>,...}
        if (token.type == Lexer::TokenType::LEFT_BRACE) {
            std::vector<TypeDescriptor::Field> fields;
            
            while (true) {
                token = lexer.next_token();
                
                if (token.type == Lexer::TokenType::RIGHT_BRACE) {
                    break;
                }
                
                if (token.type != Lexer::TokenType::IDENTIFIER) {
                    throw std::runtime_error("Expected field name in compound type at line " + std::to_string(token.line));
                }
                
                std::string field_name = token.value;
                
                // Expect <
                token = lexer.next_token();
                if (token.type != Lexer::TokenType::LEFT_ANGLE) {
                    throw std::runtime_error("Expected '<' after field name at line " + std::to_string(token.line));
                }
                
                // Get type
                token = lexer.next_token();
                if (token.type != Lexer::TokenType::IDENTIFIER) {
                    throw std::runtime_error("Expected type name at line " + std::to_string(token.line));
                }
                
                std::string field_type = token.value;
                
                // Expect >
                token = lexer.next_token();
                if (token.type != Lexer::TokenType::RIGHT_ANGLE) {
                    throw std::runtime_error("Expected '>' after type at line " + std::to_string(token.line));
                }
                
                fields.push_back({field_name, field_type});
                
                // Check for comma or closing brace
                token = lexer.next_token();
                if (token.type == Lexer::TokenType::RIGHT_BRACE) {
                    break;
                }
                if (token.type != Lexer::TokenType::COMMA) {
                    throw std::runtime_error("Expected ',' or '}' in compound type at line " + std::to_string(token.line));
                }
            }
            
            // Expect >
            token = lexer.next_token();
            if (token.type != Lexer::TokenType::RIGHT_ANGLE) {
                throw std::runtime_error("Expected '>' to close type declaration at line " + std::to_string(token.line));
            }
            
            return TypeDescriptor::compound(fields);
        }
        // Predefined type
        else if (token.type == Lexer::TokenType::IDENTIFIER) {
            std::string type_name = token.value;
            
            // Expect >
            token = lexer.next_token();
            if (token.type != Lexer::TokenType::RIGHT_ANGLE) {
                throw std::runtime_error("Expected '>' to close type declaration at line " + std::to_string(token.line));
            }
            
            return TypeDescriptor::predefined(type_name);
        }
        
        throw std::runtime_error("Invalid type declaration at line " + std::to_string(token.line));
    }

    static std::shared_ptr<Array> parse_array(Lexer& lexer, int base_indent, const TypeDescriptor& type, AliasRegistry& aliases) {
        auto arr = std::make_shared<Array>(type);
        
        while (true) {
            lexer.skip_empty_lines();
            
            // Check indentation
            int current_indent = lexer.get_line_indentation();
            
            // If less than expected indent, we're done with array
            if (current_indent < base_indent) {
                break;
            }
            
            // Consume indentation
            lexer.consume_indentation(base_indent);
            
            // Peek at next token to check for closing bracket
            Lexer::Token token = lexer.next_token();
            
            // If we hit EOF or closing bracket, stop parsing array elements
            if (token.type == Lexer::TokenType::END_OF_FILE ||
                token.type == Lexer::TokenType::RIGHT_BRACKET) {
                break;
            }
            
            // Parse array element based on type
            if (type.is_compound()) {
                // Compound type: parse positional fields separated by commas
                auto element_obj = std::make_shared<Object>();
                
                for (size_t i = 0; i < type.fields.size(); i++) {
                    Value val = parse_value(token, lexer);
                    element_obj->insert(type.fields[i].name, val);
                    
                    if (i < type.fields.size() - 1) {
                        token = lexer.next_token();
                        if (token.type == Lexer::TokenType::COMMA) {
                            token = lexer.next_token();
                        }
                    }
                }
                
                arr->push_back(Value(element_obj));
                
                // Consume rest of line (newline or other tokens until newline)
                token = lexer.next_token();
                while (token.type != Lexer::TokenType::NEWLINE &&
                       token.type != Lexer::TokenType::END_OF_FILE &&
                       token.type != Lexer::TokenType::RIGHT_BRACKET) {
                    token = lexer.next_token();
                }
            } else {
                // Basic type: one value per line
                Value val = parse_value(token, lexer);
                arr->push_back(val);
                
                // Consume newline if present
                token = lexer.next_token();
                if (token.type != Lexer::TokenType::NEWLINE &&
                    token.type != Lexer::TokenType::END_OF_FILE) {
                    throw std::runtime_error("Expected newline after array element at line " + std::to_string(token.line));
                }
            }
        }
        
        return arr;
    }

    static Value parse_value(const Lexer::Token& token, Lexer& lexer) {
        switch (token.type) {
            case Lexer::TokenType::STRING:
                return Value(token.value);
            
            case Lexer::TokenType::NUMBER: {
                if (token.value.find('.') != std::string::npos ||
                    token.value.find('e') != std::string::npos ||
                    token.value.find('E') != std::string::npos) {
                    return Value(std::stod(token.value));
                } else {
                    return Value(static_cast<int64_t>(std::stoll(token.value)));
                }
            }
            
            case Lexer::TokenType::IDENTIFIER: {
                // Check for boolean keywords
                if (token.value == "true") {
                    return Value(true);
                } else if (token.value == "false") {
                    return Value(false);
                }
                // Otherwise treat as string
                return Value(token.value);
            }
            
            default:
                return Value(); // null
        }
    }
};

} // namespace ljon

#endif // LJON_PARSER_H
