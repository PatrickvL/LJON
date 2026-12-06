// LJON v0.2 test suite. No test framework: each CHECK reports its own line.
// Usage: ljon_tests [path/to/example.ljon]

#include "ljon_parser.h"

#include <cstdint>
#include <cstdio>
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

// Parses text that must be valid; returns the root (empty object on failure).
static std::shared_ptr<Object> ok_at(int src_line, const std::string& text) {
    auto r = Parser::parse_string(text);
    ++g_checks;
    if (!r) {
        ++g_failures;
        std::printf("FAIL line %d: expected success, got: %s\n", src_line, r.error.c_str());
        return std::make_shared<Object>();
    }
    return r.object;
}
#define OK(text) ok_at(__LINE__, text)

// Parses text that must fail at `line` with a message containing `needle`.
static void err_at(int src_line, const std::string& text, size_t line, const std::string& needle) {
    auto r = Parser::parse_string(text);
    ++g_checks;
    if (r) {
        ++g_failures;
        std::printf("FAIL line %d: expected an error containing '%s', got success\n", src_line, needle.c_str());
    } else if (r.line != line || r.error.find(needle) == std::string::npos || r.object) {
        ++g_failures;
        std::printf("FAIL line %d: expected line %zu '%s', got: %s\n", src_line, line, needle.c_str(),
                    r.error.c_str());
    }
}
#define ERR(text, line, needle) err_at(__LINE__, text, line, needle)

static void test_object_entries() {
    auto o = OK("title:My Application\nnext:1\n");
    CHECK(o->get("title").as_string() == "My Application");
    CHECK(o->get("next").as_int() == 1);

    o = OK("email:admin@example.com\nsms:+1234567890\nip:192.168.1.10\nd:2024-01-15\nname:caf\xC3\xA9\n");
    CHECK(o->get("email").as_string() == "admin@example.com");
    CHECK(o->get("sms").as_string() == "+1234567890");
    CHECK(o->get("ip").as_string() == "192.168.1.10");
    CHECK(o->get("d").as_string() == "2024-01-15");
    CHECK(o->get("name").as_string() == "caf\xC3\xA9");

    CHECK(o->get("missing").is_null());
    CHECK(!o->contains("missing"));

    // Last line without a terminator, CRLF line endings, empty document.
    CHECK(OK("a:1")->get("a").as_int() == 1);
    o = OK("a:x\r\nb:\r\n  c:2\r\n;\r\n");
    CHECK(o->get("a").as_string() == "x");
    CHECK(o->get("b").as_object()->get("c").as_int() == 2);
    CHECK(OK("")->empty());
    CHECK(OK("\n\n# only a comment\n")->empty());
}

static void test_inference() {
    auto o = OK("i:42\nn:-7\nz:0\nf:1.5\ne:1.5e3\ne2:1e5\ne3:2E-3\nt:true\nb:false\n"
                "zip:01234\nplus:+5\ndot:.5\ntrail:1.\nneg0:-0\nword:True\nq:\"42\"\nqt:\"true\"\n");
    CHECK(o->get("i").is_int() && o->get("i").as_int() == 42);
    CHECK(o->get("n").as_int() == -7);
    CHECK(o->get("z").as_int() == 0);
    CHECK(o->get("f").is_float() && o->get("f").as_float() == 1.5);
    CHECK(o->get("e").is_float() && o->get("e").as_float() == 1500.0);
    CHECK(o->get("e2").is_float() && o->get("e2").as_float() == 100000.0);
    CHECK(o->get("e3").as_float() == 0.002);
    CHECK(o->get("t").as_bool() == true);
    CHECK(o->get("b").as_bool() == false);
    CHECK(o->get("zip").is_string() && o->get("zip").as_string() == "01234");
    CHECK(o->get("plus").is_string());
    CHECK(o->get("dot").is_string());
    CHECK(o->get("trail").is_string());
    CHECK(o->get("neg0").is_int() && o->get("neg0").as_int() == 0);
    CHECK(o->get("word").is_string());
    CHECK(o->get("q").is_string() && o->get("q").as_string() == "42");
    CHECK(o->get("qt").is_string() && o->get("qt").as_string() == "true");

    o = OK("max:9223372036854775807\nmin:-9223372036854775808\n");
    CHECK(o->get("max").as_int() == std::numeric_limits<int64_t>::max());
    CHECK(o->get("min").as_int() == std::numeric_limits<int64_t>::min());
    ERR("a:1\nn:99999999999999999999\n", 2, "does not fit in 64 bits");
    ERR("n:-9223372036854775809\n", 1, "does not fit in 64 bits");
    ERR("f:1e999\n", 1, "out of range");
}

static void test_quoting() {
    auto o = OK("a:\"needs quotes\"\nb:\"key:value\"\nc:\"He said \"\"hello\"\"\"\nd:\"\"\ne:\" lead\"\n"
                "f:\"line1\\nline2\\ttab\\\\slash\\r\"\ng:\"\\u0041\\u00e9\\u20AC\"\nh:5\" disk\n");
    CHECK(o->get("a").as_string() == "needs quotes");
    CHECK(o->get("b").as_string() == "key:value");
    CHECK(o->get("c").as_string() == "He said \"hello\"");
    CHECK(o->get("d").is_string() && o->get("d").as_string().empty());
    CHECK(o->get("e").as_string() == " lead");
    CHECK(o->get("f").as_string() == "line1\nline2\ttab\\slash\r");
    CHECK(o->get("g").as_string() == "A\xC3\xA9\xE2\x82\xAC");
    CHECK(o->get("h").as_string() == "5\" disk");
    ERR("i:C:\\dir\n", 1, "reserved character ':'");
    CHECK(OK("i:C\\dir\n")->get("i").as_string() == "C\\dir");   // no escapes outside quotes

    ERR("a:\"open\n", 1, "unterminated");
    ERR("a:\"closed\"x\n", 1, "after the closing quote");
    ERR("a:\"bad\\q\"\n", 1, "invalid escape");
    ERR("a:\"bad\\\"\n", 1, "invalid escape");
    ERR("a:\"\\u12\"\n", 1, "four hexadecimal digits");
    ERR("a:\"\\ud800\"\n", 1, "surrogate");
    ERR("a:\"tab\there\"\n", 1, "control character");
    // A quoted value never continues on the next line.
    ERR("a:\"line1\nline2\"\n", 1, "unterminated");
}

static void test_reserved_and_whitespace() {
    ERR("a:b:c\n", 1, "reserved character ':'");
    ERR("a:x;y\n", 1, "reserved character ';'");
    ERR("a:x[0]\n", 1, "reserved character '['");
    ERR("a:x<y\n", 1, "reserved character '<'");
    ERR("a:1 # trailing\n", 1, "reserved character '#'");
    ERR("a: 1\n", 1, "whitespace");
    ERR("a:1 \n", 1, "trailing whitespace");
    ERR("a:1\t\n", 1, "trailing whitespace");
    ERR("a :1\n", 1, "expected ':' after key 'a'");
    ERR("a:x\ty\x01\n", 1, "control character");
    // Whitespace-only lines are blank lines.
    CHECK(OK("a:1\n   \n\t\nb:2\n")->size() == 2);
    // Commas are ordinary outside compound rows.
    CHECK(OK("a:x,y\n")->get("a").as_string() == "x,y");
    auto o = OK("v<string>:[\na,b\n]\n");
    CHECK(o->get("v").as_array()->at(0).as_string() == "a,b");
}

static void test_keys() {
    CHECK(OK("_a1:1\nB_2:2\n")->size() == 2);
    ERR("1st:1\n", 1, "expected a key");
    ERR("my-key:1\n", 1, "expected ':' after key 'my'");
    ERR("\"k\":1\n", 1, "expected a key");
    ERR("justakey\n", 1, "expected ':' after key 'justakey'");
    ERR(":1\n", 1, "expected a key");
    ERR("caf\xC3\xA9:1\n", 1, "expected ':' after key 'caf'");
}

static void test_duplicate_keys_and_order() {
    auto o = OK("b:1\na:2\nb:3\n");
    CHECK(o->size() == 3);
    CHECK(o->entries()[0].first == "b" && o->entries()[1].first == "a" && o->entries()[2].first == "b");
    CHECK(o->get("b").as_int() == 3);   // last one
    auto all = o->get_all("b");
    CHECK(all.size() == 2 && all[0].as_int() == 1 && all[1].as_int() == 3);

    Object built;
    built.insert("k", Value(1));
    built.insert("k", Value(2));        // insert replaces
    built.append("k", Value(3));        // append adds
    CHECK(built.size() == 2 && built.get("k").as_int() == 3);
    built["k"] = Value(4);
    built["new"] = Value("x");
    CHECK(built.size() == 3 && built.get("k").as_int() == 4);
    CHECK(built.erase("k") == 2 && built.size() == 1);
}

static void test_blocks_and_indentation() {
    // Closers alone define structure: any indentation, including none.
    auto zero = OK("db:\nhost:x\nopts:\ndeep:1\n;\n;\nafter:1\n");
    auto four = OK("db:\n    host:x\n    opts:\n\tdeep:1\n    ;\n;\nafter:1\n");
    auto odd = OK("      db:\n host:x\n   opts:\n deep:1\n      ;\n  ;\n   after:1\n");
    CHECK(Value(zero) == Value(four));
    CHECK(Value(zero) == Value(odd));
    CHECK(zero->get("db").as_object()->get("opts").as_object()->get("deep").as_int() == 1);
    CHECK(zero->get("after").as_int() == 1);

    // Empty object.
    auto e = OK("empty:\n;\n");
    CHECK(e->get("empty").is_object() && e->get("empty").as_object()->empty());

    ERR("a:1\n;\nb:2\n", 2, "';' without an open object");
    ERR("a:1\n]\n", 2, "']' without an open array");
    ERR("db:\n  host:x\nafter:1\n", 3, "unclosed object (missing ';'), opened at line 1");
    ERR("v<int>:[\n1\n", 2, "unclosed array (missing ']'), opened at line 1");
    ERR("v<int>:[\n1\n;\n", 3, "reserved character ';'");
    ERR("a:\n;;\n", 2, "expected a key");

    // Nesting is bounded, and deep input does not recurse on the C++ stack.
    std::string deep;
    for (int i = 0; i < 100000; i++) deep += "k:\n";
    ERR(deep, 129, "nesting deeper than 128");
    ParseOptions wide;
    wide.max_depth = 200000;
    std::string closed = deep;
    for (int i = 0; i < 100000; i++) closed += ";\n";
    CHECK(static_cast<bool>(Parser::parse_string(closed, wide)));
}

static void test_comments() {
    auto o = OK("# top\na:1\n   # indented comment\nv<string>:[\n# inside an array\nx\n]\nb:\n# inside an object\n;\n");
    CHECK(o->size() == 3);
    CHECK(o->get("v").as_array()->size() == 1);
    ERR("v<string>:[\nx # no\n]\n", 2, "reserved character '#'");
    CHECK(OK("v<string>:[\n\"#x\"\n]\n")->get("v").as_array()->at(0).as_string() == "#x");
}

static void test_basic_arrays() {
    auto o = OK("i<int>:[\n1\n-2\n]\nf<float>:[\n1\n2.5\n1e3\n]\nb<bool>:[\ntrue\nfalse\n]\n"
                "s<string>:[\n123\ntrue\n01234\nhello world\n\"\"\n]\nd<ISODATE>:[\n2024-01-15\n\"2024-01-15T10:00:00Z\"\n]\n"
                "none<int>:[\n]\n");
    auto i = o->get("i").as_array();
    CHECK(i->size() == 2 && i->at(0).as_int() == 1 && i->at(1).as_int() == -2);
    CHECK(i->get_type() && i->get_type()->is_predefined() && i->get_type()->type_name == "int");
    auto f = o->get("f").as_array();
    CHECK(f->size() == 3 && f->at(0).is_float() && f->at(0).as_float() == 1.0 && f->at(2).as_float() == 1000.0);
    auto b = o->get("b").as_array();
    CHECK(b->at(0).as_bool() && !b->at(1).as_bool());
    auto s = o->get("s").as_array();
    CHECK(s->size() == 5);
    CHECK(s->at(0).is_string() && s->at(0).as_string() == "123");
    CHECK(s->at(1).is_string() && s->at(1).as_string() == "true");
    CHECK(s->at(2).as_string() == "01234");
    CHECK(s->at(3).as_string() == "hello world");
    CHECK(s->at(4).is_string() && s->at(4).as_string().empty());
    auto d = o->get("d").as_array();
    CHECK(d->at(0).as_string() == "2024-01-15" && d->at(1).as_string() == "2024-01-15T10:00:00Z");
    CHECK(o->get("none").as_array()->empty());

    ERR("v<int>:[\nabc\n]\n", 2, "'abc' is not a valid int");
    ERR("v<int>:[\n1\n1.5\n]\n", 3, "'1.5' is not a valid int");
    ERR("v<int>:[\n01\n]\n", 2, "not a valid int");
    ERR("v<int>:[\n\"1\"\n]\n", 2, "quoted value where <int> is expected");
    ERR("v<float>:[\nx\n]\n", 2, "not a valid float");
    ERR("v<bool>:[\nyes\n]\n", 2, "not a valid bool");
    ERR("v<int>:[\n99999999999999999999\n]\n", 2, "64 bits");
    ERR("v<int>:[\nk:1\n]\n", 2, "reserved character ':'");
    ERR("a:[\n1\n]\n", 1, "requires a type declaration");
    ERR("a<int>:[1\n]\n", 1, "expected ':['");
    ERR("a<int>:5\n", 1, "only arrays have a type declaration");
    ERR("a<int>:\n;\n", 1, "only arrays have a type declaration");
    ERR("a<integer>:[\n]\n", 1, "unknown type or undefined alias 'integer'");
    ERR("a<Int>:[\n]\n", 1, "unknown type");
    ERR("a<int:[\n]\n", 1, "alias name 'int' is a predefined type");
    ERR("a<>:[\n]\n", 1, "expected a type name");
    ERR("a<int\n", 1, "expected '>'");
}

static void test_compound_arrays() {
    auto o = OK("s<{ip<string>,port<int>,role<string>}>:[\n"
                "  192.168.1.10,5432,primary\n"
                "  192.168.1.11,5432,backup\n"
                "]\n");
    auto s = o->get("s").as_array();
    CHECK(s->size() == 2);
    auto r0 = s->at(0).as_object();
    CHECK(r0->get("ip").as_string() == "192.168.1.10");
    CHECK(r0->get("port").as_int() == 5432);
    CHECK(r0->get("role").as_string() == "primary");
    CHECK(s->at(1).as_object()->get("ip").as_string() == "192.168.1.11");
    CHECK(s->get_type()->is_compound() && s->get_type()->fields.size() == 3);

    // Quoted fields, embedded commas and quotes, null and empty-string fields.
    o = OK("b<{id<int>,title<string>,note<string>}>:[\n"
           "1,Dune,Frank Herbert\n"
           "2,\"Smith, John\",\"said \"\"hi\"\", left\"\n"
           "3,,\"\"\n"
           ",,\n"
           "]\n");
    auto b = o->get("b").as_array();
    CHECK(b->size() == 4);
    CHECK(b->at(0).as_object()->get("note").as_string() == "Frank Herbert");
    CHECK(b->at(1).as_object()->get("title").as_string() == "Smith, John");
    CHECK(b->at(1).as_object()->get("note").as_string() == "said \"hi\", left");
    CHECK(b->at(2).as_object()->get("title").is_null());
    CHECK(b->at(2).as_object()->contains("title"));
    CHECK(b->at(2).as_object()->get("note").is_string() && b->at(2).as_object()->get("note").as_string().empty());
    CHECK(b->at(3).as_object()->get("id").is_null());

    // Declared types govern: a <string> field keeps leading zeros, a number field rejects text.
    o = OK("z<{zip<string>,n<float>}>:[\n01234,7\n]\n");
    auto z = o->get("z").as_array()->at(0).as_object();
    CHECK(z->get("zip").is_string() && z->get("zip").as_string() == "01234");
    CHECK(z->get("n").is_float() && z->get("n").as_float() == 7.0);
    ERR("z<{n<int>}>:[\nabc\n]\n", 2, "'abc' is not a valid int");

    // Row length is checked; a bad row never swallows the next one.
    ERR("s<{a<int>,b<int>,c<int>}>:[\n1,2\n3,4,5\n]\n", 2, "row has 2 field(s), expected 3");
    ERR("s<{a<int>,b<int>}>:[\n1,2\n1,2,3,4\n]\n", 3, "row has more than 2 field(s)");
    ERR("s<{a<string>,b<int>}>:[\n\"x\"y,2\n]\n", 2, "expected ',' after the quoted value");
    ERR("s<{a<int>,b<string>}>:[\n1,\"x\"y\n]\n", 2, "unexpected text after the quoted value");
    ERR("s<{a<string>,b<int>}>:[\n\"x,2\n]\n", 2, "unterminated");
    ERR("s<{a<string>,b<int>}>:[\nx , 2\n]\n", 2, "whitespace");

    // Type syntax.
    ERR("s<{a<wibble>}>:[\n1\n]\n", 1, "field 'a' has unknown type 'wibble'");
    ERR("s<{a<int>,a<int>}>:[\n]\n", 1, "duplicate field 'a'");
    ERR("s<{}>:[\n]\n", 1, "expected a field name");
    ERR("s<{a<int>,}>:[\n]\n", 1, "expected a field name");
    ERR("s<{a<int>>:[\n]\n", 1, "expected '}'");
    ERR("s<{a}>:[\n]\n", 1, "expected '<' after the field name");
    ERR("s<{a<int>}:[\n]\n", 1, "expected '>'");
    ERR("s<{a<{b<int>}>}>:[\n]\n", 1, "expected a field type");
    CHECK(OK("one<{a<int>}>:[\n1\n2\n]\n")->get("one").as_array()->size() == 2);
}

static void test_aliases() {
    auto o = OK("books<Book:{id<int>,title<string>}>:[\n1,Dune\n]\n"
                "more<Book>:[\n2,Foundation\n]\n"
                "ports<Port:int>:[\n80\n]\n"
                "more_ports<Port>:[\n443\n]\n"
                "nested:\n  inner<Book>:[\n  3,Neuromancer\n  ]\n;\n");
    CHECK(o->get("more").as_array()->at(0).as_object()->get("title").as_string() == "Foundation");
    CHECK(o->get("more").as_array()->get_type()->alias == "Book");
    CHECK(o->get("more_ports").as_array()->at(0).as_int() == 443);
    CHECK(o->get("more_ports").as_array()->get_type()->alias == "Port");
    CHECK(o->get("nested").as_object()->get("inner").as_array()->size() == 1);

    ERR("a<Book>:[\n]\n", 1, "undefined alias 'Book'");
    ERR("a<int:{x<int>}>:[\n]\n", 1, "alias name 'int' is a predefined type");
    ERR("a<A:int>:[\n]\nb<B:A>:[\n]\n", 3, "alias 'B' must name a predefined or compound type");
    ERR("a<A:>:[\n]\n", 1, "expected a type after ':'");
    // Redefinition is allowed and applies from that line on.
    o = OK("a<T:int>:[\n1\n]\nb<T:string>:[\nx\n]\nc<T>:[\ny\n]\n");
    CHECK(o->get("c").as_array()->at(0).as_string() == "y");
}

static void test_encoding() {
    ERR("\xEF\xBB\xBF" "a:1\n", 1, "byte order mark");
    ERR("a:1\nb:\xFF\n", 2, "invalid UTF-8");
    ERR("a:\xC0\x80\n", 1, "invalid UTF-8");            // overlong
    ERR("a:\xED\xA0\x80\n", 1, "invalid UTF-8");        // surrogate
    ERR("a:\xF4\x90\x80\x80\n", 1, "invalid UTF-8");    // above U+10FFFF
    ERR("# comment \xC3\n", 1, "invalid UTF-8");
    ERR("a:x\ry\n", 1, "control character");            // lone CR is not a line ending
    CHECK(OK("a:\xF0\x9F\x98\x80\n")->get("a").as_string() == "\xF0\x9F\x98\x80");
}

static void test_streaming_and_files() {
    std::istringstream in("a:1\nv<int>:[\n1\n2\n]\n");
    auto r = Parser::parse_stream(in);
    CHECK(static_cast<bool>(r));
    CHECK(r.object->get("v").as_array()->size() == 2);

    std::istringstream bad("a:1\nb\n");
    r = Parser::parse_stream(bad);
    CHECK(!r && r.line == 2);

    r = Parser::parse_file("definitely/not/a/file.ljon");
    CHECK(!r && r.line == 0 && r.error.find("Failed to open") != std::string::npos);
}

static void roundtrip_at(int src_line, const std::string& text) {
    auto first = ok_at(src_line, text);
    std::string written;
    try {
        written = Writer::to_string(*first);
    } catch (const std::exception& e) {
        ++g_checks;
        ++g_failures;
        std::printf("FAIL line %d: writer threw: %s\n", src_line, e.what());
        return;
    }
    auto second = ok_at(src_line, written);
    ++g_checks;
    if (!(Value(first) == Value(second)) || Writer::to_string(*second) != written) {
        ++g_failures;
        std::printf("FAIL line %d: round trip differs:\n%s\n", src_line, written.c_str());
    }
}
#define ROUNDTRIP(text) roundtrip_at(__LINE__, text)

static void test_writer() {
    Object root;
    root.insert("name", Value("My App"));
    root.insert("count", Value(3));
    root.insert("ratio", Value(0.1));
    root.insert("whole", Value(2.0));
    root.insert("big", Value(1e22));
    root.insert("on", Value(true));
    root.insert("gone", Value());
    root.insert("looks_int", Value("42"));
    root.insert("looks_bool", Value("true"));
    root.insert("looks_float", Value("1.5"));
    root.insert("zip", Value("01234"));
    root.insert("empty", Value(""));
    root.insert("reserved", Value("a:b"));
    root.insert("spaced", Value(" x "));
    root.insert("multi", Value("l1\nl2\t\"q\"\\ \x01"));
    auto child = std::make_shared<Object>();
    child->insert("k", Value("v"));
    root.insert("child", Value(child));
    root.insert("hollow", Value(std::make_shared<Object>()));

    const std::string text = Writer::to_string(root);
    const std::string expected =
        "name:My App\n"
        "count:3\n"
        "ratio:0.1\n"
        "whole:2.0\n"
        "big:1e+22\n"
        "on:true\n"
        "looks_int:\"42\"\n"
        "looks_bool:\"true\"\n"
        "looks_float:\"1.5\"\n"
        "zip:01234\n"
        "empty:\"\"\n"
        "reserved:\"a:b\"\n"
        "spaced:\" x \"\n"
        "multi:\"l1\\nl2\\t\"\"q\"\"\\\\ \\u0001\"\n"
        "child:\n"
        "  k:v\n"
        ";\n"
        "hollow:\n"
        ";\n";
    CHECK(text == expected);
    if (text != expected) std::printf("got:\n%s\n", text.c_str());

    auto back = OK(text);
    root.erase("gone");   // absence is null
    CHECK(Value(back) == Value(std::make_shared<Object>(root)));
    CHECK(back->get("multi").as_string() == "l1\nl2\t\"q\"\\ \x01");
    CHECK(back->get("whole").is_float());

    // Arrays: declared types, aliases written once then referenced, inference.
    Object arrays;
    auto type = TypeDescriptor::compound({{"id", "int"}, {"name", "string"}}).with_alias("User");
    auto users = std::make_shared<Array>(type);
    auto u1 = std::make_shared<Object>();
    u1->insert("id", Value(1));
    u1->insert("name", Value("Smith, John"));
    users->push_back(Value(u1));
    auto u2 = std::make_shared<Object>();
    u2->insert("id", Value(2));   // name absent -> null field
    users->push_back(Value(u2));
    arrays.insert("users", Value(users));
    arrays.insert("more", Value(std::make_shared<Array>(type)));
    auto untyped = std::make_shared<Array>();
    untyped->push_back(Value(1));
    untyped->push_back(Value(2.5));
    arrays.insert("mixed_numbers", Value(untyped));
    auto rows = std::make_shared<Array>();
    auto r1 = std::make_shared<Object>();
    r1->insert("a", Value("x"));
    auto r2 = std::make_shared<Object>();
    r2->insert("a", Value("]"));
    r2->insert("b", Value(true));
    rows->push_back(Value(r1));
    rows->push_back(Value(r2));
    arrays.insert("rows", Value(rows));
    arrays.insert("nothing", Value(std::make_shared<Array>()));

    WriteOptions flat;
    flat.indent = 0;
    const std::string atext = Writer::to_string(arrays, flat);
    const std::string aexpected =
        "users<User:{id<int>,name<string>}>:[\n"
        "1,\"Smith, John\"\n"
        "2,\n"
        "]\n"
        "more<User>:[\n"
        "]\n"
        "mixed_numbers<float>:[\n"
        "1\n"
        "2.5\n"
        "]\n"
        "rows<{a<string>,b<bool>}>:[\n"
        "x,\n"
        "\"]\",true\n"
        "]\n"
        "nothing<string>:[\n"
        "]\n";
    CHECK(atext == aexpected);
    if (atext != aexpected) std::printf("got:\n%s\n", atext.c_str());
    auto aback = OK(atext);
    CHECK(aback->get("users").as_array()->at(1).as_object()->get("name").is_null());
    CHECK(aback->get("mixed_numbers").as_array()->at(0).is_float());

    // Data LJON cannot represent is refused, not written wrongly.
    auto throws = [](const Object& o) {
        try {
            Writer::to_string(o);
        } catch (const std::runtime_error&) {
            return true;
        }
        return false;
    };
    Object bad;
    bad.insert("not a key", Value(1));
    CHECK(throws(bad));
    bad = Object();
    bad.insert("f", Value(std::numeric_limits<double>::infinity()));
    CHECK(throws(bad));
    bad = Object();
    bad.insert("f", Value(std::numeric_limits<double>::quiet_NaN()));
    CHECK(throws(bad));
    bad = Object();
    bad.insert("s", Value("\xFF"));
    CHECK(throws(bad));
    bad = Object();
    auto with_null = std::make_shared<Array>(TypeDescriptor::predefined("int"));
    with_null->push_back(Value());
    bad.insert("a", Value(with_null));
    CHECK(throws(bad));
    bad = Object();
    auto wrong = std::make_shared<Array>(TypeDescriptor::predefined("int"));
    wrong->push_back(Value("x"));
    bad.insert("a", Value(wrong));
    CHECK(throws(bad));
    bad = Object();
    auto mixed = std::make_shared<Array>();
    mixed->push_back(Value(1));
    mixed->push_back(Value("x"));
    bad.insert("a", Value(mixed));
    CHECK(throws(bad));
    bad = Object();
    auto nested = std::make_shared<Array>();
    nested->push_back(Value(std::make_shared<Array>()));
    bad.insert("a", Value(nested));
    CHECK(throws(bad));
    bad = Object();
    auto extra = std::make_shared<Array>(TypeDescriptor::compound({{"id", "int"}}));
    auto row = std::make_shared<Object>();
    row->insert("other", Value(1));
    extra->push_back(Value(row));
    bad.insert("a", Value(extra));
    CHECK(throws(bad));
    bad = Object();
    auto cyc = std::make_shared<Object>();
    cyc->insert("self", Value(cyc));
    bad.insert("c", Value(cyc));
    CHECK(throws(bad));
    cyc->erase("self");   // break the cycle so it is freed
}

static void test_roundtrips() {
    ROUNDTRIP("");
    ROUNDTRIP("a:1\nb:x y\nc:\"\"\nd:\" \"\ne:1.5\nf:true\ng:\"1\"\nh:1e300\ni:-0.000001\n");
    ROUNDTRIP("a:\n b:\n  c:\n  ;\n ;\n;\nk:1\nk:2\n");
    ROUNDTRIP("v<int>:[\n]\nw<ISODATE>:[\n2024-01-15\n\"10:00:00\"\n]\n");
    ROUNDTRIP("b<B:{id<int>,t<string>,ok<bool>,x<float>}>:[\n1,\"a,b\",true,1.5\n,,,\n2,\"\",false,3\n]\nc<B>:[\n]\n");
    ROUNDTRIP("a<T:int>:[\n1\n]\nb<T:string>:[\nx\n]\nc<T>:[\ny\n]\n");
    ROUNDTRIP("s:\"tab\\there \\u0007 \\\\ \"\"q\"\" \\n\"\n");
}

// Deterministic pseudo-random mutations: the parser must never crash, and
// whatever it accepts must survive a write/re-read unchanged.
static void test_mutations(const std::string& seed_text) {
    uint64_t state = 0x9E3779B97F4A7C15ull;
    auto next = [&]() {
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        return state;
    };
    const std::string alphabet = ":;[]<>#,\"\\{}\n\r\t -.0123456789abtruefalsintgISODATE\xC3\xA9\xFF";
    int accepted = 0;
    for (int iter = 0; iter < 20000; iter++) {
        std::string text = seed_text;
        int edits = 1 + static_cast<int>(next() % 4);
        for (int e = 0; e < edits && !text.empty(); e++) {
            size_t pos = static_cast<size_t>(next() % text.size());
            switch (next() % 3) {
                case 0: text[pos] = alphabet[static_cast<size_t>(next() % alphabet.size())]; break;
                case 1: text.erase(pos, 1 + static_cast<size_t>(next() % 3)); break;
                default: text.insert(pos, 1, alphabet[static_cast<size_t>(next() % alphabet.size())]); break;
            }
        }
        auto r = Parser::parse_string(text);
        if (!r) {
            CHECK(!r.error.empty());
            continue;
        }
        ++accepted;
        std::string written = Writer::to_string(*r.object);
        auto again = Parser::parse_string(written);
        CHECK(static_cast<bool>(again));
        if (again) CHECK(Value(r.object) == Value(again.object));
    }
    CHECK(accepted > 0);
}

static void test_example_file(const std::string& path) {
    auto r = Parser::parse_file(path);
    CHECK(static_cast<bool>(r));
    if (!r) {
        std::printf("example: %s\n", r.error.c_str());
        return;
    }
    auto o = r.object;
    CHECK(o->get("title").as_string() == "LJON Example Configuration");
    CHECK(o->get("database").as_object()->get("port").as_int() == 5432);
    CHECK(o->get("monitoring").as_object()->get("alerts").as_object()->get("email").as_string() ==
          "admin@example.com");
    auto servers = o->get("servers").as_array();
    CHECK(servers->size() == 3);
    CHECK(servers->at(0).as_object()->get("ip").as_string() == "192.168.1.10");
    CHECK(servers->at(0).as_object()->get("port").as_int() == 5432);
    CHECK(servers->at(2).as_object()->get("role").as_string() == "readonly");
    CHECK(o->get("moreservers").as_array()->get_type()->alias == "Server");
    CHECK(o->get("strings").as_object()->get("escaped_quote").as_string() == "He said \"hello\"");

    std::ifstream in(path, std::ios::binary);
    std::stringstream buffer;
    buffer << in.rdbuf();
    ROUNDTRIP(buffer.str());
    test_mutations(buffer.str());
}

int main(int argc, char** argv) {
    using Test = void (*)();
    const std::pair<const char*, Test> tests[] = {
        {"test_object_entries", test_object_entries},
        {"test_inference", test_inference},
        {"test_quoting", test_quoting},
        {"test_reserved_and_whitespace", test_reserved_and_whitespace},
        {"test_keys", test_keys},
        {"test_duplicate_keys_and_order", test_duplicate_keys_and_order},
        {"test_blocks_and_indentation", test_blocks_and_indentation},
        {"test_comments", test_comments},
        {"test_basic_arrays", test_basic_arrays},
        {"test_compound_arrays", test_compound_arrays},
        {"test_aliases", test_aliases},
        {"test_encoding", test_encoding},
        {"test_streaming_and_files", test_streaming_and_files},
        {"test_writer", test_writer},
        {"test_roundtrips", test_roundtrips},
    };
    for (const auto& [name, test] : tests) {
        try {
            test();
        } catch (const std::exception& e) {
            ++g_failures;
            std::printf("FAIL %s threw: %s\n", name, e.what());
        }
    }
    if (argc > 1) {
        try {
            test_example_file(argv[1]);
        } catch (const std::exception& e) {
            ++g_failures;
            std::printf("FAIL test_example_file threw: %s\n", e.what());
        }
    } else {
        std::printf("note: no example file given, skipping the example and mutation tests\n");
    }

    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
