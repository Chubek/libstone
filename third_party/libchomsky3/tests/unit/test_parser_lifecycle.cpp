#include <catch2/catch_test_macros.hpp>
#include "chomsky3/chomsky3.h"

#include <memory>

TEST_CASE("Parser lifecycle", "[parser][core]") {
    using Parser = std::unique_ptr<chomsky3_parser, decltype(&chomsky3_parser_free)>;

    SECTION("Create and destroy parser") {
        Parser parser(chomsky3_parser_new("^first$", nullptr), chomsky3_parser_free);
        REQUIRE(parser);
        CHECK(chomsky3_parse(parser.get(), "first", 5) == 0);
    }

    SECTION("Invalid arguments and patterns cannot create parsers") {
        CHECK(chomsky3_parser_new(nullptr, nullptr) == nullptr);
        CHECK(chomsky3_parser_new("[", nullptr) == nullptr);
    }

    SECTION("Multiple parser instances keep their patterns and errors separate") {
        Parser first(chomsky3_parser_new("^first$", nullptr), chomsky3_parser_free);
        Parser second(chomsky3_parser_new("^second$", nullptr), chomsky3_parser_free);
        REQUIRE(first);
        REQUIRE(second);
        CHECK(first.get() != second.get());
        CHECK(chomsky3_parse(first.get(), "second", 6) != 0);
        CHECK(chomsky3_parse(second.get(), "second", 6) == 0);
        REQUIRE(chomsky3_error_message(first.get()));
        CHECK(*chomsky3_error_message(first.get()) != '\0');
        CHECK(chomsky3_parse(first.get(), "first", 5) == 0);
    }
}
