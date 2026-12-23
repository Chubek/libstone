#include <catch2/catch_test_macros.hpp>
#include "chomsky3/chomsky3.h"

static bool digit(int c) { return c >= '0' && c <= '9'; }
static bool word(int c) {
    return digit(c) || (c >= 'A' && c <= 'Z') ||
           (c >= 'a' && c <= 'z') || c == '_';
}
static bool space(int c) { return c == ' ' || (c >= '\t' && c <= '\r'); }

TEST_CASE("Core shorthand classes preserve byte-set unions and complements",
          "[regex][core][class]") {
    struct Case {
        const char *pattern;
        bool (*member)(int);
    };
    const Case cases[] = {
        {"^\\d$", +[](int c) { return digit(c); }},
        {"^\\D$", +[](int c) { return !digit(c); }},
        {"^\\w$", +[](int c) { return word(c); }},
        {"^\\W$", +[](int c) { return !word(c); }},
        {"^\\s$", +[](int c) { return space(c); }},
        {"^\\S$", +[](int c) { return !space(c); }},
        {"^[\\D5]$", +[](int c) { return !digit(c) || c == '5'; }},
        {"^[^\\D5]$", +[](int c) { return digit(c) && c != '5'; }},
        {"^[^\\w]$", +[](int c) { return !word(c); }},
        {"^[\\W\\s]$", +[](int c) { return !word(c) || space(c); }},
        {"^[\\d\\D]$", +[](int) { return true; }},
        {"^[^\\s\\S]$", +[](int) { return false; }},
    };
    for (const auto &test : cases) {
        INFO(test.pattern);
        chomsky3_error_t error = CHOMSKY3_OK;
        auto *pattern = chomsky3_compile(nullptr, test.pattern,
                                         CHOMSKY3_TARGET_BYTECODE,
                                         CHOMSKY3_FLAG_NONE, &error);
        REQUIRE(error == CHOMSKY3_OK);
        REQUIRE(pattern != nullptr);
        for (int c = 0; c < 256; ++c) {
            INFO(c);
            char input = static_cast<char>(static_cast<unsigned char>(c));
            CHECK(chomsky3_exec(pattern, &input, 1, nullptr) == test.member(c));
        }
        chomsky3_pattern_free(pattern);
    }
}
