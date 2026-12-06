// JSON (stdin) -> TOON (stdout), for the token benchmark only.
// Builds against toonplusplus (https://github.com/PatrickvL/toonplusplus):
//   c++ -std=c++17 -I <toonplusplus> -I <toonplusplus>/tests -o json_to_toon bench/json_to_toon.cpp
// It decodes its own output and fails if that is not the input again.

#include "json.h"

#include <iostream>
#include <sstream>

int main() {
    std::ostringstream buffer;
    buffer << std::cin.rdbuf();
    try {
        const toon::Value value = testjson::parse(buffer.str());
        const std::string text = toon::encode(value);
        if (testjson::dump(toon::decode(text)) != testjson::dump(value)) {
            std::cerr << "json_to_toon: the TOON text does not decode to the input\n";
            return 1;
        }
        std::cout << text << "\n";
    } catch (const std::exception& e) {
        std::cerr << "json_to_toon: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
