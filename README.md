# LJON - Line-based JSON-like Object Notation

[![CI](https://github.com/PatrickvL/LJON/actions/workflows/ci.yml/badge.svg)](https://github.com/PatrickvL/LJON/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](https://opensource.org/licenses/MIT)
[![C++17](https://img.shields.io/badge/C%2B%2B-17-blue.svg)](https://en.wikipedia.org/wiki/C%2B%2B17)

**LJON** is a deterministic, line-oriented data format: one statement per line, explicit closers, typed arrays, and no input that can be read two ways.

This repository holds the [LJON v0.2 specification](ljon_v0.2_specification.md) and a C++17 header-only reader and writer for it.

**Status:** version 0.2, pre-1.0. The format may still change between minor versions. The implementation is covered by the test suite in [`tests/`](tests/ljon_tests.cpp); it has no other users yet that we know of.

## The format at a glance

```ljon
# A comment is a line of its own
title:My Application
version:1
debug:true

database:
  host:localhost
  port:5432
;

values<int>:[
  1
  2
  3
]

books<Book:{id<int>,title<string>,author<string>}>:[
  1,Dune,Frank Herbert
  2,"Smith, John",
]

more_books<Book>:[
  3,Neuromancer,William Gibson
]
```

- **Entries** are `key:value`, with no space after the colon. Spaces inside a value are part of it.
- **Objects** open with `key:` and close with `;`.
- **Arrays** open with `key<Type>:[` and close with `]`. The type is required.
- **Rows** of a compound-type array are comma-separated, positional, and checked for length. An empty field is null.
- **Indentation is cosmetic.** The closers define the structure, so any indentation (or none) reads the same.
- **Aliases** (`<Book:{...}>`, later `<Book>`) name a type on first use.

### Values

| Written | Read as |
| --- | --- |
| `count:42` | int |
| `pi:3.14159`, `big:1e5` | float |
| `on:true` | bool |
| `name:hello world` | string |
| `zip:01234`, `ip:192.168.1.10`, `date:2024-01-15` | string (not valid numbers) |
| `version:"1"` | string (quoted values are always strings) |
| `empty:""` | empty string |
| *(key left out)* | null |

In an array the declared type decides instead: in a `<string>` array `123` is text, and in an `<int>` array `abc` is an error.

### Quoting

Quote a value when it is empty, starts or ends with whitespace, or contains a reserved character (`: ; [ ] < > #`, plus `,` inside rows):

```ljon
with_colon:"key:value"
escaped_quote:"He said ""hello"""
two_lines:"first\nsecond"
windows_path:"C:\\Users\\Name"
```

Inside quotes, `""` is a quote and `\\ \n \r \t \uXXXX` are escapes.

### Errors, not guesses

Malformed input is rejected with a line number; nothing is repaired or dropped. For example: a space after `:`, trailing whitespace, an end-of-line comment, a row with the wrong number of fields, a value that does not match its declared type, an integer that does not fit 64 bits, a missing or stray `;` or `]`, invalid UTF-8.

The full rules, grammar and the list of changes from v0.1 are in the [specification](ljon_v0.2_specification.md).

### Limitations (by design in v0.2)

- No multi-line values (use `\n` in a quoted value)
- No arrays of arrays, and no objects or arrays inside a row
- No null inside a basic-type array
- Keys are ASCII identifiers (`[A-Za-z_][A-Za-z0-9_]*`)
- `ISODATE` values are carried as text and not validated

## Using the C++ library

Header-only, C++17, standard library only: copy [`ljon_parser.h`](ljon_parser.h) into your project, or use CMake (below).

### Reading

```cpp
#include "ljon_parser.h"

auto result = ljon::Parser::parse_file("config.ljon");
if (!result) {
    std::cerr << result.error << "\n";      // "line 12: row has 2 field(s), expected 3"
    return 1;
}

const ljon::Object& config = *result.object;
const std::string& title = config.get("title").as_string();
int64_t port = config.get("database").as_object()->get("port").as_int();
int64_t retries = config.get("retries").value_or<int64_t>(3);   // absent -> default

for (const ljon::Value& book : *config.get("books").as_array()) {
    std::cout << book.as_object()->get("title").as_string() << "\n";
}
```

- `Parser::parse_file(path)`, `Parser::parse_stream(std::istream&)` and `Parser::parse_string(std::string_view)` return a `ParseResult` with `object`, `error`, `line` and `success`.
- Files and streams are read line by line; the input is never held in memory as a whole.
- `ParseOptions::max_depth` (default 128) bounds nesting. Parsing does not recurse, so deep input cannot overflow the stack.

### Writing

```cpp
ljon::Object config;
config.insert("name", ljon::Value("My App"));
config.insert("port", ljon::Value(8080));

auto type = ljon::TypeDescriptor::compound({{"id", "int"}, {"name", "string"}}).with_alias("User");
auto users = std::make_shared<ljon::Array>(type);
auto user = std::make_shared<ljon::Object>();
user->insert("id", ljon::Value(1));
user->insert("name", ljon::Value("Smith, John"));
users->push_back(ljon::Value(user));
config.insert("users", ljon::Value(users));

std::string text = ljon::Writer::to_string(config);   // or Writer::write(stream, config)
```

- Strings are quoted only when needed, including when they would otherwise read back as a number or bool.
- Floats are written with the shortest text that reads back to the same value.
- An array without a `TypeDescriptor` gets one inferred from its elements (an empty one is written as `<string>`).
- Entries holding null are left out, because absence is null in LJON.
- The writer throws `std::runtime_error` for data LJON cannot represent: an invalid key, a non-finite float, null in a basic array, mixed or nested arrays, a row field that is not in the type, strings that are not UTF-8.

### API summary

```cpp
class Value {
    bool is_null(), is_bool(), is_int(), is_float(), is_string(), is_object(), is_array() const;

    // Throw std::runtime_error on a type mismatch
    bool as_bool() const;
    int64_t as_int() const;
    double as_float() const;                    // also accepts an int
    const std::string& as_string() const;
    std::shared_ptr<Object> as_object() const;
    std::shared_ptr<Array> as_array() const;

    template<typename T> T value_or(const T& default_value) const;
    bool equals(const Value&) const;            // deep; also == and !=
};

class Object {                                  // keeps document order and duplicate keys
    bool contains(const std::string& key) const;
    const Value& get(const std::string& key) const;       // last entry; null Value if absent
    std::vector<Value> get_all(const std::string& key) const;
    void insert(const std::string& key, const Value&);    // replace or add
    void append(const std::string& key, Value);           // always add
    Value& operator[](const std::string& key);
    size_t erase(const std::string& key);
    size_t size() const;  bool empty() const;
    const std::vector<std::pair<std::string, Value>>& entries() const;   // also begin()/end()
};

class Array {
    size_t size() const;  bool empty() const;
    Value& at(size_t);  Value& operator[](size_t);        // also begin()/end()
    void push_back(const Value&);
    const std::optional<TypeDescriptor>& get_type() const;
    void set_type(const TypeDescriptor&);
};

struct TypeDescriptor {
    static TypeDescriptor predefined(const std::string& name);      // int, float, string, bool, ISODATE
    static TypeDescriptor compound(const std::vector<Field>& fields);  // Field{name, type}
    TypeDescriptor with_alias(const std::string& name) const;
    bool is_predefined() const, is_compound() const;
    std::string type_name, alias;  std::vector<Field> fields;
};
```

Lookup by key is a linear scan over the object's entries.

See [`ljon_example.cpp`](ljon_example.cpp) for runnable examples.

## Building and testing

```bash
cmake -S . -B build -DLJON_BUILD_EXAMPLES=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

Tests are built by default when LJON is the top-level project (`-DLJON_BUILD_TESTS=OFF` to skip). The suite covers the reader, the writer, round trips, and 20,000 deterministic mutations of [`example.ljon`](example.ljon).

Use it from another CMake project after `cmake --install build`:

```cmake
find_package(ljon 0.2 REQUIRED)
target_link_libraries(your_target PRIVATE ljon::ljon)
```

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md).

## License

MIT License - see [LICENSE](LICENSE).
