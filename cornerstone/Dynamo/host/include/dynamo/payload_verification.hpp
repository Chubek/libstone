#ifndef DYNAMO_PAYLOAD_VERIFICATION_HPP
#define DYNAMO_PAYLOAD_VERIFICATION_HPP

// A deliberately narrow implementation-payload proof, not a certificate
// parser. The inputs are the complete x86-64 machine-code function bodies.
//
// Contract: SysV AMD64, two uint32_t arguments in EDI and ESI, uint32_t
// return in EAX. Only the return value and ABI-preserved state are observable;
// arithmetic flags and caller-saved registers are not. Entry has a valid
// readable return address, code is executable and immutable through execution,
// and asynchronous faults, timing and instruction-fetch faults are out of
// scope. Both functions return normally. In particular this is NOT a proof of
// full machine-state equivalence or of a surrounding object file.
//
// Exact accepted instruction bytes (no prefixes or other encodings):
//   89 f8  mov eax, edi       89 f0  mov eax, esi
//   31 c0  xor eax, eax       01 f8  add eax, edi
//   01 f0  add eax, esi       29 f8  sub eax, edi
//   29 f0  sub eax, esi       c3     ret (last byte)
// Every operation writing EAX zero-extends RAX. No other instruction is
// accepted. EAX must be initialized before any read. The decoder derives an
// affine polynomial in Z/(2^32) from the instructions, never a declaration.
// Equal coefficients give a universal algebraic identity for all 2^64 argument
// pairs, not a test sample. Different coefficients have a counterexample at
// (0,0), (1,0) or (0,1), by subtraction in that ring. Unsupported inputs are
// unknown, not proofs or disproofs.
//
// This header is not wired into the strict pipeline. An integrator must pass
// the actual source and target executable bodies, enforce the above contract,
// reject all other artifact types and semantics-only fallbacks, and publish
// exactly the immutable snapshot that was checked (not a mutable buffer,
// stale hash, relocation, object, different entry point or later compilation).

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace dynamo::payload_verification {

enum class Verdict { proved, disproved, unknown };

struct Result {
    Verdict verdict = Verdict::unknown;
    std::string reason;
    // Owned snapshots; the consumer must protect these against mutation.
    std::vector<std::uint8_t> source;
    std::vector<std::uint8_t> target;
};

namespace detail {
struct Affine {
    std::uint32_t x = 0, y = 0, constant = 0;
};

inline bool decode(std::span<const std::uint8_t> code, Affine &out,
                   std::string &why) {
    // Bounds limit work and ensure every possible instruction is examined.
    if (code.empty() || code.size() > 129) {
        why = "empty or oversized function body";
        return false;
    }
    Affine a{};
    bool initialized = false;
    for (std::size_t pc = 0; pc < code.size();) {
        const auto op = code[pc++];
        if (op == 0xc3) {
            if (pc != code.size() || !initialized) {
                why = "return must be last and EAX must be initialized";
                return false;
            }
            out = a;
            return true;
        }
        if (pc == code.size()) {
            why = "truncated instruction";
            return false;
        }
        const auto modrm = code[pc++];
        if (op == 0x89 && (modrm == 0xf8 || modrm == 0xf0)) {
            a = modrm == 0xf8 ? Affine{1, 0, 0} : Affine{0, 1, 0};
            initialized = true;
        } else if (op == 0x31 && modrm == 0xc0) {
            a = {};
            initialized = true;
        } else if ((op == 0x01 || op == 0x29) &&
                   (modrm == 0xf8 || modrm == 0xf0)) {
            if (!initialized) {
                why = "read of uninitialized EAX";
                return false;
            }
            auto &coefficient = modrm == 0xf8 ? a.x : a.y;
            // Unsigned arithmetic is the required modulo 2^32 arithmetic.
            if (op == 0x01) ++coefficient;
            else --coefficient;
        } else {
            why = "unsupported instruction encoding";
            return false;
        }
    }
    why = "missing return";
    return false;
}
} // namespace detail

inline Result verify_x86_64_sysv_u32(
    std::span<const std::uint8_t> source,
    std::span<const std::uint8_t> target) {
    Result result;
    // Check bounds before copying potentially untrusted buffers.
    if (source.size() > 129 || target.size() > 129) {
        result.reason = "oversized function body";
        return result;
    }
    result.source.assign(source.begin(), source.end());
    result.target.assign(target.begin(), target.end());
    detail::Affine a, b;
    std::string why;
    if (!detail::decode(result.source, a, why)) {
        result.reason = "source: " + why;
        return result;
    }
    if (!detail::decode(result.target, b, why)) {
        result.reason = "target: " + why;
        return result;
    }
    if (a.x == b.x && a.y == b.y && a.constant == b.constant) {
        result.verdict = Verdict::proved;
        result.reason = "equal affine functions modulo 2^32 for all inputs";
    } else {
        result.verdict = Verdict::disproved;
        result.reason = "different affine functions modulo 2^32";
    }
    return result;
}
} // namespace dynamo::payload_verification

#endif
