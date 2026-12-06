// ljon - command-line tool for LJON documents.
//
//   ljon check     [FILE]                   validate; exit 1 with a message if invalid
//   ljon fmt       [FILE] [--write]         re-indent and tidy whitespace, keeping comments
//   ljon to-json   [FILE] [--compact]       LJON -> JSON
//   ljon from-json [FILE] [--untyped] [--counts]            JSON -> canonical LJON
//   ljon from-csv  [FILE] [--key NAME] [--untyped] [--counts]   CSV with a header row -> LJON
//
// FILE defaults to standard input ("-").

#include "json.h"

#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

static std::string read_all(const std::string& path) {
    std::ostringstream buffer;
    if (path == "-") {
        buffer << std::cin.rdbuf();
    } else {
        std::ifstream in(path, std::ios::binary);
        if (!in) throw std::runtime_error("cannot open " + path);
        buffer << in.rdbuf();
    }
    return buffer.str();
}

// RFC 4180 style CSV: quoted fields with "" escapes, CRLF or LF records.
static std::vector<std::vector<std::string>> read_csv(const std::string& text) {
    std::vector<std::vector<std::string>> records;
    std::vector<std::string> record;
    std::string field;
    bool quoted = false, any = false;
    for (size_t i = 0; i < text.size(); i++) {
        char c = text[i];
        if (quoted) {
            if (c == '"' && i + 1 < text.size() && text[i + 1] == '"') { field += '"'; ++i; }
            else if (c == '"') quoted = false;
            else field += c;
            continue;
        }
        if (c == '"' && field.empty()) { quoted = true; any = true; }
        else if (c == ',') { record.push_back(field); field.clear(); any = true; }
        else if (c == '\n' || c == '\r') {
            if (c == '\r' && i + 1 < text.size() && text[i + 1] == '\n') ++i;
            if (any || !field.empty()) {
                record.push_back(field);
                records.push_back(record);
            }
            record.clear();
            field.clear();
            any = false;
        } else {
            field += c;
        }
    }
    if (quoted) throw std::runtime_error("CSV: unterminated quoted field");
    if (any || !field.empty()) {
        record.push_back(field);
        records.push_back(record);
    }
    return records;
}

// A CSV cell typed like an LJON entry value; an empty cell is null.
static ljon::Value csv_value(const std::string& cell) {
    using namespace ljon::detail;
    if (cell.empty()) return ljon::Value();
    if (cell == "true") return ljon::Value(true);
    if (cell == "false") return ljon::Value(false);
    int64_t i = 0;
    if (match_int(cell) && parse_int64(cell, i)) return ljon::Value(i);
    double d = 0;
    if (match_float(cell) && parse_double(cell, d)) return ljon::Value(d);
    return ljon::Value(cell);
}

static int usage() {
    std::cerr << "usage: ljon check|fmt|to-json|from-json|from-csv [FILE] [options]\n"
                 "  fmt        --write            rewrite FILE in place\n"
                 "  to-json    --compact          no indentation\n"
                 "  from-json  --untyped --counts\n"
                 "  from-csv   --key NAME --untyped --counts\n";
    return 2;
}

int main(int argc, char** argv) {
    if (argc < 2) return usage();
    const std::string command = argv[1];
    std::string file = "-", key = "rows";
    bool write = false, compact = false;
    ljon::WriteOptions options;
    for (int i = 2; i < argc; i++) {
        const std::string arg = argv[i];
        if (arg == "--write") write = true;
        else if (arg == "--compact") compact = true;
        else if (arg == "--untyped") options.typed = false;
        else if (arg == "--counts") options.counts = true;
        else if (arg == "--key" && i + 1 < argc) key = argv[++i];
        else if (arg.size() > 1 && arg[0] == '-') return usage();
        else file = arg;
    }

    try {
        const std::string text = read_all(file);
        if (command == "check") {
            auto result = ljon::Parser::parse_string(text);
            if (!result) {
                std::cerr << file << ": " << result.error << "\n";
                return 1;
            }
        } else if (command == "fmt") {
            std::string formatted = ljon::format(text);
            if (write && file != "-") {
                std::ofstream out(file, std::ios::binary);
                out << formatted;
            } else {
                std::cout << formatted;
            }
        } else if (command == "to-json") {
            auto result = ljon::Parser::parse_string(text);
            if (!result) {
                std::cerr << file << ": " << result.error << "\n";
                return 1;
            }
            std::cout << ljon_json::dump(result.value, compact ? -1 : 2) << "\n";
        } else if (command == "from-json") {
            std::cout << ljon::Writer::to_string(ljon_json::parse(text), options);
        } else if (command == "from-csv") {
            auto records = read_csv(text);
            if (records.empty()) throw std::runtime_error("CSV: no header row");
            auto rows = std::make_shared<ljon::Array>();
            for (size_t r = 1; r < records.size(); r++) {
                if (records[r].size() != records[0].size()) {
                    throw std::runtime_error("CSV: record " + std::to_string(r + 1) + " has " +
                                             std::to_string(records[r].size()) + " fields, the header has " +
                                             std::to_string(records[0].size()));
                }
                auto row = std::make_shared<ljon::Object>();
                for (size_t c = 0; c < records[0].size(); c++) row->append(records[0][c], csv_value(records[r][c]));
                rows->push_back(ljon::Value(row));
            }
            ljon::Object root;
            root.insert(key, ljon::Value(rows));
            std::cout << ljon::Writer::to_string(root, options);
        } else {
            return usage();
        }
    } catch (const ljon::ParseError& e) {
        std::cerr << file << ": " << (e.line ? "line " + std::to_string(e.line) + ": " : "") << e.what() << "\n";
        return 1;
    } catch (const std::exception& e) {
        std::cerr << file << ": " << e.what() << "\n";
        return 1;
    }
    return 0;
}
