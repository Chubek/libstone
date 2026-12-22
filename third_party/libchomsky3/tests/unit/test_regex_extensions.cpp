#include <catch2/catch_test_macros.hpp>
#include "chomsky3/plugin.h"
#include "chomsky3/regex_extensions.h"

#include <cstring>
#include <memory>
#include <string>

namespace {
using Extensions = std::unique_ptr<chomsky3_regex_extensions_t,
                                   decltype(&chomsky3_regex_extensions_free)>;
using Expanded = std::unique_ptr<char, decltype(&chomsky3_regex_extensions_free_pattern)>;
using Pattern = std::unique_ptr<chomsky3_pattern_t, decltype(&chomsky3_pattern_free)>;

Extensions make_extensions() {
    Extensions extensions(chomsky3_regex_extensions_new(), chomsky3_regex_extensions_free);
    REQUIRE(extensions);
    return extensions;
}
}

TEST_CASE("Named regex fragments group alternatives without adding captures", "[regex][extensions]") {
    auto extensions = make_extensions();
    REQUIRE(chomsky3_regex_extensions_define(extensions.get(), "item", "a{choice}") == CHOMSKY3_OK);
    char name[] = "choice";
    char fragment[] = "b|c";
    REQUIRE(chomsky3_regex_extensions_define(extensions.get(), name, fragment) == CHOMSKY3_OK);
    name[0] = 'x';
    fragment[0] = 'x';

    chomsky3_error_t error = CHOMSKY3_ERROR_INTERNAL;
    Pattern pattern(chomsky3_regex_extensions_compile(
                        extensions.get(), nullptr, R"(^(x){item}{2}\1$)",
                        CHOMSKY3_TARGET_BYTECODE, CHOMSKY3_FLAG_NONE, &error),
                    chomsky3_pattern_free);
    REQUIRE(error == CHOMSKY3_OK);
    REQUIRE(pattern);
    extensions.reset();
    CHECK(chomsky3_exec(pattern.get(), "xabacx", 6, nullptr));
    CHECK_FALSE(chomsky3_exec(pattern.get(), "xabaxx", 6, nullptr));
    CHECK_FALSE(chomsky3_exec(pattern.get(), "xabcx", 5, nullptr));
}

TEST_CASE("Named regex expansion respects ERE escapes and bracket classes", "[regex][extensions]") {
    auto extensions = make_extensions();
    REQUIRE(chomsky3_regex_extensions_define(extensions.get(), "word", "[a-z]") == CHOMSKY3_OK);
    chomsky3_error_t error = CHOMSKY3_ERROR_INTERNAL;
    Expanded expanded(chomsky3_regex_extensions_expand(
                          extensions.get(), R"(\{missing\}[]{missing}]{word}{2})", &error),
                      chomsky3_regex_extensions_free_pattern);
    REQUIRE(error == CHOMSKY3_OK);
    REQUIRE(expanded);
    CHECK(std::string(expanded.get()) == R"(\{missing\}[]{missing}](?:[a-z]){2})");
}

TEST_CASE("Named regex registries report errors and isolate definitions", "[regex][extensions]") {
    auto extensions = make_extensions();
    auto *registry = extensions.get();
    CHECK(chomsky3_regex_extensions_define(registry, "1invalid", "x") == CHOMSKY3_ERROR_INVALID_ARGUMENT);
    CHECK(chomsky3_regex_extensions_define(registry, "empty", "") == CHOMSKY3_ERROR_INVALID_ARGUMENT);
    REQUIRE(chomsky3_regex_extensions_define(registry, "a", "{b}") == CHOMSKY3_OK);
    CHECK(chomsky3_regex_extensions_define(registry, "a", "x") == CHOMSKY3_ERROR_REGEX_DUPLICATE_DEFINITION);
    REQUIRE(chomsky3_regex_extensions_define(registry, "b", "{a}") == CHOMSKY3_OK);
    REQUIRE(chomsky3_regex_extensions_define(registry, "bad", "x)(y") == CHOMSKY3_OK);
    auto other = make_extensions();
    REQUIRE(chomsky3_regex_extensions_define(other.get(), "a", "x") == CHOMSKY3_OK);
    Expanded independent(chomsky3_regex_extensions_expand(other.get(), "{a}", nullptr),
                         chomsky3_regex_extensions_free_pattern);
    REQUIRE(independent);
    CHECK(std::string(independent.get()) == "(?:x)");

    const struct { const char *pattern; chomsky3_error_t error; } failures[] = {
        {"{missing}", CHOMSKY3_ERROR_REGEX_UNDEFINED_DEFINITION},
        {"{a}", CHOMSKY3_ERROR_REGEX_CYCLIC_DEFINITION},
        {"{bad}", CHOMSKY3_ERROR_PARSE_UNMATCHED_PAREN},
        {"{a-}", CHOMSKY3_ERROR_PARSE_SYNTAX},
    };
    for (const auto& failure : failures) {
        chomsky3_error_t error = CHOMSKY3_OK;
        Expanded result(chomsky3_regex_extensions_expand(registry, failure.pattern, &error),
                        chomsky3_regex_extensions_free_pattern);
        CHECK_FALSE(result);
        CHECK(error == failure.error);
    }

    REQUIRE(chomsky3_regex_extensions_define(registry, "r0", "x") == CHOMSKY3_OK);
    for (int i = 1; i <= 65; ++i) {
        std::string name = "r" + std::to_string(i);
        std::string previous = "{r" + std::to_string(i - 1) + "}";
        REQUIRE(chomsky3_regex_extensions_define(registry, name.c_str(), previous.c_str()) == CHOMSKY3_OK);
    }
    chomsky3_error_t error = CHOMSKY3_OK;
    CHECK(chomsky3_regex_extensions_expand(registry, "{r65}", &error) == nullptr);
    CHECK(error == CHOMSKY3_ERROR_PARSE_RECURSION_LIMIT);
    std::string large(8 * 1024, 'x');
    REQUIRE(chomsky3_regex_extensions_define(registry, "large", large.c_str()) == CHOMSKY3_OK);
    CHECK(chomsky3_regex_extensions_compile(registry, nullptr, "{large}",
              CHOMSKY3_TARGET_BYTECODE, CHOMSKY3_FLAG_NONE, &error) == nullptr);
    CHECK(error == CHOMSKY3_ERROR_LIMIT_PATTERN_SIZE);
}

TEST_CASE("Named regex definitions snapshot builders and respect compile plugins", "[regex][extensions]") {
    auto extensions = make_extensions();
    std::unique_ptr<chomsky3_regex_builder_t, decltype(&chomsky3_regex_builder_free)> builder(
        chomsky3_regex_builder_new(), chomsky3_regex_builder_free);
    REQUIRE(builder);
    REQUIRE(chomsky3_regex_builder_literal(builder.get(), "{part}", 6) == CHOMSKY3_OK);
    REQUIRE(chomsky3_regex_extensions_define_builder(extensions.get(), "part", builder.get()) == CHOMSKY3_OK);
    builder.reset();
    std::unique_ptr<chomsky3_context_t, decltype(&chomsky3_context_free)> context(
        chomsky3_context_new(), chomsky3_context_free);
    REQUIRE(context);
    const chomsky3_plugin_t plugin {
        sizeof(chomsky3_plugin_t), CHOMSKY3_PLUGIN_ABI_VERSION, "reject expanded group",
        [](void *, const char *pattern, chomsky3_target_t, chomsky3_flags_t) {
            return std::strstr(pattern, "(?:") ? CHOMSKY3_ERROR_UNSUPPORTED : CHOMSKY3_OK;
        },
        nullptr, nullptr,
    };
    REQUIRE(chomsky3_context_register_plugin(context.get(), &plugin) == CHOMSKY3_OK);
    chomsky3_error_t error;
    auto compile = [&] {
        return Pattern(chomsky3_regex_extensions_compile(
                           extensions.get(), context.get(), "^{part}$",
                           CHOMSKY3_TARGET_BYTECODE, CHOMSKY3_FLAG_NONE, &error),
                       chomsky3_pattern_free);
    };
    CHECK_FALSE(compile());
    CHECK(error == CHOMSKY3_ERROR_UNSUPPORTED);
    REQUIRE(chomsky3_context_unregister_plugin(context.get(), plugin.name) == CHOMSKY3_OK);
    auto pattern = compile();
    REQUIRE(pattern);
    CHECK(chomsky3_exec(pattern.get(), "{part}", 6, nullptr));
}
