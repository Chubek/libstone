#include <catch2/catch_test_macros.hpp>

#include "chomsky3/bytecode.h"
#include "chomsky3/jit.h"
#include "chomsky3/pattern.h"

#include "../../src/plugin_internal.h"

#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <string>

#ifdef CHOMSKY3_HAS_JIT
static void check_match(const chomsky3_match_t *native, const chomsky3_match_t *interpreted)
{
    REQUIRE((native != nullptr) == (interpreted != nullptr));
    if (!native) return;
    CHECK(native->start == interpreted->start);
    CHECK(native->end == interpreted->end);
    CHECK(native->length == interpreted->length);
    REQUIRE(native->num_groups == interpreted->num_groups);
    for (size_t i = 0; i < native->num_groups; i++) {
        CHECK(native->groups[i].start == interpreted->groups[i].start);
        CHECK(native->groups[i].end == interpreted->groups[i].end);
        CHECK(native->groups[i].length == interpreted->groups[i].length);
    }
}

static void free_match(chomsky3_match_t *match)
{
    if (match) {
        std::free(match->groups);
        std::free(match);
    }
}

TEST_CASE("Native bytecode agrees with the interpreter", "[jit]")
{
    if (!chomsky3_jit_is_available(chomsky3_jit_detect_arch())) SKIP("Native SLJIT unavailable");
    auto *ctx = chomsky3_context_new();
    REQUIRE(ctx);
    auto *compiler = chomsky3_jit_compiler_create(ctx, nullptr);
    REQUIRE(compiler);

    struct case_t { const char *pattern; const char *input; bool matches; };
    const case_t cases[] = {
        {"simple", "simple!", true},
        {"simple", "simp", false},
        {"^$", "", true},
        {"^$", "a", false},
        {"^(a(b)c|ab)$", "ab", true},       // Undo a completed capture on a failed branch.
        {"^(ab|a)*b$", "aabab", true},     // Resume a saved offset from a loop.
        {"^(ab|a)*b$", "aabaa", false},
        {"^[a-c]\\d\\w\\s[^x]$", "a1_\nz", true},
        {"^[a-c]\\d\\w\\s[^x]$", "a1_\nx", false},
        {"^\\bword\\b$", "word", true},
        {"^\\B!\\B$", "!", true},
        {"^\\B!\\B$", "word", false},
        {"^(a)?b$", "b", true},           // Unmatched capture.
        {"^(a*)b$", "b", true},           // Matched empty capture.
        {"^a.*b$", "azb", true},
    };

    for (const auto &test : cases) {
        CAPTURE(test.pattern, test.input);
        auto *pattern = chomsky3_compile(ctx, test.pattern, CHOMSKY3_TARGET_BYTECODE,
                                         CHOMSKY3_FLAG_NONE, nullptr);
        REQUIRE(pattern);
        auto *bytecode = static_cast<const chomsky3_bytecode_t *>(pattern->bytecode.code);
        auto *vm = chomsky3_vm_new(ctx, bytecode);
        REQUIRE(vm);
        chomsky3_jit_code_t *code = nullptr;
        REQUIRE(chomsky3_jit_compile(compiler, bytecode, &code) == CHOMSKY3_OK);
        REQUIRE(code->code_ptr);
        REQUIRE(code->code_size > 0);

        chomsky3_match_t *native = nullptr, *interpreted = nullptr;
        size_t length = std::strlen(test.input);
        auto status = chomsky3_vm_execute(vm, test.input, length, &interpreted);
        REQUIRE(status == (test.matches ? CHOMSKY3_OK : CHOMSKY3_ERR_NO_MATCH));
        REQUIRE(chomsky3_jit_execute(code, test.input, length, 0, &native) == CHOMSKY3_OK);
        check_match(native, interpreted);
        free_match(native);
        free_match(interpreted);
        chomsky3_jit_code_free(code);
        chomsky3_vm_free(vm);
        chomsky3_pattern_free(pattern);
    }

    chomsky3_jit_stats_t stats;
    chomsky3_jit_get_stats(compiler, &stats);
    CHECK(stats.cache_hits > 0);
    CHECK(stats.total_compilations > 1);
    chomsky3_jit_compiler_destroy(compiler);
    chomsky3_context_free(ctx);
}

TEST_CASE("Native branches preserve signed byte ranges and the interpreter stack limit", "[jit]")
{
    if (!chomsky3_jit_is_available(chomsky3_jit_detect_arch())) SKIP("Native SLJIT unavailable");
    auto *ctx = chomsky3_context_new();
    REQUIRE(ctx);
    auto *compiler = chomsky3_jit_compiler_create(ctx, nullptr);
    REQUIRE(compiler);
    chomsky3_instruction_t instructions[]{
        {CHOMSKY3_OP_NOP, 0, 0, 0, nullptr},
        {CHOMSKY3_OP_DEBUG, 0, 0, 0, nullptr},
        {CHOMSKY3_OP_CHECKPOINT, 0, 0, 0, nullptr},
        {CHOMSKY3_OP_SPLIT, 4, 5, 0, nullptr},
        {CHOMSKY3_OP_FAIL, 0, 0, 0, nullptr},
        {CHOMSKY3_OP_CHAR_RANGE, 0x80, 0x90, 0, nullptr},
        {CHOMSKY3_OP_ANY, 1, 0, 0, nullptr},
        {CHOMSKY3_OP_MATCH, 0, 0, 0, nullptr}
    };
    chomsky3_bytecode_t bytecode{};
    bytecode.header.magic = 0x43484f4d;
    bytecode.header.num_instructions = sizeof(instructions) / sizeof(*instructions);
    bytecode.instructions = instructions;

    auto *vm = chomsky3_vm_new(ctx, &bytecode);
    REQUIRE(vm);
    chomsky3_jit_code_t *code = nullptr;
    REQUIRE(chomsky3_jit_compile(compiler, &bytecode, &code) == CHOMSKY3_OK);
    for (unsigned first : {0x7fu, 0x80u, 0x8au, 0x90u, 0x91u}) {
        for (char second : {'\n', '\0', 'x'}) {
            const char input[]{static_cast<char>(first), second};
            chomsky3_match_t *interpreted = nullptr, *native = nullptr;
            bool matches = first >= 0x80 && first <= 0x90 && second != '\n';
            CHECK(chomsky3_vm_execute(vm, input, 2, &interpreted) ==
                  (matches ? CHOMSKY3_OK : CHOMSKY3_ERR_NO_MATCH));
            REQUIRE(chomsky3_jit_execute(code, input, 2, 0, &native) == CHOMSKY3_OK);
            check_match(native, interpreted);
            free_match(interpreted);
            free_match(native);
        }
    }
    chomsky3_jit_code_free(code);
    chomsky3_vm_free(vm);

    auto *pattern = chomsky3_compile(ctx, "(a)*", CHOMSKY3_TARGET_BYTECODE,
                                     CHOMSKY3_FLAG_NONE, nullptr);
    REQUIRE(pattern);
    auto *loop = static_cast<const chomsky3_bytecode_t *>(pattern->bytecode.code);
    vm = chomsky3_vm_new(ctx, loop);
    REQUIRE(vm);
    REQUIRE(chomsky3_jit_compile(compiler, loop, &code) == CHOMSKY3_OK);
    const std::string input(1200, 'a');
    chomsky3_match_t *native = nullptr, *interpreted = nullptr;
    REQUIRE(chomsky3_vm_execute(vm, input.data(), input.size(), &interpreted) == CHOMSKY3_OK);
    CHECK(interpreted->length < input.size());
    REQUIRE(chomsky3_jit_execute(code, input.data(), input.size(), 0, &native) == CHOMSKY3_OK);
    check_match(native, interpreted);
    free_match(interpreted);
    free_match(native);
    chomsky3_jit_code_free(code);
    chomsky3_vm_free(vm);
    chomsky3_pattern_free(pattern);
    chomsky3_jit_compiler_destroy(compiler);
    chomsky3_context_free(ctx);
}

TEST_CASE("Native bytecode owns constants and handles raw offsets, bounds and errors", "[jit]")
{
    if (!chomsky3_jit_is_available(chomsky3_jit_detect_arch())) SKIP("Native SLJIT unavailable");
    auto *ctx = chomsky3_context_new();
    REQUIRE(ctx);
    auto *compiler = chomsky3_jit_compiler_create(ctx, nullptr);
    REQUIRE(compiler);
    uint8_t literal[]{'A', 0, 'b'};
    chomsky3_instruction_t instructions[]{
        {CHOMSKY3_OP_ANCHOR_LINE_START, 0, 0, 0, nullptr},
        {CHOMSKY3_OP_SAVE_START, 0, 0, 0, nullptr},
        {CHOMSKY3_OP_STRING_ICASE, 0, 3, 0, nullptr},
        {CHOMSKY3_OP_ANY_NL, 0, 0, 0, nullptr},
        {CHOMSKY3_OP_SAVE_END, 0, 0, 0, nullptr},
        {CHOMSKY3_OP_ANCHOR_LINE_END, 0, 0, 0, nullptr},
        {CHOMSKY3_OP_MATCH, 0, 0, 0, nullptr}
    };
    chomsky3_bytecode_t bytecode{};
    bytecode.header.magic = 0x43484f4d;
    bytecode.header.num_instructions = sizeof(instructions) / sizeof(*instructions);
    bytecode.header.num_captures = 1;
    bytecode.header.data_size = sizeof(literal);
    bytecode.data = literal;
    bytecode.instructions = instructions;
    chomsky3_jit_code_t *code = nullptr;
    REQUIRE(chomsky3_jit_compile(compiler, &bytecode, &code) == CHOMSKY3_OK);
    chomsky3_jit_code_t *changed = nullptr;
    literal[0] = 'z';
    REQUIRE(chomsky3_jit_compile(compiler, &bytecode, &changed) == CHOMSKY3_OK);
    REQUIRE(changed != code);
    chomsky3_jit_code_free(changed);

    for (auto opcode : {CHOMSKY3_OP_BACKREF, CHOMSKY3_OP_LOOK_AHEAD,
                        CHOMSKY3_OP_LOOK_AHEAD_NEG, CHOMSKY3_OP_LOOK_BEHIND,
                        CHOMSKY3_OP_LOOK_BEHIND_NEG, CHOMSKY3_OP_REPEAT,
                        CHOMSKY3_OP_REPEAT_LAZY, CHOMSKY3_OP_REPEAT_NG}) {
        instructions[2].opcode = opcode;
        changed = code;
        CHECK(chomsky3_jit_compile(compiler, &bytecode, &changed) ==
              CHOMSKY3_ERROR_JIT_UNSUPPORTED_FEATURE);
        CHECK(changed == nullptr);
    }
    instructions[2].opcode = CHOMSKY3_OP_STRING;
    instructions[2].operand2 = 4;
    CHECK(chomsky3_jit_compile(compiler, &bytecode, &changed) == CHOMSKY3_ERROR_COMPILATION_FAILED);
    CHECK(changed == nullptr);
    instructions[2].opcode = CHOMSKY3_OP_JUMP;
    instructions[2].operand1 = bytecode.header.num_instructions;
    CHECK(chomsky3_jit_compile(compiler, &bytecode, &changed) == CHOMSKY3_ERROR_COMPILATION_FAILED);
    instructions[2].operand1 = 2;
    REQUIRE(chomsky3_jit_compile(compiler, &bytecode, &changed) == CHOMSKY3_OK);
    chomsky3_match_t *match = nullptr;
    CHECK(chomsky3_jit_execute(changed, "", 0, 0, &match) == CHOMSKY3_ERROR_LIMIT_COMPLEXITY);
    CHECK(match == nullptr);
    chomsky3_jit_code_free(changed);
    chomsky3_jit_compiler_destroy(compiler);

    const char input[]{'\n', 'a', 0, 'B', '\n', '\n'};
    size_t captures[3]{};
    REQUIRE(chomsky3_jit_execute_captures(code, input, sizeof(input), 1,
                                          captures, 3, &match) == CHOMSKY3_OK);
    REQUIRE(match);
    CHECK(match->start == input + 1);
    CHECK(match->end == input + 5);
    CHECK(captures[0] == 1);
    CHECK(captures[1] == 5);
    CHECK(captures[2] == SIZE_MAX);
    free_match(match);

    size_t start = 0, end = 0;
    CHECK(code->func(input, sizeof(input), 1, &start, &end, nullptr, 0, code) == 1);
    CHECK(start == 1);
    CHECK(end == 5);
    for (size_t length : {size_t{0}, size_t{1}, size_t{3}}) {
        CHECK(chomsky3_jit_execute(code, input, length, 1, &match) == CHOMSKY3_OK);
        CHECK(match == nullptr);
    }
    chomsky3_jit_code_free(code);
    chomsky3_context_free(ctx);
}

TEST_CASE("Native target executes supported patterns and falls back for unsupported bytecode", "[jit]")
{
    if (!chomsky3_jit_is_available(chomsky3_jit_detect_arch())) SKIP("Native SLJIT unavailable");
    const char input[] = "ab";
    for (bool own_context : {false, true}) {
        CAPTURE(own_context);
        auto *ctx = own_context ? nullptr : chomsky3_context_new();
        auto *pattern = chomsky3_compile(ctx, "^(a(b)c|ab)$", CHOMSKY3_TARGET_JIT,
                                         CHOMSKY3_FLAG_NONE, nullptr);
        REQUIRE(pattern);
        REQUIRE(pattern->target == CHOMSKY3_TARGET_JIT);
        REQUIRE(pattern->jit.code);
        REQUIRE(pattern->bytecode.code);

        /* Remove the interpreter's input briefly to prove the normal API runs
         * native code even when chomsky3_compile created its own context. */
        void *bytecode = pattern->bytecode.code;
        pattern->bytecode.code = nullptr;
        chomsky3_match_t native{};
        bool matched = chomsky3_exec(pattern, input, 2, &native);
        pattern->bytecode.code = bytecode;
        REQUIRE(matched);
        CHECK(native.start == input);
        CHECK(native.length == 2);
        REQUIRE(native.num_groups == 3);
        CHECK(native.groups[1].length == 2);
        CHECK(native.groups[2].start == nullptr);
        CHECK(native.groups[2].end == nullptr);
        std::free(native.groups);
        CHECK_FALSE(chomsky3_exec(pattern, input, 1, nullptr));

        pattern->ctx->max_steps = 1;
        CHECK_FALSE(chomsky3_exec(pattern, input, 2, nullptr));
        chomsky3_pattern_free(pattern);
        chomsky3_context_free(ctx);
    }

    auto *pattern = chomsky3_compile(nullptr, "^a(?=b)b$", CHOMSKY3_TARGET_JIT,
                                     CHOMSKY3_FLAG_NONE, nullptr);
    REQUIRE(pattern);
    CHECK(pattern->target == CHOMSKY3_TARGET_BYTECODE);
    CHECK(pattern->jit.code == nullptr);
    CHECK(chomsky3_exec(pattern, input, 2, nullptr));
    CHECK_FALSE(chomsky3_exec(pattern, "ac", 2, nullptr));
    chomsky3_pattern_free(pattern);
}
#endif
