#include <catch2/catch_test_macros.hpp>
#include "chomsky3/chomsky3.h"

#include <memory>
#include <string_view>

TEST_CASE("Unicode character handling", "[unicode]") {
    SECTION("Names and code points round-trip through the public API") {
        const uint32_t codepoints[] = {0x0041, 0x00e9, 0x0301, 0x1f600};
        const char *const names[] = {"LATIN CAPITAL LETTER A", "LATIN SMALL LETTER E WITH ACUTE",
                                     "COMBINING ACUTE ACCENT", "GRINNING FACE"};
        for (size_t i = 0; i < sizeof(codepoints) / sizeof(*codepoints); ++i) {
            CAPTURE(codepoints[i]);
            const char *name = chomsky3_unicode_name(codepoints[i]);
            REQUIRE(name);
            CHECK(std::string_view(name) == names[i]);
            CHECK(chomsky3_unicode_codepoint(names[i]) == codepoints[i]);
        }
        CHECK(chomsky3_unicode_name(0x110000) == nullptr);
        CHECK(chomsky3_unicode_codepoint("NOT A UNICODE CHARACTER NAME") == UINT32_MAX);
    }

    SECTION("UTF-8 literals match exact bytes without normalization") {
        const char input[] = "caf\xc3\xa9 \xf0\x9f\x98\x80";
        const char decomposed[] = "cafe\xcc\x81 \xf0\x9f\x98\x80";
        using Parser = std::unique_ptr<chomsky3_parser, decltype(&chomsky3_parser_free)>;
        Parser parser(chomsky3_parser_new("^caf\xc3\xa9 \xf0\x9f\x98\x80$", nullptr),
                      chomsky3_parser_free);
        REQUIRE(parser);
        CHECK(chomsky3_parse(parser.get(), input, sizeof(input) - 1) == 0);
        CHECK(chomsky3_parse(parser.get(), input, sizeof(input) - 2) != 0);
        CHECK(chomsky3_parse(parser.get(), decomposed, sizeof(decomposed) - 1) != 0);
    }

    SECTION("Invalid UTF-8 remains usable as raw bytes") {
        const char input[] = "\xff\xfe";
        using Parser = std::unique_ptr<chomsky3_parser, decltype(&chomsky3_parser_free)>;
        Parser parser(chomsky3_parser_new("^..$", nullptr), chomsky3_parser_free);
        REQUIRE(parser);
        CHECK(chomsky3_parse(parser.get(), input, sizeof(input) - 1) == 0);
    }
}
