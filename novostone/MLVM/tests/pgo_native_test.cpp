#include "MLVM/optimization/pgo_native.h"

#include "MLVM/ir/compiler_detail.hpp"

#include <cstdlib>
#include <iostream>
#include <limits>
#include <utility>

namespace {

using namespace mlvm::ilkern::detail;

constexpr std::string_view parameter = "%arg";
constexpr std::string_view entry = "entry:\n    ud2";
constexpr std::string_view forward = "forward:\n    int3";
constexpr std::string_view fallback = "fallback:\n    hlt";
constexpr std::string_view argument = "argument:\n    syscall";

void check(bool condition, const char *description)
{
    if (!condition) {
        std::cerr << description << '\n';
        std::exit(EXIT_FAILURE);
    }
}

Value strings(std::initializer_list<std::string_view> names)
{
    auto result = array();
    for (auto name : names)
        push(result.get(), string(name));
    return result;
}

Value block(std::string_view name, std::initializer_list<std::string_view> targets, Value term)
{
    auto node = object();
    put(node.get(), "name", string(name));
    put(node.get(), "successors", strings(targets));
    put(node.get(), "instructions", array());
    put(node.get(), "terminator", std::move(term));
    return node;
}

Value returns(std::string_view name, std::string_view op, Value value)
{
    auto term = object();
    put(term.get(), "op", string(op));
    put(term.get(), "value", std::move(value));
    return block(name, {}, std::move(term));
}

Value fixture(std::initializer_list<std::string_view> layout, std::string_view jump_op = "br")
{
    auto function = object();
    put(function.get(), "name", string("fixture:\n    int3"));
    put(function.get(), "entry", string(entry));
    put(function.get(), "params", strings({parameter}));

    auto blocks = array();
    auto branch = object();
    put(branch.get(), "op", string("cond_br"));
    put(branch.get(), "condition", string(parameter));
    put(branch.get(), "true_target", string(forward));
    put(branch.get(), "false_target", string(fallback));
    push(blocks.get(), block(entry, {forward, fallback}, std::move(branch)));

    for (auto name : layout) {
        if (name == forward) {
            auto term = object();
            put(term.get(), "op", string(jump_op));
            if (jump_op == "br")
                put(term.get(), "operands", strings({argument}));
            else
                put(term.get(), "target", string(argument));
            push(blocks.get(), block(name, {argument}, std::move(term)));
        } else if (name == argument) {
            push(blocks.get(), returns(name, "ret", string(parameter)));
        } else if (name == fallback) {
            push(blocks.get(), returns(name, "return", integer(std::numeric_limits<long long>::max())));
        } else {
            push(blocks.get(), returns(name, "ret", integer(std::numeric_limits<long long>::min())));
        }
    }
    put(function.get(), "blocks", std::move(blocks));
    return function;
}

void expect_assembly(const mlvm_k_value *function, std::string_view body,
                     long long jumps, long long fallthroughs)
{
    const auto result = owned(mlvm_pgo_emit_amd64(function));
    const auto value = get(result.get(), "value");
    const auto diagnostics = get(result.get(), "diagnostics");
    check(text(get(result.get(), "status")) == "ok" &&
          text(get(result.get(), "operation")) == "pgo_emit_amd64" &&
          diagnostics && diagnostics->kind == MLVM_K_ARRAY && !diagnostics->as.array.len,
          "expected successful native emission");
    const auto has_count = [value](std::string_view name, long long expected) {
        const auto count = get(value, name);
        return count && count->kind == MLVM_K_INTEGER && count->as.integer == expected;
    };
    check(has_count("conditional_branches", 1) && has_count("unconditional_jumps", jumps) &&
          has_count("fallthroughs", fallthroughs), "incorrect native branch counts");
    const std::string expected = ".text\n.globl mlvm_pgo_entry\nmlvm_pgo_entry:\n"
        ".Lpgo_0:\n    test rdi, rdi\n" + std::string(body) +
        ".section .note.GNU-stack,\"\",@progbits\n";
    check(text(get(value, "assembly")) == expected,
          "incorrect branch or return assembly, or an authored name leaked into assembly");
}

void test_layouts()
{
    const auto neither_next = fixture({"dead", forward, fallback, argument});
    expect_assembly(neither_next.get(),
        "    jne .Lpgo_2\n    jmp .Lpgo_3\n"
        ".Lpgo_1:\n    movabs rax, -9223372036854775808\n    ret\n"
        ".Lpgo_2:\n    jmp .Lpgo_4\n"
        ".Lpgo_3:\n    movabs rax, 9223372036854775807\n    ret\n"
        ".Lpgo_4:\n    mov rax, rdi\n    ret\n", 2, 0);

    const auto true_next = fixture({forward, argument, fallback, "dead"});
    expect_assembly(true_next.get(),
        "    je .Lpgo_3\n"
        ".Lpgo_1:\n"
        ".Lpgo_2:\n    mov rax, rdi\n    ret\n"
        ".Lpgo_3:\n    movabs rax, 9223372036854775807\n    ret\n"
        ".Lpgo_4:\n    movabs rax, -9223372036854775808\n    ret\n", 0, 2);

    const auto false_next = fixture({fallback, argument, "dead", forward}, "jump");
    expect_assembly(false_next.get(),
        "    jne .Lpgo_4\n"
        ".Lpgo_1:\n    movabs rax, 9223372036854775807\n    ret\n"
        ".Lpgo_2:\n    mov rax, rdi\n    ret\n"
        ".Lpgo_3:\n    movabs rax, -9223372036854775808\n    ret\n"
        ".Lpgo_4:\n    jmp .Lpgo_2\n", 1, 1);
}

void expect_error(const mlvm_k_value *function)
{
    const auto result = owned(mlvm_pgo_emit_amd64(function));
    const auto value = get(result.get(), "value");
    const auto diagnostics = items(get(result.get(), "diagnostics"));
    check(text(get(result.get(), "status")) == "error" &&
          text(get(result.get(), "operation")) == "pgo_emit_amd64" &&
          value && value->kind == MLVM_K_NULL && diagnostics.size() == 1 &&
          text(get(diagnostics.front(), "code")) == "unsupported-function" &&
          text(get(diagnostics.front(), "severity")) == "error" &&
          !text(get(diagnostics.front(), "message")).empty(), "expected native emission error");
}

void test_invalid_inputs()
{
    expect_error(nullptr);
    const auto fixture_input = fixture({forward, argument, fallback, "dead"});
    const auto rejects = [&](auto mutate) {
        const auto input = clone(fixture_input.get());
        mutate(input.get(), get(input.get(), "blocks")->as.array.items);
        expect_error(input.get());
    };
    rejects([](auto function, auto) { put(function, "params", strings({parameter, "%extra"})); });
    rejects([](auto function, auto) { put(function, "params", strings({""})); });
    rejects([](auto function, auto) { put(function, "entry", string(forward)); });
    rejects([](auto, auto blocks) { put(blocks[1], "name", string(entry)); });
    rejects([](auto, auto blocks) { put(blocks[2], "name", string("unknown argument")); });
    rejects([](auto, auto blocks) { put(blocks[0], "successors", strings({fallback, forward})); });
    rejects([](auto, auto blocks) { put(get(blocks[0], "terminator"), "condition", boolean(true)); });
    rejects([](auto, auto blocks) { put(get(blocks[1], "terminator"), "operands", string(argument)); });
    rejects([](auto, auto blocks) { put(get(blocks[3], "terminator"), "value", string("%other")); });
    rejects([](auto, auto blocks) { put(get(blocks[4], "terminator"), "value", owned(mlvm_k_number(2.0))); });
    rejects([](auto, auto blocks) { push(get(blocks[4], "instructions"), object()); });
}

} // namespace

int main()
{
    test_layouts();
    test_invalid_inputs();
    return EXIT_SUCCESS;
}
