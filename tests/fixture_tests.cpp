// Runs the language-neutral conformance fixtures (tests/fixtures/*.json)
// against the C++ reference implementation.
//
//   fixture_tests <fixtures-directory>

#include "../tools/json.h"

#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

static std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open " + path);
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

static int failures = 0;

static void fail(const std::string& file, size_t index, const std::string& name, const std::string& what) {
    ++failures;
    std::cerr << "FAIL " << file << "[" << index << "] " << name << ": " << what << "\n";
}

static size_t run_decode(const std::string& dir) {
    const ljon::Value doc = ljon_json::parse(read_file(dir + "/decode.json"));
    const auto& tests = *doc.as_object()->get("tests").as_array();
    size_t index = 0;
    for (const auto& test : tests) {
        const auto& t = *test.as_object();
        const std::string name = t.get("name").as_string();
        const auto result = ljon::Parser::parse_string(t.get("input").as_string());
        if (t.contains("error")) {
            if (result) {
                fail("decode", index, name, "accepted, expected an error");
            } else if (t.contains("line") && static_cast<int64_t>(result.line) != t.get("line").as_int()) {
                fail("decode", index, name, "error on line " + std::to_string(result.line) + ", expected line " +
                                                std::to_string(t.get("line").as_int()) + " (" + result.error + ")");
            }
        } else if (!result) {
            fail("decode", index, name, "rejected: " + result.error);
        } else {
            // dump() writes floats with a fraction or an exponent, so the
            // text comparison also checks int against float.
            const std::string got = ljon_json::dump(ljon_json::normalize(result.value));
            const std::string want = ljon_json::dump(t.get("expected"));
            if (got != want) fail("decode", index, name, "got " + got + ", expected " + want);
        }
        ++index;
    }
    return index;
}

static size_t run_encode(const std::string& dir) {
    const ljon::Value doc = ljon_json::parse(read_file(dir + "/encode.json"));
    const auto& tests = *doc.as_object()->get("tests").as_array();
    size_t index = 0;
    for (const auto& test : tests) {
        const auto& t = *test.as_object();
        const std::string name = t.get("name").as_string();
        ljon::WriteOptions options;
        if (t.contains("options")) {
            const auto& o = *t.get("options").as_object();
            if (o.contains("untyped")) options.typed = !o.get("untyped").as_bool();
            if (o.contains("counts")) options.counts = o.get("counts").as_bool();
        }
        try {
            const std::string got = ljon::Writer::to_string(t.get("input"), options);
            const std::string& want = t.get("expected").as_string();
            if (got != want) {
                fail("encode", index, name, "got\n" + got + "expected\n" + want);
            } else {
                // The canonical text must read back as the same data.
                const auto back = ljon::Parser::parse_string(got);
                if (!back) {
                    fail("encode", index, name, "canonical text rejected: " + back.error);
                } else if (!t.contains("lossy") &&
                           ljon_json::dump(ljon_json::normalize(back.value)) != ljon_json::dump(t.get("input"))) {
                    fail("encode", index, name, "does not read back as the input");
                }
            }
        } catch (const std::exception& e) {
            fail("encode", index, name, std::string("threw: ") + e.what());
        }
        ++index;
    }
    return index;
}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: fixture_tests <fixtures-directory>\n";
        return 2;
    }
    try {
        const size_t decoded = run_decode(argv[1]);
        const size_t encoded = run_encode(argv[1]);
        std::cout << decoded << " decode and " << encoded << " encode fixtures, " << failures << " failed\n";
    } catch (const std::exception& e) {
        std::cerr << "fixture_tests: " << e.what() << "\n";
        return 2;
    }
    return failures ? 1 : 0;
}
