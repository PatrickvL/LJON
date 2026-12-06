// LJON v0.3 tests of the C++ API. The format itself is covered by the
// conformance fixtures (tests/fixtures, run by fixture_tests); this file
// covers what they cannot: the value model, the event reader, the streaming
// writer, the formatter, options, files and streams, and robustness.
// No test framework: each CHECK reports its own line.
// Usage: ljon_tests [path/to/example.ljon]

#include "ljon_parser.h"

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <utility>

using namespace ljon;

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        ++g_checks;                                                              \
        if (!(cond)) {                                                           \
            ++g_failures;                                                        \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);          \
        }                                                                        \
    } while (0)

#define CHECK_EQ(got, want)                                                      \
    do {                                                                         \
        ++g_checks;                                                              \
        const std::string got_ = (got), want_ = (want);                          \
        if (got_ != want_) {                                                     \
            ++g_failures;                                                        \
            std::printf("FAIL %s:%d: got\n%s\nexpected\n%s\n", __FILE__, __LINE__, got_.c_str(), want_.c_str()); \
        }                                                                        \
    } while (0)

#define CHECK_THROWS(expr)                                                       \
    do {                                                                         \
        ++g_checks;                                                              \
        bool threw_ = false;                                                     \
        try { expr; } catch (const std::exception&) { threw_ = true; }           \
        if (!threw_) {                                                           \
            ++g_failures;                                                        \
            std::printf("FAIL %s:%d: expected an exception: %s\n", __FILE__, __LINE__, #expr); \
        }                                                                        \
    } while (0)

// Parses text that must be valid; returns the root value (null on failure).
static Value ok_at(int src_line, const std::string& text) {
    auto r = Parser::parse_string(text);
    ++g_checks;
    if (!r) {
        ++g_failures;
        std::printf("FAIL line %d: expected success, got: %s\n", src_line, r.error.c_str());
        return Value();
    }
    return r.value;
}
#define OK(text) ok_at(__LINE__, text)

// Parses text that must fail at `line` (0: not tied to a line).
static void err_at(int src_line, const std::string& text, size_t line) {
    auto r = Parser::parse_string(text);
    ++g_checks;
    if (r) {
        ++g_failures;
        std::printf("FAIL line %d: expected an error, got success\n", src_line);
    } else if (r.line != line || r.error.empty() || r.object) {
        ++g_failures;
        std::printf("FAIL line %d: expected an error on line %zu, got: %s\n", src_line, line, r.error.c_str());
    }
}
#define ERR(text, line) err_at(__LINE__, text, line)

static void test_values() {
    Value null, b(true), i(42), f(1.5), s("text"), s2(std::string("text")), n(nullptr);
    CHECK(null.is_null() && n.is_null() && null == n);
    CHECK(b.is_bool() && b.as_bool());
    CHECK(i.is_int() && i.as_int() == 42 && i.as_float() == 42.0);
    CHECK(f.is_float() && f.as_float() == 1.5);
    CHECK(s.is_string() && s.as_string() == "text" && s == s2);
    CHECK(i != f && Value(1) != Value(1.0) && Value("1") != Value(1));
    CHECK(null.is_scalar() && s.is_scalar());
    CHECK_THROWS(s.as_int());
    CHECK_THROWS(i.as_string());
    CHECK_THROWS(f.as_int());
    CHECK_THROWS(null.as_object());
    CHECK(s.value_or<int64_t>(7) == 7);
    CHECK(i.value_or<int64_t>(7) == 42);
    CHECK(null.value_or<std::string>("d") == "d");

    auto arr = std::make_shared<Array>(TypeDescriptor::predefined("int"));
    arr->push_back(Value(1));
    arr->push_back(Value(2));
    Value av(arr);
    CHECK(av.is_array() && !av.is_scalar() && av.as_array()->size() == 2);
    CHECK(av.as_array()->at(1).as_int() == 2);
    CHECK_THROWS(av.as_array()->at(2));
    CHECK(av.as_array()->get_type() && av.as_array()->get_type()->type_name == "int");
}

static void test_objects() {
    Object o;
    o.insert("a", Value(1));
    o.insert("b", Value(2));
    o.insert("a", Value(3));   // replaces, keeps the first position
    CHECK(o.size() == 2 && o.entries()[0].first == "a" && o.get("a").as_int() == 3);
    o.append("a", Value(4));   // keeps the duplicate; get returns the last
    CHECK(o.size() == 3 && o.get("a").as_int() == 4 && o.get_all("a").size() == 2);
    CHECK(o.contains("b") && !o.contains("c") && o.get("c").is_null());
    o["c"] = Value("x");
    CHECK(o.get("c").as_string() == "x");
    CHECK(o.erase("a") == 2 && o.size() == 2 && !o.contains("a"));
    CHECK(o.erase("zz") == 0);

    // The reader keeps duplicate keys; the last one wins on lookup.
    auto r = Parser::parse_string("k:1\nj:0\nk:2\n");
    CHECK(r && r.object && r.object->size() == 3 && r.object->get("k").as_int() == 2);
    CHECK(r.object->get_all("k").size() == 2);
}

static void test_roots_and_results() {
    auto r = Parser::parse_string("a:1\n");
    CHECK(r && r.object && r.value.is_object() && r.error.empty() && r.line == 0);
    r = Parser::parse_string("");
    CHECK(r && r.object && r.object->empty());
    r = Parser::parse_string("<int>:[\n1\n]\n");
    CHECK(r && !r.object && r.value.is_array() && r.value.as_array()->size() == 1);
    r = Parser::parse_string("42\n");
    CHECK(r && !r.object && r.value.is_int());
    r = Parser::parse_string("a:1\nb\n");
    CHECK(!r && !r.object && r.line == 2 && r.error.find("line 2") != std::string::npos);
    r = Parser::parse_string("a:\n");
    CHECK(!r && !r.error.empty());
}

static void test_types_are_exposed() {
    Value v = OK("<Port:int(1..65535)>\n"
                 "s<Server:{host<string>,port<Port>,role<string(a|b)?>,geo<{cc,zip<decimal(..10)>}>}>:[\n"
                 "h,80,~,DK,9.5\n]\n"
                 "p<Port>:[\n]\n");
    auto type = v.as_object()->get("s").as_array()->get_type();
    CHECK(type && type->is_compound() && type->alias == "Server" && type->fields.size() == 4);
    if (type && type->fields.size() == 4) {
        CHECK(type->leaf_count() == 5);
        CHECK(type->fields[0].name == "host" && type->fields[0].type.type_name == "string");
        const auto& port = type->fields[1].type;
        CHECK(port.type_name == "int" && port.min == "1" && port.max == "65535" && port.alias.empty());   // a field holds the resolved type
        const auto& role = type->fields[2].type;
        CHECK(role.nullable && role.members.size() == 2 && role.members[1] == "b");
        const auto& geo = type->fields[3].type;
        CHECK(geo.is_compound() && geo.fields.size() == 2 && geo.fields[0].type.is_any());
        CHECK(geo.fields[1].type.type_name == "decimal" && geo.fields[1].type.min.empty() &&
              geo.fields[1].type.max == "10");
    }
    auto ptype = v.as_object()->get("p").as_array()->get_type();
    CHECK(ptype && ptype->alias == "Port" && !ptype->same_type(TypeDescriptor::predefined("int")));
    TypeDescriptor a = TypeDescriptor::compound({{"x", "int"}, {"y"}});
    TypeDescriptor b = TypeDescriptor::compound({{"x", "int"}, {"y", "any"}}).with_alias("P");
    CHECK(a.same_type(b));
    CHECK(!a.same_type(TypeDescriptor::compound({{"x", "int"}})));
}

static void test_limits_and_encoding() {
    // Nesting limit: default 128 below the root, adjustable.
    std::string deep;
    for (int i = 0; i < 129; i++) deep += "o:\n";
    ERR(deep, 129);
    std::string fits;
    for (int i = 0; i < 128; i++) fits += "o:\n";
    for (int i = 0; i < 128; i++) fits += ";\n";
    OK(fits);
    ParseOptions shallow;
    shallow.max_depth = 1;
    CHECK(Parser::parse_string("a:\nb:1\n;\n", shallow));
    CHECK(!Parser::parse_string("a:\nb:\n;\n;\n", shallow));
    CHECK(!Parser::parse_string("a<any>:[\n<int>:[\n]\n]\n", shallow));

    // A very deep document is read and freed without recursion.
    ParseOptions unlimited;
    unlimited.max_depth = 200000;
    std::string huge;
    for (int i = 0; i < 100000; i++) huge += "o:\n";
    for (int i = 0; i < 100000; i++) huge += ";\n";
    CHECK(Parser::parse_string(huge, unlimited));

    // Ill-formed UTF-8 is rejected wherever it appears.
    ERR("a:\xC3\n", 1);                 // truncated sequence
    ERR("a:\x80\n", 1);                 // lone continuation byte
    ERR("a:\xC0\xAF\n", 1);             // overlong
    ERR("a:\xED\xA0\x80\n", 1);         // surrogate
    ERR("a:\xF4\x90\x80\x80\n", 1);     // beyond U+10FFFF
    ERR("a:1\n# \xFF\n", 2);            // in a comment
    ERR("v<string>:[\n\"\xC3\"\n]\n", 2);
    OK("a:\xF0\x9F\x98\x80\n");
    ERR(std::string("a:x\0y\n", 6), 1);   // NUL
    ERR("a:x\x7Fy\n", 1);                 // DEL
}

static void test_streams_and_files(const char* example) {
    std::istringstream in("a:1\r\nv<int>:[\r\n1\r\n]\r\n");
    auto r = Parser::parse_stream(in);
    CHECK(r && r.object->get("v").as_array()->size() == 1);

    std::istringstream bad("a:1\nb: 2\n");
    r = Parser::parse_stream(bad);
    CHECK(!r && r.line == 2);

    r = Parser::parse_file("/nonexistent/dir/file.ljon");
    CHECK(!r && !r.error.empty() && r.line == 0);

    if (!example) return;
    r = Parser::parse_file(example);
    CHECK(r);
    if (!r) {
        std::printf("  %s\n", r.error.c_str());
        return;
    }
    const Object& o = *r.object;
    CHECK(o.get("title").as_string() == "LJON Example Configuration");
    CHECK(o.get("maintainer").is_null() && o.contains("maintainer"));
    CHECK(o.get("database").as_object()->get("options").as_object()->get("pool").as_int() == 16);
    CHECK(o.get("servers").as_array()->at(1).as_object()->get("role").as_string() == "backup");
    CHECK(o.get("books").as_array()->at(2).as_object()->get("author").is_null());
    CHECK(o.get("orders").as_array()->at(0).as_object()->get("customer").as_object()->get("country").as_string() == "DK");
    CHECK(o.get("orders").as_array()->at(0).as_object()->get("total").as_string() == "99.50");
    CHECK(o.get("events").as_array()->size() == 5 && o.get("events").as_array()->at(4).as_array()->size() == 2);
    CHECK(o.get("strings").as_object()->get("quoted key").as_int() == 1);
}

// Records events as text, one per line.
struct Recorder : Handler {
    std::string log;
    static std::string text(const Value& v) {
        if (v.is_object()) {
            std::string out = "{";
            for (const auto& [key, value] : *v.as_object()) out += key + "=" + text(value) + " ";
            return out + "}";
        }
        if (v.is_null()) return "null";
        if (v.is_bool()) return v.as_bool() ? "true" : "false";
        if (v.is_int()) return "i" + std::to_string(v.as_int());
        if (v.is_float()) return "f" + detail::format_double(v.as_float(), false);
        return "'" + v.as_string() + "'";
    }
    void entry(const std::string& key, const Value& value) override { log += "entry " + key + " " + text(value) + "\n"; }
    void begin_object(const std::string* key) override { log += "object " + (key ? *key : std::string("-")) + "\n"; }
    void end_object() override { log += "end-object\n"; }
    void begin_array(const std::string* key, const TypeDescriptor& type) override {
        log += "array " + (key ? *key : std::string("-")) + " " +
               (type.is_compound() ? "compound" + std::to_string(type.fields.size()) : type.type_name) + "\n";
    }
    void element(const Value& value) override { log += "element " + text(value) + "\n"; }
    void end_array() override { log += "end-array\n"; }
    void root_scalar(const Value& value) override { log += "root " + text(value) + "\n"; }
};

static void test_events() {
    Recorder rec;
    auto r = Parser::parse_events(std::string_view("# c\n"
                                                   "a:1\n"
                                                   "o:\n"
                                                   "  b:x\n"
                                                   ";\n"
                                                   "rows<{id<int>,g<{n<string?>}>}>:[\n"
                                                   "1,~\n"
                                                   "]\n"
                                                   "mix<any>:[\n"
                                                   "2.5\n"
                                                   ":\n"
                                                   "k:~\n"
                                                   ";\n"
                                                   "<bool>:[\n"
                                                   "true\n"
                                                   "]\n"
                                                   "]\n"),
                                  rec);
    CHECK(r && !r.object && r.value.is_null());   // no tree is built
    CHECK_EQ(rec.log, "entry a i1\n"
                      "object o\n"
                      "entry b 'x'\n"
                      "end-object\n"
                      "array rows compound2\n"
                      "element {id=i1 g={n=null } }\n"
                      "end-array\n"
                      "array mix any\n"
                      "element f2.5\n"
                      "object -\n"
                      "entry k null\n"
                      "end-object\n"
                      "array - bool\n"
                      "element true\n"
                      "end-array\n"
                      "end-array\n");

    Recorder root_array;
    CHECK(Parser::parse_events(std::string_view("<string>:[\nx\n]\n"), root_array));
    CHECK_EQ(root_array.log, "array - string\nelement 'x'\nend-array\n");

    Recorder root_scalar;
    CHECK(Parser::parse_events(std::string_view("hello\n"), root_scalar));
    CHECK_EQ(root_scalar.log, "root 'hello'\n");

    // Events delivered before an error stand.
    Recorder partial;
    std::istringstream in("a:1\nb:2\nc: 3\nd:4\n");
    r = Parser::parse_events(in, partial);
    CHECK(!r && r.line == 3);
    CHECK_EQ(partial.log, "entry a i1\nentry b i2\n");
}

// Copies a document from the reader's events to a StreamWriter: a streaming
// transform that never holds the document.
struct Copier : Handler {
    StreamWriter& w;
    explicit Copier(StreamWriter& writer) : w(writer) {}
    void entry(const std::string& key, const Value& value) override { w.entry(key, value); }
    void begin_object(const std::string* key) override { key ? w.begin_object(*key) : w.begin_object(); }
    void end_object() override { w.end_object(); }
    void begin_array(const std::string* key, const TypeDescriptor& type) override {
        key ? w.begin_array(*key, type) : w.begin_array(type);
    }
    void element(const Value& value) override { w.element(value); }
    void end_array() override { w.end_array(); }
    void root_scalar(const Value& value) override { w.root_scalar(value); }
};

static std::string copy_through_events(const std::string& text, const WriteOptions& options = {}) {
    std::ostringstream out;
    StreamWriter writer(out, options);
    Copier copier(writer);
    auto r = Parser::parse_events(std::string_view(text), copier);
    if (!r) throw std::runtime_error(r.error);
    writer.finish();
    return out.str();
}

static void test_stream_writer() {
    std::ostringstream out;
    StreamWriter w(out);
    TypeDescriptor ranged = TypeDescriptor::predefined("int").with_alias("Port");
    ranged.min = "1";
    ranged.max = "65535";
    w.define(ranged);
    w.entry("title", Value("a: b"));
    w.entry("n", Value(nullptr));
    w.begin_object("db");
    w.entry("host", Value("x"));
    w.end_object();
    w.begin_array("ports", ranged);
    w.element(Value(80));
    w.end_array();
    const TypeDescriptor row = TypeDescriptor::compound(
        {{"id", "int"}, {"name", TypeDescriptor::predefined("string", true)}}).with_alias("Row");
    w.begin_array("rows", row);
    Object r1;
    r1.insert("id", Value(1));
    r1.insert("name", Value("Smith, John"));
    w.element(Value(std::make_shared<Object>(r1)));
    Object r2;
    r2.insert("id", Value(2));   // a missing field is written as null
    w.element(Value(std::make_shared<Object>(r2)));
    w.end_array();
    w.begin_array("again", row);
    w.end_array();
    w.begin_array("mix", TypeDescriptor::predefined("any"));
    w.element(Value("1"));
    w.begin_object();
    w.entry("k", Value(true));
    w.end_object();
    w.begin_array(TypeDescriptor::predefined("float"));
    w.element(Value(2));
    w.element(Value(2.5));
    w.end_array();
    w.end_array();
    w.finish();
    const std::string expected = "<Port:int(1..65535)>\n"
                                 "title:a: b\n"
                                 "n:~\n"
                                 "db:\n"
                                 "  host:x\n"
                                 ";\n"
                                 "ports<Port>:[\n"
                                 "  80\n"
                                 "]\n"
                                 "rows<Row:{id<int>,name<string?>}>:[\n"
                                 "  1,\"Smith, John\"\n"
                                 "  2,~\n"
                                 "]\n"
                                 "again<Row>:[\n"
                                 "]\n"
                                 "mix<any>:[\n"
                                 "  \"1\"\n"
                                 "  :\n"
                                 "    k:true\n"
                                 "  ;\n"
                                 "  <float>:[\n"
                                 "    2\n"
                                 "    2.5\n"
                                 "  ]\n"
                                 "]\n";
    CHECK_EQ(out.str(), expected);
    CHECK(Parser::parse_string(out.str()));

    {   // root array with counted closers and another indent
        std::ostringstream o;
        WriteOptions options;
        options.counts = true;
        options.indent = 4;
        StreamWriter s(o, options);
        s.begin_array(TypeDescriptor::predefined("string"));
        s.element(Value("]"));
        s.element(Value("x"));
        s.end_array();
        s.finish();
        CHECK_EQ(o.str(), "<string>:[\n    \"]\"\n    x\n]2\n");
    }
    {   // root scalar
        std::ostringstream o;
        StreamWriter s(o);
        s.root_scalar(Value("a:b"));
        s.finish();
        CHECK_EQ(o.str(), "\"a:b\"\n");
    }

    // Misuse and values that do not fit the declared type are refused.
    const TypeDescriptor ints = TypeDescriptor::predefined("int");
    std::ostringstream o;
    { StreamWriter s(o); CHECK_THROWS(s.element(Value(1))); }
    { StreamWriter s(o); CHECK_THROWS(s.end_object()); }
    { StreamWriter s(o); CHECK_THROWS(s.end_array()); }
    { StreamWriter s(o); s.begin_object("a"); CHECK_THROWS(s.finish()); }
    { StreamWriter s(o); s.begin_object("a"); CHECK_THROWS(s.end_array()); }
    { StreamWriter s(o); s.entry("a", Value(1)); CHECK_THROWS(s.root_scalar(Value(1))); }
    { StreamWriter s(o); s.entry("a", Value(1)); CHECK_THROWS(s.begin_array(ints)); }
    { StreamWriter s(o); s.begin_array("v", ints); CHECK_THROWS(s.entry("a", Value(1))); }
    { StreamWriter s(o); s.begin_array("v", ints); CHECK_THROWS(s.element(Value("x"))); }
    { StreamWriter s(o); s.begin_array("v", ints); CHECK_THROWS(s.element(Value(1.5))); }
    { StreamWriter s(o); s.begin_array("v", ints); CHECK_THROWS(s.element(Value(nullptr))); }
    { StreamWriter s(o); s.begin_array("v", ints); CHECK_THROWS(s.begin_object()); }
    { StreamWriter s(o); s.begin_array("v", ranged); CHECK_THROWS(s.element(Value(0))); }
    { StreamWriter s(o); s.begin_array("v", TypeDescriptor::predefined("ISODATE")); CHECK_THROWS(s.element(Value("2023-02-29"))); }
    { StreamWriter s(o); s.begin_array("v", TypeDescriptor::predefined("decimal")); CHECK_THROWS(s.element(Value("1e5"))); }
    { StreamWriter s(o); CHECK_THROWS(s.begin_array("v", TypeDescriptor::predefined("integer"))); }
    { StreamWriter s(o); s.begin_array("v", row); CHECK_THROWS(s.element(Value(1))); }
    { StreamWriter s(o); s.begin_array("v", row); Object bad; bad.insert("name", Value("x")); CHECK_THROWS(s.element(Value(std::make_shared<Object>(bad)))); }
    { StreamWriter s(o); CHECK_THROWS(s.entry("a", Value(std::numeric_limits<double>::infinity()))); }
    { StreamWriter s(o); CHECK_THROWS(s.entry("a", Value(std::numeric_limits<double>::quiet_NaN()))); }
    { StreamWriter s(o); CHECK_THROWS(s.entry("a", Value(std::string("bad \xFF utf8")))); }
    { StreamWriter s(o); CHECK_THROWS(s.entry("a", Value(std::make_shared<Object>()))); }
}

static void test_writer() {
    // Declared array types are kept; arrays without one get an inferred type.
    Object root;
    auto typed = std::make_shared<Array>(TypeDescriptor::predefined("float", true).with_alias("F"));
    typed->push_back(Value(1));
    typed->push_back(Value(nullptr));
    root.insert("t", Value(typed));
    auto plain = std::make_shared<Array>();
    plain->push_back(Value(1.0));
    plain->push_back(Value(2));
    root.insert("p", Value(plain));
    root.insert("f", Value(3.0));
    CHECK_EQ(Writer::to_string(root), "t<F:float?>:[\n  1\n  ~\n]\np<float>:[\n  1\n  2\n]\nf:3.0\n");

    WriteOptions options;
    options.indent = 0;
    options.counts = true;
    CHECK_EQ(Writer::to_string(root, options), "t<F:float?>:[\n1\n~\n]2\np<float>:[\n1\n2\n]2\nf:3.0\n");

    std::ostringstream out;
    Writer::write(out, Value(std::make_shared<Object>(root)));
    CHECK_EQ(out.str(), Writer::to_string(root));

    // A declared type the elements do not fit is an error, not silently changed.
    auto wrong = std::make_shared<Array>(TypeDescriptor::predefined("int"));
    wrong->push_back(Value("x"));
    CHECK_THROWS(Writer::to_string(Value(wrong)));

    // Duplicate keys are written as they are held.
    Object dup;
    dup.append("k", Value(1));
    dup.append("k", Value(2));
    CHECK_EQ(Writer::to_string(dup), "k:1\nk:2\n");

    // An inferred float keeps its kind through a round trip.
    Value back = OK(Writer::to_string(root));
    CHECK(back.as_object()->get("f").is_float());
    CHECK(back.as_object()->get("p").as_array()->at(1).is_float());
}

static void test_format() {
    CHECK_EQ(format("# top\n"
                    "\n"
                    "   a :  1   \n"
                    "\"k\" :\tx y\n"
                    "o :\n"
                    "b: \" kept \"  \n"
                    "      # inner\n"
                    "\t;\n"
                    "rows < { id < int > , name < string ? > } > : [\n"
                    " 1 , \"a , b\"\t\n"
                    "2,  x y \n"
                    "    ] 2\n"
                    "mix<any>:[\n"
                    ":\n"
                    "k:1\n"
                    ";\n"
                    "< int > : [\n"
                    "1 \n"
                    "]\n"
                    "]\r\n"
                    "< P : int >\n"),
             "# top\n"
             "\n"
             "a:1\n"
             "\"k\":x y\n"
             "o:\n"
             "  b:\" kept \"\n"
             "  # inner\n"
             ";\n"
             "rows<{id<int>,name<string?>}>:[\n"
             "  1,\"a , b\"\n"
             "  2,x y\n"
             "]2\n"
             "mix<any>:[\n"
             "  :\n"
             "    k:1\n"
             "  ;\n"
             "  <int>:[\n"
             "    1\n"
             "  ]\n"
             "]\n"
             "<P:int>\n");
    CHECK_EQ(format("a:\nb:1\n;\n", 4), "a:\n    b:1\n;\n");
    CHECK_EQ(format(""), "");
    CHECK_EQ(format("  42  "), "42\n");
    CHECK_EQ(format("<int>:[\n 1\n]"), "<int>:[\n  1\n]\n");

    // What cannot be made valid is reported with its line.
    try {
        ++g_checks;
        (void)format("a:1\nv<int>:[\nx\n]\n");
        ++g_failures;
        std::printf("FAIL %s:%d: format accepted an invalid document\n", __FILE__, __LINE__);
    } catch (const ParseError& e) {
        CHECK(e.line == 3);
    }
    CHECK_THROWS(format("a:\n"));
    CHECK_THROWS(format("a:1\n;\n"));
}

// Deterministic generator for the mutation test.
static uint32_t g_seed = 0x1234567u;
static uint32_t next_random() {
    g_seed ^= g_seed << 13;
    g_seed ^= g_seed >> 17;
    g_seed ^= g_seed << 5;
    return g_seed;
}

// Whatever the input, the reader either rejects it or yields a document that
// the writer, the event copy and the formatter all agree on.
static void check_consistent(const std::string& text) {
    auto r = Parser::parse_string(text);
    if (!r) {
        // format() may repair whitespace the reader rejects; it must not crash.
        try {
            (void)format(text);
        } catch (const ParseError&) {
        }
        return;
    }
    const std::string written = Writer::to_string(r.value);
    auto again = Parser::parse_string(written);
    CHECK(again && again.value == r.value);
    CHECK_EQ(Writer::to_string(again.value), written);
    CHECK_EQ(copy_through_events(text), written);
    try {
        const std::string formatted = format(text);
        auto f = Parser::parse_string(formatted);
        CHECK(f && f.value == r.value);
        CHECK_EQ(format(formatted), formatted);
    } catch (const ParseError& e) {
        ++g_checks;
        ++g_failures;
        std::printf("FAIL format rejected a valid document: line %zu: %s\n", e.line, e.what());
    }
}

static void test_roundtrips_and_mutations(const char* example) {
    const char* documents[] = {
        "",
        "42\n",
        "\"a:b\"\n",
        "<any>:[\n~\n:\n;\n<any>:[\n]\n]\n",
        "a:1\nb:\n  c<{x,y<float?>}>:[\n  1,~\n  \"2\",2.5\n  ]2\n;\n",
        "<T:{a<int(0..9)>,b<string(x|y)>}>\nv<T>:[\n1,x\n]\nw<T>:[\n]\n",
        "d<ISODATE>:[\n2024-02-29\n]\nm<decimal>:[\n1.50\n]\n\"k k\":\"1\"\n",
    };
    for (const char* doc : documents) check_consistent(doc);

    if (!example) return;
    std::ifstream in(example, std::ios::binary);
    std::ostringstream buffer;
    buffer << in.rdbuf();
    const std::string seed_text = buffer.str();
    CHECK(!seed_text.empty());
    check_consistent(seed_text);

    const std::string alphabet = ":;[]<>{},\"\\#~?|().\n\r\t 0159-+eTZax";
    for (int round = 0; round < 4000; round++) {
        std::string text = seed_text;
        const uint32_t edits = 1 + next_random() % 3;
        for (uint32_t e = 0; e < edits && !text.empty(); e++) {
            const size_t pos = next_random() % text.size();
            const char c = alphabet[next_random() % alphabet.size()];
            switch (next_random() % 4) {
                case 0: text[pos] = c; break;
                case 1: text.insert(pos, 1, c); break;
                case 2: text.erase(pos, 1 + next_random() % 3); break;
                default: {   // duplicate or drop a whole line
                    const size_t nl = text.rfind('\n', pos);
                    const size_t start = nl == std::string::npos ? 0 : nl + 1;
                    size_t end = text.find('\n', pos);
                    end = end == std::string::npos ? text.size() : end + 1;
                    if (end <= start) break;
                    if (next_random() % 2) text.insert(start, text.substr(start, end - start));
                    else text.erase(start, end - start);
                }
            }
        }
        check_consistent(text);
    }
}

int main(int argc, char** argv) {
    const char* example = argc > 1 ? argv[1] : nullptr;
    using Test = void (*)();
    const std::pair<const char*, Test> tests[] = {
        {"test_values", test_values},
        {"test_objects", test_objects},
        {"test_roots_and_results", test_roots_and_results},
        {"test_types_are_exposed", test_types_are_exposed},
        {"test_limits_and_encoding", test_limits_and_encoding},
        {"test_events", test_events},
        {"test_stream_writer", test_stream_writer},
        {"test_writer", test_writer},
        {"test_format", test_format},
    };
    for (const auto& [name, test] : tests) {
        try {
            test();
        } catch (const std::exception& e) {
            ++g_failures;
            std::printf("FAIL %s threw: %s\n", name, e.what());
        }
    }
    try {
        test_streams_and_files(example);
        test_roundtrips_and_mutations(example);
    } catch (const std::exception& e) {
        ++g_failures;
        std::printf("FAIL example tests threw: %s\n", e.what());
    }
    if (!example) std::printf("note: no example file given, skipping the example and mutation tests\n");

    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
