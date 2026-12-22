#include <catch2/catch_test_macros.hpp>
#include "chomsky3/chomsky3.h"

#include <memory>

TEST_CASE("Basic parsing", "[parser][parse]") {
    using Parser = std::unique_ptr<chomsky3_parser, decltype(&chomsky3_parser_free)>;
    Parser parser(chomsky3_parser_new("^test$", nullptr), chomsky3_parser_free);
    REQUIRE(parser);

    SECTION("Valid input succeeds") {
        CHECK(chomsky3_parse(parser.get(), "test", 4) == 0);
    }

    SECTION("Invalid input fails") {
        CHECK(chomsky3_parse(parser.get(), "invalid", 7) != 0);
        REQUIRE(chomsky3_error_message(parser.get()));
        CHECK(*chomsky3_error_message(parser.get()) != '\0');
        CHECK(chomsky3_parse(parser.get(), "test", 4) == 0);
        REQUIRE(chomsky3_error_message(parser.get()));
        CHECK(*chomsky3_error_message(parser.get()) == '\0');
    }

    SECTION("Empty input") {
        CHECK(chomsky3_parse(parser.get(), "", 0) != 0);
        Parser empty(chomsky3_parser_new("^$", nullptr), chomsky3_parser_free);
        REQUIRE(empty);
        CHECK(chomsky3_parse(empty.get(), "", 0) == 0);
    }

    SECTION("Null-terminated vs length-based") {
        const char input[] = "test\0hidden";
        CHECK(chomsky3_parse(parser.get(), input, 4) == 0);
        CHECK(chomsky3_parse(parser.get(), input, sizeof(input) - 1) != 0);
    }
}
