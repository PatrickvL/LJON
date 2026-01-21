# LJON Parser - Header-Only Standalone Library

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](https://opensource.org/licenses/MIT)
[![C++17](https://img.shields.io/badge/C%2B%2B-17-blue.svg)](https://en.wikipedia.org/wiki/C%2B%2B17)

**LJON (Line-based JSON-like Object Notation)** is a deterministic, line-oriented data format designed for low parsing ambiguity, LLM-friendly tokenization, and human readability.

This is a complete, production-ready C++17 header-only parser implementation of the LJON v0.1 specification.

## Features

- **Header-only**: Just include `ljon_parser.h` - no compilation needed
- **Zero dependencies**: Only uses C++ standard library
- **Fully compliant**: Implements LJON v0.1 specification
- **Type-safe**: Strong typing with `std::variant` backend
- **Easy to use**: Intuitive API with safe value access
- **Deterministic**: No ambiguity, minimal lookahead required
- **Typed arrays**: Arrays require explicit type declarations
- **Explicit closures**: Objects are closed with semicolons

## Quick Start

```cpp
#include "ljon_parser.h"

// Parse a file
auto result = ljon::Parser::parse_file("config.ljon");
if (!result) {
    std::cerr << "Parse error: " << result.error << "\n";
    return;
}

auto config = result.object;
std::string title = config->get("title").as_string();
int64_t port = config->get("database").as_object()->get("port").as_int();
```

## LJON Specification (v0.1)

### Basic Syntax

LJON is line-oriented and indentation-based:

```ljon
# Comments start with #
title:My Application
version:1
debug:true
```

### Data Types

- **String**: `name:hello` or `name:"Hello World"` (quoting discouraged, required if contains reserved chars or starts with space)
- **Integer**: `count:42`
- **Float**: `pi:3.14159`
- **Boolean**: `enabled:true` or `enabled:false`
- **Null**: Represented by absence of a key/value pair
- **Empty string**: Explicitly represented as `""`
### Reserved Characters

Reserved characters in values **must** be quoted:

- **Everywhere**: `:`, `;`, `[`, `]`, `<`, `>`, `#`
- **In compound-type arrays only**: `,`

```ljon
simple:no_quotes_needed
with_colon:"key:value"
escaped_quote:"He said ""hello"""
with_comma_in_compound:"Smith, John"
```
```

### Nested Objects

Use indentation and explicit semicolon closures:

```ljon
database:
  host:localhost
  port:5432
  credentials:
    username:admin
    password:secret
  ;
;
```

### Arrays

Arrays **require** type declarations and are enclosed in brackets:

#### Basic Arrays

```ljon
values<int>:[
1
2
3
]
```

#### Compound Arrays

Compound arrays use positional fields separated by commas:

```ljon
books<{id<int>,title<string>,author<string>}>:[
1,Dune,Frank Herbert
2,Foundation,Isaac Asimov
3,Neuromancer,William Gibson
]
```

### Type System

- **Predefined types**: `int`, `float`, `string`, `bool`, `ISODATE`
- **Compound types**: `{field1<Type>,field2<Type>,...}`
- **Type aliases**: Define once, reuse multiple times
- **Type placement rules**:
  - Types are **required** for arrays
  - Types are **forbidden** for objects

#### Type Aliases

Aliases allow you to define a type once and reuse it:

```ljon
# Define alias on first use
books<Book:{id<int>,title<string>,author<string>}>:[
1,Dune,Frank Herbert
2,Foundation,Isaac Asimov
]

# Reuse alias
morebooks<Book>:[
3,Neuromancer,William Gibson
4,"The Left Hand of Darkness","Ursula K. Le Guin"
]
```

**Alias rules:**
- First-use binding: alias becomes valid from first encounter until end of document
- Redefinition is allowed but strongly discouraged
- Alias names cannot equal predefined type names (`int`, `float`, `string`, `bool`, `ISODATE`)

### Key Design Principles

1. **Single meaning per symbol**: No optional whitespace or dual-purpose syntax
2. **Line-oriented semantics**: Line boundaries define structure
3. **Indentation is structural only**: Never part of data
4. **Explicit closures**: `;` for objects, `]` for arrays
5. **Aliases are explicit and controlled**: First-use binding, optional redefinition discouraged
6. **Reserved characters are minimal and context-specific**: Comma only reserved in compound-type arrays
7. **Duplicate keys**: Allowed but discouraged for clarity
8. **Comments**: Begin-of-line only (no end-of-line comments)

## C++ API Reference

### Value Types

```cpp
class Value {
public:
    // Type checking
    bool is_string() const;
    bool is_int() const;
    bool is_float() const;
    bool is_bool() const;
    bool is_null() const;
    bool is_object() const;
    bool is_array() const;
    
    // Value access (throws on type mismatch)
    std::string as_string() const;
    int64_t as_int() const;
    double as_float() const;
    bool as_bool() const;
    std::shared_ptr<Object> as_object() const;
    std::shared_ptr<Array> as_array() const;
    
    // Safe access with default values
    template<typename T>
    T value_or(const T& default_value) const;
};
```

### Object Operations

```cpp
class Object {
public:
    bool contains(const std::string& key) const;
    Value get(const std::string& key) const;
    void insert(const std::string& key, const Value& value);
    
    // Access to underlying map
    const std::map<std::string, Value>& get_map() const;
    
    // Iteration
    auto begin();
    auto end();
};
```

### Array Operations

```cpp
class Array {
public:
    size_t size() const;
    bool empty() const;
    Value& at(size_t index);
    const Value& at(size_t index) const;
    void push_back(const Value& value);
    
    // Type information
    const std::optional<TypeDescriptor>& get_type() const;
    
    // Iteration
    auto begin();
    auto end();
};
```

### Parsing

```cpp
class Parser {
public:
    // Parse from file
    static ParseResult parse_file(const std::string& filename);
    
    // Parse from string
    static ParseResult parse_string(const std::string& content);
};

struct ParseResult {
    std::shared_ptr<Object> object;
    std::string error;
    bool success;
    
    // Conversion to bool (true if successful)
    operator bool() const;
};
```

### Type Descriptors

```cpp
struct TypeDescriptor {
    enum class Kind {
        PREDEFINED,   // int, float, string, bool, ISODATE
        COMPOUND      // {field1<Type>,field2<Type>,...}
    };
    
    struct Field {
        std::string name;
        std::string type;
    };
    
    static TypeDescriptor predefined(const std::string& name);
    static TypeDescriptor compound(const std::vector<Field>& fields);
    
    bool is_compound() const;
    bool is_predefined() const;
};
```

## Usage Examples

See [`ljon_example.cpp`](ljon_example.cpp) for comprehensive examples covering:

1. Basic file parsing
2. Safe value access with defaults
3. Array processing (basic and compound)
4. Programmatic construction
5. Parsing from strings
6. Explicit closures
7. Reserved character handling

## LJON vs. Other Formats

| Feature | LJON v0.1 | TOON | TOML | YAML | JSON |
|---------|----------|------|------|------|------|
| Deterministic grammar | ✅ | ⚠️ | ⚠️ | ❌ | ⚠️ |
| Explicit block closure | ✅ | ⚠️ | ❌ | ❌ | ❌ |
| Typed arrays | ✅ | ✅ | ❌ | ❌ | ❌ |
| Compound row types | ✅ | ✅ | ❌ | ⚠️ | ❌ |
| No optional whitespace | ✅ | ⚠️ | ❌ | ❌ | ⚠️ |
| Line-based semantics | ✅ | ✅ | ⚠️ | ❌ | ❌ |
| LLM token efficiency | ⭐⭐⭐⭐ | ⭐⭐⭐ | ⭐⭐ | ⭐ | ⭐⭐ |
| Streaming parseable | ✅ | ⚠️ | ⚠️ | ❌ | ⚠️ |

## Building

### As a Header-Only Library

Simply include the header:

```cpp
#include "ljon_parser.h"
```

### Building Examples with CMake

```bash
mkdir build
cd build
cmake .. -DLJON_BUILD_EXAMPLES=ON
cmake --build .
./ljon_example
```

### Integration with CMake

```cmake
find_package(ljon REQUIRED)
target_link_libraries(your_target PRIVATE ljon::ljon)
```

## Requirements

- C++17 or later
- Standard library headers: `<string>`, `<memory>`, `<variant>`, `<vector>`, `<map>`, `<optional>`, `<fstream>`, `<sstream>`, `<stdexcept>`, `<cctype>`, `<cstdint>`

## Design Goals

LJON is intentionally strict, minimal, and explicit. It is not designed to replace JSON or YAML universally, but to excel where **predictability, typing, streaming, and LLM interaction** matter.

### What LJON Provides

- **Deterministic parsing**: No ambiguity, minimal lookahead
- **Type safety**: Explicit type declarations for arrays
- **LLM-friendly**: Stable structure, predictable separators
- **Streaming**: Line-based parsing enables efficient streaming
- **Human-readable**: Clear syntax without optional variations

### Intentional Limitations

- No multiline values (by design)
- Arrays require explicit types (no inference)
- Nested compound fields inside array rows not yet supported
- Arrays inside compound fields not expressible inline

These constraints preserve deterministic parsing and LLM efficiency.

## License

MIT License - See LICENSE file for details.

## Specification

This parser implements the LJON v0.1 specification. For the complete specification, see [`ljon_v0.1_specification.md`](ljon_v0.1_specification.md).

## Notes

- Parser handles both Windows (`\r\n`) and Unix (`\n`) line endings
- Case-sensitive keys, values, and type names
- Indentation must be consistent (spaces or tabs converted to 4 spaces)
- Empty lines and comment-only lines are ignored
- Comments are begin-of-line only (no end-of-line comments)
- Quoting is discouraged unless necessary (reserved chars, leading space)
- Duplicate keys are allowed but discouraged
- Type aliases provide reusability while maintaining explicitness

## Error Handling

The parser provides detailed error messages with line numbers:

```cpp
auto result = ljon::Parser::parse_file("config.ljon");
if (!result) {
    std::cerr << "Parse failed: " << result.error << "\n";
    // Error contains line number and description
}
```

Common errors include:
- Missing type declaration for arrays
- Type declaration on objects (forbidden)
- Unclosed blocks (missing `;` or `]`)
- Reserved characters in unquoted values
- Inconsistent indentation
- Invalid type syntax
