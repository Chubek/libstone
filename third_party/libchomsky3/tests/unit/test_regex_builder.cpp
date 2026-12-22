#include <catch2/catch_test_macros.hpp>
#include "chomsky3/regex_builder.h"

#include <cstring>
#include <memory>
#include <string>

namespace {
using Builder = std::unique_ptr<chomsky3_regex_builder_t,
                                decltype(&chomsky3_regex_builder_free)>;
using Pattern = std::unique_ptr<chomsky3_pattern_t, decltype(&chomsky3_pattern_free)>;

Builder make_builder() {
    Builder builder(chomsky3_regex_builder_new(), chomsky3_regex_builder_free);
    REQUIRE(builder);
    return builder;
}

Pattern compile(const Builder &builder, chomsky3_flags_t flags = CHOMSKY3_FLAG_NONE,
                chomsky3_target_t target = CHOMSKY3_TARGET_BYTECODE) {
    chomsky3_error_t error = CHOMSKY3_ERROR_INTERNAL;
    Pattern pattern(chomsky3_regex_builder_compile(builder.get(), nullptr,
                                                    target, flags, &error),
                    chomsky3_pattern_free);
    REQUIRE(error == CHOMSKY3_OK);
    REQUIRE(pattern);
    return pattern;
}
}

TEST_CASE("Regex builder copies literal bytes and repeats the whole sequence",
          "[regex][builder]") {
    const char expected[] = {'[', '.', ')', '|', '\\', '^', '$', '{', '*',
                             '+', '?', '}', ']', '\0', static_cast<char>(0xff)};
    std::string source(expected, sizeof(expected));
    auto builder = make_builder();
    auto *b = builder.get();
    REQUIRE(chomsky3_regex_builder_token(b, CHOMSKY3_REGEX_TOKEN_START) == CHOMSKY3_OK);
    REQUIRE(chomsky3_regex_builder_literal(b, source.data(), source.size()) == CHOMSKY3_OK);
    source.assign(source.size(), 'x');
    REQUIRE(chomsky3_regex_builder_repeat(b, 2, 2, true) == CHOMSKY3_OK);
    REQUIRE(chomsky3_regex_builder_token(b, CHOMSKY3_REGEX_TOKEN_END) == CHOMSKY3_OK);

    auto pattern = compile(builder);
    builder.reset();
    std::string doubled(expected, sizeof(expected));
    doubled.append(expected, sizeof(expected));
    CHECK(chomsky3_exec(pattern.get(), doubled.data(), doubled.size(), nullptr));
    CHECK_FALSE(chomsky3_exec(pattern.get(), expected, sizeof(expected), nullptr));
}

TEST_CASE("Regex builder composes captures, alternatives, classes and backreferences",
          "[regex][builder]") {
    auto builder = make_builder();
    auto *b = builder.get();
    REQUIRE(chomsky3_regex_builder_token(b, CHOMSKY3_REGEX_TOKEN_START) == CHOMSKY3_OK);
    REQUIRE(chomsky3_regex_builder_begin_group(b, true) == CHOMSKY3_OK);
    REQUIRE(chomsky3_regex_builder_literal(b, "ok", 2) == CHOMSKY3_OK);
    REQUIRE(chomsky3_regex_builder_alternate(b) == CHOMSKY3_OK);
    REQUIRE(chomsky3_regex_builder_begin_group(b, false) == CHOMSKY3_OK);
    const chomsky3_regex_byte_range_t ranges[] = {{'a', 'c'}, {'-', '-'}, {']', ']'}};
    REQUIRE(chomsky3_regex_builder_char_class(b, ranges, 3, false) == CHOMSKY3_OK);
    REQUIRE(chomsky3_regex_builder_repeat(b, 1, 2, true) == CHOMSKY3_OK);
    REQUIRE(chomsky3_regex_builder_end_group(b) == CHOMSKY3_OK);
    REQUIRE(chomsky3_regex_builder_end_group(b) == CHOMSKY3_OK);
    REQUIRE(chomsky3_regex_builder_backref(b, 1) == CHOMSKY3_OK);
    REQUIRE(chomsky3_regex_builder_literal(b, "2", 1) == CHOMSKY3_OK);
    REQUIRE(chomsky3_regex_builder_token(b, CHOMSKY3_REGEX_TOKEN_DIGIT) == CHOMSKY3_OK);
    REQUIRE(chomsky3_regex_builder_token(b, CHOMSKY3_REGEX_TOKEN_END) == CHOMSKY3_OK);

    auto pattern = compile(builder);
    const char input[] = "]-]-27";
    chomsky3_match_t match{};
    REQUIRE(chomsky3_exec(pattern.get(), input, sizeof(input) - 1, &match));
    CHECK(match.num_groups == 2);
    if (match.num_groups == 2) {
        CHECK(match.groups[1].start == input);
        CHECK(match.groups[1].length == 2);
    }
    chomsky3_match_free(&match);
    CHECK(chomsky3_exec(pattern.get(), "okok20", 6, nullptr));
    CHECK_FALSE(chomsky3_exec(pattern.get(), "okab20", 6, nullptr));
    CHECK_FALSE(chomsky3_exec(pattern.get(), "okok2x", 6, nullptr));
}

TEST_CASE("Regex builder leaves state intact after invalid edits and compilation",
          "[regex][builder]") {
    auto builder = make_builder();
    auto *b = builder.get();
    CHECK(chomsky3_regex_builder_literal(nullptr, "a", 1) == CHOMSKY3_ERROR_INVALID_ARGUMENT);
    CHECK(chomsky3_regex_builder_literal(b, nullptr, 1) == CHOMSKY3_ERROR_INVALID_ARGUMENT);
    CHECK(chomsky3_regex_builder_literal(b, "a", SIZE_MAX) == CHOMSKY3_ERROR_LIMIT_PATTERN_SIZE);
    CHECK(chomsky3_regex_builder_alternate(b) == CHOMSKY3_ERROR_PARSE_SYNTAX);
    CHECK(chomsky3_regex_builder_end_group(b) == CHOMSKY3_ERROR_PARSE_UNMATCHED_PAREN);
    CHECK(chomsky3_regex_builder_backref(b, 1) == CHOMSKY3_ERROR_PARSE_INVALID_BACKREF);
    CHECK(chomsky3_regex_builder_repeat(b, 0, 1, false) == CHOMSKY3_ERROR_PARSE_INVALID_QUANTIFIER);
    auto empty = compile(builder);
    CHECK(chomsky3_exec(empty.get(), "", 0, nullptr));

    REQUIRE(chomsky3_regex_builder_begin_group(b, false) == CHOMSKY3_OK);
    CHECK(chomsky3_regex_builder_end_group(b) == CHOMSKY3_ERROR_PARSE_EMPTY_GROUP);
    REQUIRE(chomsky3_regex_builder_literal(b, "a", 1) == CHOMSKY3_OK);
    CHECK(chomsky3_regex_builder_repeat(b, 2, 1, true) == CHOMSKY3_ERROR_PARSE_INVALID_QUANTIFIER);
    REQUIRE(chomsky3_regex_builder_alternate(b) == CHOMSKY3_OK);
    CHECK(chomsky3_regex_builder_end_group(b) == CHOMSKY3_ERROR_PARSE_SYNTAX);
    chomsky3_error_t error = CHOMSKY3_OK;
    CHECK(chomsky3_regex_builder_compile(b, nullptr, CHOMSKY3_TARGET_BYTECODE,
                                        CHOMSKY3_FLAG_NONE, &error) == nullptr);
    CHECK(error == CHOMSKY3_ERROR_PARSE_UNMATCHED_PAREN);

    const chomsky3_regex_byte_range_t reversed[] = {{'z', 'a'}};
    CHECK(chomsky3_regex_builder_char_class(b, reversed, 1, false) ==
          CHOMSKY3_ERROR_PARSE_INVALID_RANGE);
    const chomsky3_regex_byte_range_t excluded[] = {{'x', 'z'}};
    REQUIRE(chomsky3_regex_builder_char_class(b, excluded, 1, true) == CHOMSKY3_OK);
    REQUIRE(chomsky3_regex_builder_end_group(b) == CHOMSKY3_OK);
    REQUIRE(chomsky3_regex_builder_literal(b, nullptr, 0) == CHOMSKY3_OK);
    REQUIRE(chomsky3_regex_builder_repeat(b, 1, UINT32_MAX, false) == CHOMSKY3_OK);
    CHECK(chomsky3_regex_builder_repeat(b, 1, 2, true) == CHOMSKY3_ERROR_PARSE_INVALID_QUANTIFIER);

    auto pattern = compile(builder);
    chomsky3_match_t match{};
    REQUIRE(chomsky3_exec(pattern.get(), "aaa", 3, &match));
    CHECK(match.length == 1);
    chomsky3_match_free(&match);
    CHECK_FALSE(chomsky3_exec(pattern.get(), "xyz", 3, nullptr));

    REQUIRE(chomsky3_regex_builder_alternate(b) == CHOMSKY3_OK);
    CHECK(chomsky3_regex_builder_pattern(b, &error) == nullptr);
    CHECK(error == CHOMSKY3_ERROR_PARSE_SYNTAX);
    REQUIRE(chomsky3_regex_builder_literal(b, "xyz", 3) == CHOMSKY3_OK);
    auto extended = compile(builder);
    CHECK(chomsky3_exec(extended.get(), "xyz", 3, nullptr));
}

TEST_CASE("Regex builder exposes reusable ERE",
          "[regex][builder]") {
    auto builder = make_builder();
    auto *b = builder.get();
    std::string text(40, 'a');
    REQUIRE(chomsky3_regex_builder_literal(b, text.data(), text.size()) == CHOMSKY3_OK);
    chomsky3_error_t error = CHOMSKY3_ERROR_INTERNAL;
    const char *ere = chomsky3_regex_builder_pattern(b, &error);
    REQUIRE(error == CHOMSKY3_OK);
    REQUIRE(ere);
    Pattern native(chomsky3_compile(nullptr, ere, CHOMSKY3_TARGET_BYTECODE,
                                    CHOMSKY3_FLAG_NONE, &error), chomsky3_pattern_free);
    REQUIRE(error == CHOMSKY3_OK);
    REQUIRE(native);
    CHECK(chomsky3_exec(native.get(), text.data(), text.size(), nullptr));
    REQUIRE(chomsky3_regex_builder_literal(b, ere, std::strlen(ere)) == CHOMSKY3_OK);
    auto updated = compile(builder);
    const std::string expected = text + "(?:" + text + ")";
    chomsky3_match_t match{};
    REQUIRE(chomsky3_exec(updated.get(), expected.data(), expected.size(), &match));
    CHECK(match.length == expected.size());
    chomsky3_match_free(&match);
}

TEST_CASE("Case-insensitive literals match through every public compile target",
          "[regex][builder]") {
    auto builder = make_builder();
    REQUIRE(chomsky3_regex_builder_literal(builder.get(), "hello", 5) == CHOMSKY3_OK);

    constexpr auto flags = CHOMSKY3_FLAG_CASE_INSENSITIVE;
    for (auto target : {CHOMSKY3_TARGET_BYTECODE, CHOMSKY3_TARGET_JIT,
                        CHOMSKY3_TARGET_C_SOURCE}) {
        CAPTURE(target);
        auto built = compile(builder, flags, target);
        chomsky3_error_t error = CHOMSKY3_ERROR_INTERNAL;
        Pattern direct(chomsky3_compile(nullptr, "HeLLo", target, flags, &error),
                       chomsky3_pattern_free);
        REQUIRE(error == CHOMSKY3_OK);
        REQUIRE(direct);
        for (auto *pattern : {built.get(), direct.get()}) {
            CHECK(chomsky3_exec(pattern, "HELLO", 5, nullptr));
            CHECK(chomsky3_exec(pattern, "hello", 5, nullptr));
            CHECK(chomsky3_exec(pattern, "hElLo", 5, nullptr));
            CHECK_FALSE(chomsky3_exec(pattern, "HELL0", 5, nullptr));
            if (target != CHOMSKY3_TARGET_JIT) {
                char generated[16384];
                REQUIRE(chomsky3_generate_c(pattern, generated, sizeof(generated)) ==
                        CHOMSKY3_OK);
                CHECK(std::strstr(generated, "chomsky3_match") != nullptr);
            }
        }
    }
}
