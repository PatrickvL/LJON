// Examples of the LJON C++ API: reading, the event reader, writing, the
// streaming writer and the formatter. Run it from the repository root, or
// pass the path of example.ljon.

#include "ljon_parser.h"

#include <iostream>
#include <sstream>

// 1. Read a file into a tree and look values up.
static int read_tree(const std::string& path) {
    std::cout << "== Reading " << path << " ==\n";
    auto result = ljon::Parser::parse_file(path);
    if (!result) {
        std::cerr << result.error << "\n";
        return 1;
    }
    const ljon::Object& config = *result.object;
    std::cout << "title: " << config.get("title").as_string() << "\n";
    std::cout << "port: " << config.get("database").as_object()->get("port").as_int() << "\n";
    std::cout << "retries (absent, default): " << config.get("retries").value_or<int64_t>(3) << "\n";

    // A compound array: each row is an object; the declared type comes along.
    auto books = config.get("books").as_array();
    std::cout << "books has " << books->get_type()->fields.size() << " fields per row\n";
    for (const ljon::Value& row : *books) {
        const ljon::Value& author = row.as_object()->get("author");
        std::cout << "  " << row.as_object()->get("title").as_string() << " by "
                  << (author.is_null() ? "(unknown)" : author.as_string()) << "\n";
    }
    return 0;
}

// 2. Read with events: nothing is kept, so a document of any size fits.
struct RowCounter : ljon::Handler {
    size_t entries = 0, objects = 0, arrays = 0, elements = 0;
    void entry(const std::string&, const ljon::Value&) override { ++entries; }
    void begin_object(const std::string*) override { ++objects; }
    void end_object() override {}
    void begin_array(const std::string*, const ljon::TypeDescriptor&) override { ++arrays; }
    void element(const ljon::Value&) override { ++elements; }
    void end_array() override {}
    void root_scalar(const ljon::Value&) override {}
};

static int read_events(const std::string& path) {
    std::cout << "\n== Event reader ==\n";
    std::ifstream in(path, std::ios::binary);
    RowCounter counter;
    auto result = ljon::Parser::parse_events(in, counter);
    if (!result) {
        std::cerr << result.error << "\n";
        return 1;
    }
    std::cout << counter.entries << " entries, " << counter.objects << " objects, " << counter.arrays
              << " arrays, " << counter.elements << " elements and rows\n";
    return 0;
}

// 3. Build a tree and write it. Arrays without a declared type get one inferred.
static void write_tree() {
    std::cout << "\n== Writer ==\n";
    ljon::Object config;
    config.insert("name", ljon::Value("My App"));
    config.insert("port", ljon::Value(8080));
    config.insert("owner", ljon::Value(nullptr));

    auto users = std::make_shared<ljon::Array>();
    for (int id = 1; id <= 2; id++) {
        auto user = std::make_shared<ljon::Object>();
        user->insert("id", ljon::Value(id));
        user->insert("name", ljon::Value(id == 1 ? "Ada" : "Smith, John"));
        users->push_back(ljon::Value(user));
    }
    config.insert("users", ljon::Value(users));
    std::cout << ljon::Writer::to_string(config);
}

// 4. Write a document piece by piece, with declared types and constraints.
static void write_stream() {
    std::cout << "\n== Streaming writer ==\n";
    ljon::WriteOptions options;
    options.counts = true;   // closers carry the element count: ]N
    ljon::StreamWriter w(std::cout, options);

    ljon::TypeDescriptor level = ljon::TypeDescriptor::predefined("string");
    level.members = {"info", "warn", "error"};
    const auto row = ljon::TypeDescriptor::compound(
        {{"ts", "ISODATE"}, {"level", level}, {"ms", ljon::TypeDescriptor::predefined("int", true)}}).with_alias("Log");

    w.entry("source", ljon::Value("api"));
    w.begin_array("log", row);
    for (int i = 0; i < 3; i++) {
        ljon::Object r;
        r.insert("ts", ljon::Value("2026-12-06T12:00:0" + std::to_string(i) + "Z"));
        r.insert("level", ljon::Value(i == 2 ? "error" : "info"));
        r.insert("ms", i == 2 ? ljon::Value(nullptr) : ljon::Value(10 * (i + 1)));
        w.element(ljon::Value(std::make_shared<ljon::Object>(r)));   // checked against the type
    }
    w.end_array();
    w.finish();
}

// 5. Tidy a hand-written document: comments stay, whitespace is normalised.
static void tidy() {
    std::cout << "\n== Formatter ==\n";
    const char* messy = "# settings\n"
                        "name :  demo\n"
                        "db :\n"
                        "host: localhost   \n"
                        ";\n"
                        "ports < int > : [\n"
                        "80\n"
                        "    443\n"
                        "]\n";
    try {
        std::cout << ljon::format(messy);
    } catch (const ljon::ParseError& e) {
        std::cerr << "line " << e.line << ": " << e.what() << "\n";
    }
}

int main(int argc, char** argv) {
    const std::string path = argc > 1 ? argv[1] : "example.ljon";
    if (int rc = read_tree(path)) return rc;
    if (int rc = read_events(path)) return rc;
    write_tree();
    write_stream();
    tidy();
    return 0;
}
