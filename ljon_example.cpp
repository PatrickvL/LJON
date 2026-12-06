// Example usage of the LJON parser library
// Demonstrates parsing, value access, and construction

#include "ljon_parser.h"
#include <iostream>
#include <iomanip>

// Example 1: Basic file parsing
void example_basic_parsing() {
    std::cout << "\n=== Example 1: Basic File Parsing ===\n";
    
    try {
        auto result = ljon::Parser::parse_file("example.ljon");
        
        if (!result) {
            std::cerr << "Parse error: " << result.error << "\n";
            return;
        }
        
        auto config = result.object;
        
        // Access simple values
        if (config->contains("title")) {
            std::cout << "Title: " << config->get("title").as_string() << "\n";
        }
        
        // Access nested object
        if (config->contains("database")) {
            auto db = config->get("database").as_object();
            std::cout << "Database:\n";
            std::cout << "  Server: " << db->get("server").as_string() << "\n";
            std::cout << "  Port: " << db->get("port").as_int() << "\n";
            std::cout << "  Enabled: " << std::boolalpha << db->get("enabled").as_bool() << "\n";
        }
        
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
    }
}

// Example 2: Safe value access with defaults
void example_safe_access() {
    std::cout << "\n=== Example 2: Safe Value Access ===\n";
    
    try {
        auto result = ljon::Parser::parse_file("example.ljon");
        if (!result) {
            std::cerr << "Parse error: " << result.error << "\n";
            return;
        }
        
        auto config = result.object;
        
        // Using value_or for safe access with defaults
        std::string title = config->get("title").value_or<std::string>("Untitled");
        
        std::cout << "Title: " << title << "\n";
        
        // Access non-existent key safely
        std::string missing = config->get("nonexistent").value_or<std::string>("default_value");
        std::cout << "Missing key: " << missing << "\n";
        
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
    }
}

// Example 3: Working with arrays
void example_arrays() {
    std::cout << "\n=== Example 3: Array Processing ===\n";
    
    try {
        auto result = ljon::Parser::parse_file("example.ljon");
        if (!result) {
            std::cerr << "Parse error: " << result.error << "\n";
            return;
        }
        
        auto config = result.object;
        
        // Access basic array
        if (config->contains("values")) {
            auto values = config->get("values").as_array();
            std::cout << "Number of values: " << values->size() << "\n";
            
            for (size_t i = 0; i < values->size(); i++) {
                std::cout << "  Value " << (i + 1) << ": " << values->at(i).as_int() << "\n";
            }
        }
        
        // Access compound array
        if (config->contains("books")) {
            auto books = config->get("books").as_array();
            std::cout << "\nNumber of books: " << books->size() << "\n";
            
            for (size_t i = 0; i < books->size(); i++) {
                auto book = books->at(i).as_object();
                std::cout << "Book " << (i + 1) << ":\n";
                std::cout << "  ID: " << book->get("id").as_int() << "\n";
                std::cout << "  Title: " << book->get("title").as_string() << "\n";
                std::cout << "  Author: " << book->get("author").as_string() << "\n";
            }
        }
        
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
    }
}

// Example 4: Programmatic construction
void example_construction() {
    std::cout << "\n=== Example 4: Programmatic Construction ===\n";
    
    // Create a new object
    auto config = std::make_shared<ljon::Object>();
    
    // Add simple values
    config->insert("app_name", ljon::Value("MyApp"));
    config->insert("version", ljon::Value(2));
    config->insert("debug", ljon::Value(true));
    
    // Create nested object
    auto database = std::make_shared<ljon::Object>();
    database->insert("server", ljon::Value("localhost"));
    database->insert("port", ljon::Value(5432));
    database->insert("username", ljon::Value("admin"));
    config->insert("database", ljon::Value(database));
    
    // Create typed array
    ljon::TypeDescriptor int_type = ljon::TypeDescriptor::predefined("int");
    auto numbers = std::make_shared<ljon::Array>(int_type);
    numbers->push_back(ljon::Value(10));
    numbers->push_back(ljon::Value(20));
    numbers->push_back(ljon::Value(30));
    config->insert("numbers", ljon::Value(numbers));
    
    // Create compound array
    ljon::TypeDescriptor::Field id_field{"id", "int"};
    ljon::TypeDescriptor::Field name_field{"name", "string"};
    ljon::TypeDescriptor compound_type = ljon::TypeDescriptor::compound({id_field, name_field});
    auto users = std::make_shared<ljon::Array>(compound_type);
    
    auto user1 = std::make_shared<ljon::Object>();
    user1->insert("id", ljon::Value(1));
    user1->insert("name", ljon::Value("Alice"));
    users->push_back(ljon::Value(user1));
    
    auto user2 = std::make_shared<ljon::Object>();
    user2->insert("id", ljon::Value(2));
    user2->insert("name", ljon::Value("Bob"));
    users->push_back(ljon::Value(user2));
    
    config->insert("users", ljon::Value(users));
    
    // Display constructed data
    std::cout << "App: " << config->get("app_name").as_string() << "\n";
    std::cout << "Version: " << config->get("version").as_int() << "\n";
    std::cout << "Debug: " << std::boolalpha << config->get("debug").as_bool() << "\n";
    std::cout << "Database server: " << config->get("database").as_object()->get("server").as_string() << "\n";
    std::cout << "Numbers configured: " << config->get("numbers").as_array()->size() << "\n";
    std::cout << "Users configured: " << config->get("users").as_array()->size() << "\n";
}

// Example 5: Parsing from string
void example_parse_string() {
    std::cout << "\n=== Example 5: Parse from String ===\n";
    
    std::string ljon_content = R"(
title:Simple Config
version:1

database:
  host:localhost
  port:3306
;

values<int>:[
  1
  2
  3
]
)";
    
    auto result = ljon::Parser::parse_string(ljon_content);
    
    if (!result) {
        std::cerr << "Parse error: " << result.error << "\n";
        return;
    }
    
    auto config = result.object;
    std::cout << "Title: " << config->get("title").as_string() << "\n";
    std::cout << "Version: " << config->get("version").as_int() << "\n";
    
    auto db = config->get("database").as_object();
    std::cout << "Database host: " << db->get("host").as_string() << "\n";
    std::cout << "Database port: " << db->get("port").as_int() << "\n";
    
    auto values = config->get("values").as_array();
    std::cout << "Values (" << values->size() << "):\n";
    for (size_t i = 0; i < values->size(); i++) {
        std::cout << "  - " << values->at(i).as_int() << "\n";
    }
}

// Example 6: Demonstrating explicit closures
void example_explicit_closures() {
    std::cout << "\n=== Example 6: Explicit Closures ===\n";
    
    std::string ljon_content = R"(
config:
  setting1:value1
  nested:
    deep:value
  ;
  setting2:value2
;
)";
    
    auto result = ljon::Parser::parse_string(ljon_content);
    
    if (!result) {
        std::cerr << "Parse error: " << result.error << "\n";
        return;
    }
    
    auto root = result.object;
    auto config = root->get("config").as_object();
    std::cout << "Setting1: " << config->get("setting1").as_string() << "\n";
    std::cout << "Setting2: " << config->get("setting2").as_string() << "\n";
    
    auto nested = config->get("nested").as_object();
    std::cout << "Deep: " << nested->get("deep").as_string() << "\n";
}

// Example 7: Reserved character handling
void example_reserved_chars() {
    std::cout << "\n=== Example 7: Reserved Character Handling ===\n";
    
    std::string ljon_content = R"(
simple:no_quotes_needed
with_space:"needs quotes"
with_colon:"key:value"
escaped_quote:"He said ""hello"""
)";
    
    auto result = ljon::Parser::parse_string(ljon_content);
    
    if (!result) {
        std::cerr << "Parse error: " << result.error << "\n";
        return;
    }
    
    auto root = result.object;
    std::cout << "Simple: " << root->get("simple").as_string() << "\n";
    std::cout << "With space: " << root->get("with_space").as_string() << "\n";
    std::cout << "With colon: " << root->get("with_colon").as_string() << "\n";
    std::cout << "Escaped quote: " << root->get("escaped_quote").as_string() << "\n";
}

// Example 8: Writing LJON
void example_writing() {
    std::cout << "\n=== Example 8: Writing LJON ===\n";

    ljon::Object config;
    config.insert("name", ljon::Value("My App"));
    config.insert("port", ljon::Value(8080));

    // An alias is written out on first use and referenced afterwards
    ljon::TypeDescriptor user_type =
        ljon::TypeDescriptor::compound({{"id", "int"}, {"name", "string"}}).with_alias("User");
    auto users = std::make_shared<ljon::Array>(user_type);
    auto user = std::make_shared<ljon::Object>();
    user->insert("id", ljon::Value(1));
    user->insert("name", ljon::Value("Smith, John"));
    users->push_back(ljon::Value(user));
    config.insert("users", ljon::Value(users));
    config.insert("more_users", ljon::Value(std::make_shared<ljon::Array>(user_type)));

    try {
        std::cout << ljon::Writer::to_string(config);
    } catch (const std::exception& e) {
        std::cerr << "Write error: " << e.what() << "\n";
    }
}

int main() {
    std::cout << "LJON Parser Examples\n";
    std::cout << "====================\n";
    
    example_basic_parsing();
    example_safe_access();
    example_arrays();
    example_construction();
    example_parse_string();
    example_explicit_closures();
    example_reserved_chars();
    example_writing();
    
    return 0;
}
