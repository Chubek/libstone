#include <catch2/catch_test_macros.hpp>
#include "chomsky3/chomsky3.h"

#include <memory>
#include <string_view>

namespace {
using Pattern = std::unique_ptr<chomsky3_pattern_t, decltype(&chomsky3_pattern_free)>;

Pattern compile(const char *source) {
    chomsky3_error_t error = CHOMSKY3_OK;
    Pattern pattern(chomsky3_compile(nullptr, source, CHOMSKY3_TARGET_BYTECODE,
                                     CHOMSKY3_FLAG_NONE, &error),
                    chomsky3_pattern_free);
    REQUIRE(error == CHOMSKY3_OK);
    REQUIRE(pattern != nullptr);
    return pattern;
}

struct Match {
    chomsky3_match_t result{};

    ~Match() { chomsky3_match_free(&result); }
};
}

TEST_CASE("Numeric backreferences cannot wrap to an existing group", "[regex][capture]") {
    for (const char *source : {"(a)\\4294967297", "(a)\\18446744073709551617"}) {
        INFO(source);
        chomsky3_error_t error = CHOMSKY3_OK;
        Pattern pattern(chomsky3_compile(nullptr, source, CHOMSKY3_TARGET_BYTECODE,
                                         CHOMSKY3_FLAG_NONE, &error),
                        chomsky3_pattern_free);
        CHECK(pattern == nullptr);
        CHECK(error == CHOMSKY3_ERROR_PARSE_INVALID_BACKREF);
    }

    auto pattern = compile("^(a)(b)(c)(d)(e)(f)(g)(h)(i)(j)\\10$");
    const std::string_view input = "abcdefghijj";
    CHECK(chomsky3_exec(pattern.get(), input.data(), input.size(), nullptr));
}

TEST_CASE("Backreferences cannot use captures from abandoned paths", "[regex][capture]") {
    const struct {
        const char *source;
        std::string_view input;
    } cases[] = {
        {"^(?:(a)c|a)\\1$", "aa"},
        {"(?:(a)x|b)\\1", "aba"},
        {"^(a|\\1b)+$", "ab"},
        {"^(?=(?:(a)b|a))\\1$", "a"},
        {"^(?!(a)b)\\1$", "a"},
        {"^(?=(?!(a)b)\\1)a$", "a"},
        {"^(?:(?!(a))|a)\\1$", "aa"},
        {"^(?:(?=(a))b|a)\\1$", "aa"},
    };
    for (const auto &test : cases) {
        INFO(test.source);
        auto pattern = compile(test.source);
        CHECK_FALSE(chomsky3_exec(pattern.get(), test.input.data(), test.input.size(), nullptr));
    }
}

TEST_CASE("Returned captures describe the successful path", "[regex][capture]") {
    SECTION("a skipped alternative leaves the group unset") {
        auto pattern = compile("^(?:(a)b|a)$");
        const std::string_view input = "a";
        Match match;
        REQUIRE(chomsky3_exec(pattern.get(), input.data(), input.size(), &match.result));
        REQUIRE(match.result.num_groups == 2);
        CHECK(match.result.groups[1].start == nullptr);
        CHECK(match.result.groups[1].end == nullptr);
        CHECK(match.result.groups[1].length == 0);
    }

    SECTION("a greedy repeat restores the previous iteration's capture") {
        auto pattern = compile("^(a|b)+b\\1$");
        const std::string_view input = "aba";
        Match match;
        REQUIRE(chomsky3_exec(pattern.get(), input.data(), input.size(), &match.result));
        REQUIRE(match.result.num_groups == 2);
        CHECK(match.result.groups[1].start == input.data());
        CHECK(match.result.groups[1].end == input.data() + 1);
        CHECK(match.result.groups[1].length == 1);
    }

    SECTION("a successful nested lookahead publishes its capture") {
        auto pattern = compile("^(?=(?=(a)))\\1$");
        const std::string_view input = "a";
        Match match;
        REQUIRE(chomsky3_exec(pattern.get(), input.data(), input.size(), &match.result));
        REQUIRE(match.result.num_groups == 2);
        CHECK(match.result.groups[1].start == input.data());
        CHECK(match.result.groups[1].end == input.data() + 1);
        CHECK(match.result.groups[1].length == 1);
    }

    SECTION("a completed empty capture can be referenced") {
        auto pattern = compile("^(a?)\\1$");
        const std::string_view input = "";
        Match match;
        REQUIRE(chomsky3_exec(pattern.get(), input.data(), input.size(), &match.result));
        REQUIRE(match.result.num_groups == 2);
        CHECK(match.result.groups[1].start == input.data());
        CHECK(match.result.groups[1].end == input.data());
        CHECK(match.result.groups[1].length == 0);
    }
}
