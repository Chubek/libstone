#pragma once
/// @file native/amd64_emit.hpp
/// @implstring Legacy, *non-installed* four-instruction amd64 proof of concept,
/// retained only for its existing byte-level regression test. The installed
/// backend is include/ccamr/native_amd64.hpp, which lowers a documented
/// verified-bytecode subset and is reported by backend_status for explicit
/// x86_64-*-linux-gnu targets. This file emits real
/// machine-code bytes for exactly four CCAMR integer arithmetic instructions
/// (`ADD`, `SUB`, `MUL`, `UNM`) and executes them through a W^X mmap. This is
/// not a Lua code generator: it has no frames, values, calls, GC, relocations
/// or object/linker path, and `backend_status(native)` stays unavailable. The
/// header lives outside `include/ccamr` on purpose so no consumer can mistake
/// it for a supported public backend.
#include "../include/ccamr/generated_opcodes.hpp"
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#if defined(__linux__)
#include <sys/mman.h>
#include <unistd.h>
#endif

namespace ccamr {
namespace native {

enum class Amd64Op { add, sub, mul, unm };

inline const char* to_string(Amd64Op op) noexcept {
    switch (op) {
    case Amd64Op::add: return "add";
    case Amd64Op::sub: return "sub";
    case Amd64Op::mul: return "mul";
    case Amd64Op::unm: return "unm";
    }
    return "unknown";
}

struct EmitResult {
    bool supported = false;
    std::vector<std::uint8_t> code;
    std::string error;
};

/// Map a bytecode opcode to the emitted subset. Anything else is rejected
/// instead of being lowered approximately.
inline bool map_opcode(ccamr_opcode opcode, Amd64Op& out) noexcept {
    switch (opcode) {
    case CCAMR_OP_ADD: out = Amd64Op::add; return true;
    case CCAMR_OP_SUB: out = Amd64Op::sub; return true;
    case CCAMR_OP_MUL: out = Amd64Op::mul; return true;
    case CCAMR_OP_UNM: out = Amd64Op::unm; return true;
    default: return false;
    }
}

/// Emit a System V AMD64 function `int64_t f(int64_t a, int64_t b)`.
/// All instructions operate on two's-complement bits, so they wrap exactly like
/// Lua 5.4 integers (the machine does not trap on signed overflow; that is a
/// C/C++ *source* rule, which is why VMWeave's signed C bodies are not reused).
inline EmitResult emit(Amd64Op op) {
    EmitResult result;
    result.supported = true;
    // mov rax, rdi
    result.code.insert(result.code.end(), {0x48, 0x89, 0xf8});
    switch (op) {
    case Amd64Op::add:  // add rax, rsi
        result.code.insert(result.code.end(), {0x48, 0x01, 0xf0});
        break;
    case Amd64Op::sub:  // sub rax, rsi
        result.code.insert(result.code.end(), {0x48, 0x29, 0xf0});
        break;
    case Amd64Op::mul:  // imul rax, rsi
        result.code.insert(result.code.end(), {0x48, 0x0f, 0xaf, 0xc6});
        break;
    case Amd64Op::unm:  // neg rax (second argument ignored)
        result.code.insert(result.code.end(), {0x48, 0xf7, 0xd8});
        break;
    }
    result.code.push_back(0xc3);  // ret
    return result;
}

inline EmitResult emit_for_opcode(ccamr_opcode opcode) {
    Amd64Op op = Amd64Op::add;
    if (!map_opcode(opcode, op)) {
        EmitResult result;
        result.error = "opcode is outside the proof-of-concept amd64 subset";
        return result;
    }
    return emit(op);
}

/// Exact expected bytes for the four emitters, for tests and documentation.
inline std::vector<std::uint8_t> expected_bytes(Amd64Op op) {
    return emit(op).code;
}

/// True when this translation unit can allocate and execute W^X pages.
inline bool host_supports_jit() noexcept {
#if defined(__linux__) && (defined(__x86_64__) || defined(__amd64__))
    return true;
#else
    return false;
#endif
}

struct Execution {
    bool ran = false;
    std::int64_t value = 0;
    std::string error;
};

using BinaryFn = std::int64_t (*)(std::int64_t, std::int64_t);

/// Execute emitted code in a W^X mapping: RW while copying, then RX for the
/// call, then unmapped. No page is ever writable and executable at once.
// The generated entry has no Clang function-sanitizer signature.
#if defined(__clang__)
__attribute__((no_sanitize("function")))
#endif
inline Execution execute_binary(const std::vector<std::uint8_t>& code,
                                std::int64_t a, std::int64_t b) {
    Execution out;
#if defined(__linux__) && (defined(__x86_64__) || defined(__amd64__))
    if (code.empty()) {
        out.error = "empty machine code";
        return out;
    }
    const long page = sysconf(_SC_PAGESIZE);
    if (page <= 0) {
        out.error = "cannot determine page size";
        return out;
    }
    const std::size_t size = code.size();
    const std::size_t rounded =
        ((size + static_cast<std::size_t>(page) - 1) /
         static_cast<std::size_t>(page)) * static_cast<std::size_t>(page);
    void* memory = ::mmap(nullptr, rounded, PROT_READ | PROT_WRITE,
                          MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (memory == MAP_FAILED) {
        out.error = "mmap failed";
        return out;
    }
    std::memcpy(memory, code.data(), size);
    if (::mprotect(memory, rounded, PROT_READ | PROT_EXEC) != 0) {
        ::munmap(memory, rounded);
        out.error = "mprotect RX failed";
        return out;
    }
    BinaryFn fn = reinterpret_cast<BinaryFn>(memory);
    out.value = fn(a, b);
    out.ran = true;
    ::munmap(memory, rounded);
#else
    (void)code;
    (void)a;
    (void)b;
    out.error = "W^X amd64 execution is only implemented for Linux x86-64";
#endif
    return out;
}

} // namespace native
} // namespace ccamr
