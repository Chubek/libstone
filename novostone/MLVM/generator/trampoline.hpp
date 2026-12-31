#pragma once

#include "../backend/native.h"
#include "sections.hpp"

namespace mlvm::ilkern::detail::generator_sections {

inline Text jump_symbol(Node target)
{
    const auto symbol = required_text(target, "trampoline target");
    const auto letters = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_";
    if (symbol.find_first_of(letters) != 0 ||
        symbol.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789.$") != Text::npos)
        throw std::invalid_argument("target must be one assembler symbol");
    // The existing AMD64 encoder interprets GPR names as indirect branches.
    constexpr Text registers[] = {
        "rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi",
        "eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi",
        "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15",
        "r8d", "r9d", "r10d", "r11d", "r12d", "r13d", "r14d", "r15d"
    };
    std::string lower;
    for (auto ch : symbol)
        lower += ch >= 'A' && ch <= 'Z' ? ch - 'A' + 'a' : ch;
    if (std::ranges::find(registers, lower) != std::end(registers))
        throw std::invalid_argument("trampoline symbol must not alias an AMD64 register");
    return symbol;
}

inline Value encode_amd64(Value code)
{
    auto payload = object();
    put(payload.get(), "instructions", std::move(code));
    auto options = object();
    put(options.get(), "operation", string("encode_x86"));
    const auto encoded = owned(mlvm_bekern_run("bekern.arch.amd64_encoding", payload.get(), options.get()));
    const auto result = get(encoded.get(), "result");
    if (text(get(result, "status")) != "ok") {
        const auto diagnostics = items(get(result, "diagnostics"));
        throw std::invalid_argument(diagnostics.empty() ? "AMD64 encoding failed" :
                                    std::string(text(get(diagnostics.front(), "message"))));
    }
    auto value = clone(get(result, "value"));
    put(value.get(), "abi", string("amd64-sysv"));
    put(value.get(), "assembly", clone(get(payload.get(), "instructions")));
    return value;
}

inline Value trampoline(Text op, Node source)
{
    if (text(get(source, "abi")) != "amd64-sysv")
        throw std::invalid_argument("trampoline lowering requires abi amd64-sysv");
    auto code = array();
    const auto emit = [&](Text instruction) { push(code.get(), string(instruction)); };
    Node target = get(source, "target");
    if (op == "emit_closure_trampoline") {
        // SysV static chain in R10; incoming arguments and RSP are unchanged.
        const auto environment = number(get(source, "environment_address"), "environment_address");
        emit("mov r10, " + std::to_string(environment));
    } else if (op == "emit_virtual_thunk" || op == "emit_interface_adapter") {
        const auto adjusted = op == "emit_interface_adapter";
        const auto slot = adjusted ? unsigned_number(get(source, "slot"), "slot") : 0;
        const auto table = sequence(get(source, adjusted ? "itable" : "vtable"),
                                    adjusted ? "itable" : "vtable", adjusted || !target);
        if (adjusted || !target) {
            const auto vslot = adjusted ? slot : unsigned_number(get(source, "slot"), "slot");
            if (vslot >= table.size())
                throw std::invalid_argument("trampoline dispatch slot is out of range");
            target = table[static_cast<size_t>(vslot)];
        }
        const auto delta = number(get(source, "this_adjustment"), "this_adjustment");
        if (delta) {
            emit("mov r11, " + std::to_string(delta));
            emit("add rdi, r11");
        }
    } else {
        const auto ready = get(source, "tail_compatible");
        if (!ready || ready->kind != MLVM_K_BOOL || !ready->as.boolean)
            throw std::invalid_argument("tail-call stub requires prevalidated tail-compatible arguments and frame");
    }
    emit("jmp " + std::string(jump_symbol(target)));
    auto value = encode_amd64(std::move(code));
    put(value.get(), "target", clone(target));
    return value;
}

} // namespace mlvm::ilkern::detail::generator_sections
