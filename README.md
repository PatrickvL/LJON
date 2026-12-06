# LJON - Line-based JSON-like Object Notation

[![CI](https://github.com/PatrickvL/LJON/actions/workflows/ci.yml/badge.svg)](https://github.com/PatrickvL/LJON/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](https://opensource.org/licenses/MIT)
[![C++17](https://img.shields.io/badge/C%2B%2B-17-blue.svg)](https://en.wikipedia.org/wiki/C%2B%2B17)

**LJON** is a deterministic, line-oriented data format: one statement per line, explicit closers, typed arrays with rows, and no input that can be read two ways. It holds everything JSON holds, and converts to and from JSON without loss.

This repository holds:

| | |
| --- | --- |
| [`ljon_v0.3_specification.md`](ljon_v0.3_specification.md) | the specification |
| [`ljon_parser.h`](ljon_parser.h) | the C++17 header-only reference implementation: tree reader, event reader, writer, streaming writer, formatter |
| [`tools/`](tools/ljon_cli.cpp) | the `ljon` command-line tool: check, format, convert from and to JSON, convert from CSV |
| [`python/`](python/README.md), [`typescript/`](typescript/README.md) | reader and canonical writer for Python and TypeScript |
| [`tests/fixtures/`](tests/fixtures/README.md) | language-neutral conformance fixtures, passed by all three implementations |
| [`bench/`](bench/README.md) | token counts against JSON and TOON |
| [`editors/vscode/`](editors/vscode/README.md) | syntax highlighting (untested in an editor) |

**Status:** version 0.3, pre-1.0. The format may still change between minor versions; see [CHANGELOG.md](CHANGELOG.md) for the versioning policy and the changes from v0.2. We know of no users other than this repository's own tests.

## The format at a glance

```ljon
# A comment is a line of its own
title:My Application
homepage:https://example.com/docs?page=1#intro
debug:true
owner:~

database:
  host:localhost
  port:5432
;

values<int>:[
  1
  2
  3
]

<Port:int(1..65535)>
servers<{host<string>,port<Port>,role<string(primary|backup)>}>:[
  db1,5432,primary
  db2,5432,backup
]

books<Book:{id<int>,title<string>,author<string?>}>:[
  1,Dune,Frank Herbert
  2,"Smith, John",~
]2

events<any>:[
  startup
  :
    type:deploy
    tags<string>:[
      web
    ]
  ;
]
```

- **Entries** are `key:value`, with no space after the colon. Spaces inside a value are part of it.
- **Objects** open with `key:` and close with `;`.
- **Arrays** open with `key<Type>:[` and close with `]`, or with `]N` to state the element count, which is then checked.
- **Rows** of a compound-type array are comma-separated, positional and checked for length. Nested field groups (`customer<{name,city}>`) flatten into the row.
- **`any` arrays** hold scalars, objects (`:` … `;`) and arrays (`<Type>:[` … `]`).
- **Null is `~`.** A typed element or field accepts it only when its type ends in `?`.
- **Types** are `any`, `int`, `float`, `decimal`, `string`, `bool` and `ISODATE`, with optional ranges (`int(0..9)`) and string enums (`string(a|b)`). Values are checked against them.
- **Aliases** name a type: defined on first use (`<Book:{...}>`) or on a line of their own (`<Port:int(1..65535)>`), then referred to by name.
- **Indentation is cosmetic.** The closers define the structure.
- **The root** is an object (as above), an array (`<Type>:[` … `]`) or a single scalar.

### Values

| Written | Read as |
| --- | --- |
| `count:42` | int |
| `pi:3.14159`, `big:1e5` | float |
| `on:true` | bool |
| `owner:~` | null |
| `name:hello world`, `time:10:30:00`, `url:https://example.com/#top` | string |
| `zip:01234`, `ip:192.168.1.10` | string (not valid numbers) |
| `version:"1"`, `tilde:"~"` | string (quoted values are always strings) |
| `empty:""` | empty string |

In a typed array or field the declared type decides instead: in a `<string>` array `123` is text, and in an `<int>` array `abc` is an error.

### Quoting

There are no reserved characters. A value needs quotes only when it would otherwise be read as something else: when it is empty, starts or ends with a space, would read as a number, bool or null where the type is inferred, contains a comma inside a row, or starts with `#` or `]` as an array element. The [specification](ljon_v0.3_specification.md#10-json-mapping) has the exact table.

```ljon
number_text:"42"
padded:" leading space"
two_lines:"first\nsecond"
quote_inside:He said "hello"
```

Inside quotes, `""` is a quote and `\\ \n \r \t \uXXXX` are escapes.

### Errors, not guesses

Malformed input is rejected with a line number; nothing is repaired or dropped. For example: a space after `:`, trailing whitespace, a row with the wrong number of cells, an empty cell, a value that does not match its declared type or constraint, a date that does not exist, a `]N` whose count is wrong, an integer that does not fit 64 bits, a missing or stray `;` or `]`, invalid UTF-8.

### Limitations

- No multi-line values (use `\n` in a quoted value)
- A nested field group cannot be null as a whole, and a row cannot hold an array; such data goes in an `any` array
- Type definitions cannot be imported from another document

## LJON, JSON and TOON

Every JSON value has one canonical LJON text ([specification §10](ljon_v0.3_specification.md#10-json-mapping)), and reading it gives the JSON value back. The `ljon` tool and all three implementations produce that text, byte for byte.

```bash
ljon from-json data.json > data.ljon     # --untyped, --counts
ljon to-json data.ljon                   # --compact
ljon from-csv table.csv --key rows
ljon check data.ljon
ljon fmt data.ljon --write               # tidy whitespace and indentation, keep comments
```

Token counts on six synthetic data sets (tiktoken `o200k_base`; method, per-set numbers and caveats in [`bench/`](bench/README.md)):

| | JSON pretty | JSON compact | TOON 4.4 | LJON | LJON untyped |
| --- | ---: | ---: | ---: | ---: | ---: |
| total tokens | 23482 | 13970 | 12125 | 11158 | 10938 |
| relative to JSON compact | 168% | 100% | 87% | 80% | 78% |

LJON is not the smallest on every data set: compact JSON is smaller on the two sets without tables, and TOON is smaller on long scalar arrays. These are token counts only. How accurately language models read or write LJON has **not** been measured.

## Using the C++ library

Header-only, C++17, standard library only: copy [`ljon_parser.h`](ljon_parser.h) into your project, or use CMake (below). [`ljon_example.cpp`](ljon_example.cpp) has runnable examples of everything in this section.

### Reading into a tree

```cpp
#include "ljon_parser.h"

auto result = ljon::Parser::parse_file("config.ljon");
if (!result) {
    std::cerr << result.error << "\n";      // "line 12: ..."
    return 1;
}

const ljon::Object& config = *result.object;     // null when the root is an array or a scalar: use result.value
const std::string& title = config.get("title").as_string();
int64_t port = config.get("database").as_object()->get("port").as_int();
int64_t retries = config.get("retries").value_or<int64_t>(3);   // absent or null -> default

for (const ljon::Value& book : *config.get("books").as_array()) {
    std::cout << book.as_object()->get("title").as_string() << "\n";
}
```

- `Parser::parse_file(path)`, `parse_stream(std::istream&)` and `parse_string(std::string_view)` return a `ParseResult` with `value`, `object`, `error`, `line` and `success`.
- Files and streams are read line by line; the input text is never held in memory as a whole.
- `ParseOptions::max_depth` (default 128) bounds nesting. Reading does not recurse, so deep input cannot overflow the stack.
- `decimal` and `ISODATE` values are validated and returned as strings.

### Reading with events

```cpp
struct Counter : ljon::Handler {
    size_t rows = 0;
    void entry(const std::string& key, const ljon::Value& value) override {}
    void begin_object(const std::string* key) override {}       // key is null for an element of an any array
    void end_object() override {}
    void begin_array(const std::string* key, const ljon::TypeDescriptor& type) override {}
    void element(const ljon::Value& value) override { ++rows; } // a scalar, or a row as an object
    void end_array() override {}
    void root_scalar(const ljon::Value& value) override {}
};

Counter counter;
std::ifstream in("big.ljon", std::ios::binary);
auto result = ljon::Parser::parse_events(in, counter);   // builds no tree
```

Events arrive as lines are read. If the document turns out to be invalid, the events already delivered stand and `result` reports the error.

### Writing

```cpp
ljon::Object config;
config.insert("name", ljon::Value("My App"));
config.insert("owner", ljon::Value(nullptr));

auto users = std::make_shared<ljon::Array>();          // no declared type: one is inferred
auto user = std::make_shared<ljon::Object>();
user->insert("id", ljon::Value(1));
user->insert("name", ljon::Value("Smith, John"));
users->push_back(ljon::Value(user));
config.insert("users", ljon::Value(users));

std::string text = ljon::Writer::to_string(config);    // or Writer::write(stream, config)
```

- An array with a `TypeDescriptor` is written with it, and its elements are checked against it. An array without one gets the type the canonical encoding infers.
- `WriteOptions`: `indent` (default 2), `counts` (write `]N`), `typed` (`false` writes the untyped canonical variant).
- Strings are quoted only when needed; floats are written with the shortest text that reads back to the same value.
- The writer throws `std::runtime_error` for data LJON cannot represent or that does not fit its declared type: a non-finite float, a value outside a range or enum, null where the type has no `?`, a row field that is not in the type, strings that are not UTF-8.

`ljon::StreamWriter` writes a document piece by piece, without a tree, with the same checks:

```cpp
ljon::StreamWriter w(std::cout);
w.entry("source", ljon::Value("api"));
w.begin_array("ports", ljon::TypeDescriptor::predefined("int"));
w.element(ljon::Value(80));
w.end_array();
w.finish();
```

### Formatting

```cpp
std::string tidy = ljon::format(text);   // throws ljon::ParseError (with .line) if it cannot be made valid
```

`format` re-indents, removes whitespace the format forbids (around `:` and `,`, at line ends) and keeps comments and blank lines. The result is validated before it is returned.

### Value model

```cpp
class Value {
    bool is_null(), is_bool(), is_int(), is_float(), is_string(), is_object(), is_array(), is_scalar() const;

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
    static TypeDescriptor predefined(const std::string& name, bool nullable = false);
    static TypeDescriptor compound(const std::vector<Field>& fields);   // Field{name, type}
    TypeDescriptor with_alias(const std::string& name) const;
    bool is_predefined() const, is_compound() const, is_any() const;
    std::string type_name, alias, min, max;    // min/max: range bounds as written
    bool nullable;
    std::vector<std::string> members;          // string enum
    std::vector<Field> fields;
};
```

Lookup by key is a linear scan over the object's entries.

## Building and testing

```bash
cmake -S . -B build -DLJON_BUILD_EXAMPLES=ON
cmake --build build
ctest --test-dir build --output-on-failure
python3 python/test_fixtures.py
node typescript/test_fixtures.ts          # Node 22.18 or newer
```

Tests and the `ljon` tool are built by default when LJON is the top-level project (`-DLJON_BUILD_TESTS=OFF`, `-DLJON_BUILD_TOOLS=OFF` to skip). `ctest` runs the conformance fixtures and the C++ API tests, which include 4,000 deterministic mutations of [`example.ljon`](example.ljon) checked for agreement between reader, writer, event reader and formatter.

Use it from another CMake project after `cmake --install build`:

```cmake
find_package(ljon 0.3 REQUIRED)
target_link_libraries(your_target PRIVATE ljon::ljon)
```

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md).

## License

MIT License - see [LICENSE](LICENSE).
