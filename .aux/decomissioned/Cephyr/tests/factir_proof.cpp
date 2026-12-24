// FactIR rewrite-proof harness.
//
// Every identity below is discharged by asking Satie for a counterexample to
// the *negated* identity, bit-blasted at a concrete width. The proof-status
// contract (see docs/PROOFS.md) is:
//
//   proved    : the counterexample query is UNSAT.
//   disproved : the counterexample query is SAT (a concrete counterexample
//               exists; the identity is false at that width).
//   unknown   : the query is UNKNOWN (search budget exhausted, solver gave
//               up, or an unmodelled construct was hit). Unproved.
//
// Only UNSAT may ever be counted as success. UNKNOWN is never a proof, and it
// is never silently upgraded to one.

#include "../FactIR.hpp"

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {

using cephyr::factir::solve_obligation;
using satie::Lit;
using satie::SolveResult;
using satie::SolveStatus;
using satie::theory::Encoder;

enum class ProofStatus { proved, disproved, unknown };

const char *name(ProofStatus status)
{
    switch (status) {
    case ProofStatus::proved: return "proved";
    case ProofStatus::disproved: return "disproved";
    case ProofStatus::unknown: return "unknown";
    }
    return "unknown";
}

// Fail closed: anything that is not an explicit UNSAT is unproved.
ProofStatus classify(const SolveResult &result)
{
    switch (result.status) {
    case SolveStatus::UNSAT: return ProofStatus::proved;
    case SolveStatus::SAT: return ProofStatus::disproved;
    case SolveStatus::UNKNOWN: return ProofStatus::unknown;
    }
    return ProofStatus::unknown;
}

// The single predicate the rest of the compiler may branch on.
bool counts_as_proved(const SolveResult &result)
{
    return result.status == SolveStatus::UNSAT && result.unsatisfiable();
}

// ---------------------------------------------------------------------------
// Bit-blaster helpers. All vectors are little-endian, width == vector size.
// ---------------------------------------------------------------------------

std::vector<Lit> fresh_bits(Encoder &enc, unsigned width)
{
    std::vector<Lit> bits(width);
    for (auto &bit : bits)
        bit = enc.fresh_lit();
    return bits;
}

std::vector<Lit> constant_bits(Encoder &enc, std::uint64_t value, unsigned width)
{
    std::vector<Lit> bits(width);
    for (unsigned i = 0; i < width; ++i)
        bits[i] = ((value >> i) & 1u) ? enc.const_true() : enc.const_false();
    return bits;
}

std::vector<Lit> bit_not(Encoder &, const std::vector<Lit> &a)
{
    std::vector<Lit> result(a.size());
    for (std::size_t i = 0; i < a.size(); ++i)
        result[i] = satie::negate(a[i]);
    return result;
}

std::vector<Lit> bit_and(Encoder &enc, const std::vector<Lit> &a, const std::vector<Lit> &b)
{
    std::vector<Lit> result(a.size());
    for (std::size_t i = 0; i < a.size(); ++i)
        result[i] = enc.land2(a[i], b[i]);
    return result;
}

std::vector<Lit> bit_or(Encoder &enc, const std::vector<Lit> &a, const std::vector<Lit> &b)
{
    std::vector<Lit> result(a.size());
    for (std::size_t i = 0; i < a.size(); ++i)
        result[i] = enc.lor2(a[i], b[i]);
    return result;
}

std::vector<Lit> bit_xor(Encoder &enc, const std::vector<Lit> &a, const std::vector<Lit> &b)
{
    std::vector<Lit> result(a.size());
    for (std::size_t i = 0; i < a.size(); ++i)
        result[i] = enc.lxor2(a[i], b[i]);
    return result;
}

// Modular (wrapping) addition: the carry out is deliberately dropped.
std::vector<Lit> add_mod(Encoder &enc, const std::vector<Lit> &a, const std::vector<Lit> &b)
{
    auto sum = enc.ripple_add(a, b, enc.const_false());
    sum.pop_back();
    return sum;
}

// Logical left shift by a compile-time amount; vacated low bits are zero.
std::vector<Lit> shl_const(Encoder &enc, const std::vector<Lit> &a, unsigned amount)
{
    const auto zero = enc.const_false();
    std::vector<Lit> result(a.size(), zero);
    for (std::size_t i = amount; i < a.size(); ++i)
        result[i] = a[i - amount];
    return result;
}

// Multiply by a compile-time constant via shift-and-add, modulo 2^width.
std::vector<Lit> mul_const(Encoder &enc, const std::vector<Lit> &a, std::uint64_t factor)
{
    const auto zero = enc.const_false();
    std::vector<Lit> accumulator(a.size(), zero);
    for (unsigned shift = 0; shift < 64; ++shift) {
        if (((factor >> shift) & 1u) == 0)
            continue;
        accumulator = add_mod(enc, accumulator, shl_const(enc, a, shift));
    }
    return accumulator;
}

// Assert that a and b differ in at least one bit: the counterexample query.
void assert_differs(Encoder &enc, const std::vector<Lit> &a, const std::vector<Lit> &b)
{
    satie::Clause differs;
    differs.reserve(a.size());
    for (std::size_t i = 0; i < a.size(); ++i)
        differs.push_back(enc.lxor2(a[i], b[i]));
    enc.add_clause(std::move(differs));
}

// ---------------------------------------------------------------------------
// Identity library. Each builder returns the counterexample obligation for
// `lhs == rhs` at the requested width.
// ---------------------------------------------------------------------------

// (x & M) | (x & ~M) == x, with M a half-width mask.
SolveResult prove_mask_split(unsigned width, std::uint64_t budget = 256)
{
    Encoder enc(1);
    const auto x = fresh_bits(enc, width);
    const std::uint64_t mask = width >= 16 ? UINT64_C(0xff) : UINT64_C(0x0f);
    const auto m = constant_bits(enc, mask, width);
    const auto lhs = bit_or(enc, bit_and(enc, x, m), bit_and(enc, x, bit_not(enc, m)));
    assert_differs(enc, lhs, x);
    return solve_obligation(enc, budget);
}

// (x ^ y) ^ y == x
SolveResult prove_xor_cancel(unsigned width, std::uint64_t budget = 256)
{
    Encoder enc(1);
    const auto x = fresh_bits(enc, width);
    const auto y = fresh_bits(enc, width);
    const auto lhs = bit_xor(enc, bit_xor(enc, x, y), y);
    assert_differs(enc, lhs, x);
    return solve_obligation(enc, budget);
}

// (x << 1) == (x + x)
SolveResult prove_shl_one_is_add(unsigned width, std::uint64_t budget = 256)
{
    Encoder enc(1);
    const auto x = fresh_bits(enc, width);
    const auto lhs = shl_const(enc, x, 1);
    const auto rhs = add_mod(enc, x, x);
    assert_differs(enc, lhs, rhs);
    return solve_obligation(enc, budget);
}

// (x * 4) == (x << 2)
SolveResult prove_mul_four_is_shl_two(unsigned width, std::uint64_t budget = 256)
{
    Encoder enc(1);
    const auto x = fresh_bits(enc, width);
    const auto lhs = mul_const(enc, x, 4);
    const auto rhs = shl_const(enc, x, 2);
    assert_differs(enc, lhs, rhs);
    return solve_obligation(enc, budget);
}

struct Witness {
    SolveResult result;
    std::uint64_t x = 0;
    bool extracted = false;
};

// FALSE identity: (x * 4) == (x << 3). Must yield a SAT counterexample.
// The witness is read back out of the model so the test can re-check it with
// ordinary integer arithmetic rather than trusting the solver's verdict.
Witness disprove_mul_four_is_shl_three(unsigned width, std::uint64_t budget = 256)
{
    Encoder enc(1);
    const auto x = fresh_bits(enc, width);
    const auto lhs = mul_const(enc, x, 4);
    const auto rhs = shl_const(enc, x, 3);
    assert_differs(enc, lhs, rhs);
    Witness witness;
    witness.result = solve_obligation(enc, budget);
    if (witness.result.satisfiable()) {
        for (unsigned i = 0; i < width; ++i)
            if (witness.result.assignment.get_literal(x[i]) == satie::Value::TRUE)
                witness.x |= UINT64_C(1) << i;
        witness.extracted = true;
    }
    return witness;
}

// FALSE identity: (x | 0xff) == x. Must yield a SAT counterexample.
SolveResult disprove_or_constant_is_identity(unsigned width, std::uint64_t budget = 256)
{
    Encoder enc(1);
    const auto x = fresh_bits(enc, width);
    const auto lhs = bit_or(enc, x, constant_bits(enc, UINT64_C(0xff), width));
    assert_differs(enc, lhs, x);
    return solve_obligation(enc, budget);
}

// ---------------------------------------------------------------------------
// Runner
// ---------------------------------------------------------------------------

struct Case {
    const char *label;
    ProofStatus expected;
    SolveResult result;
};

std::size_t proved = 0, disproved = 0, unknown = 0;
std::vector<std::string> failures;

void record(const char *label, ProofStatus expected, const SolveResult &result)
{
    const auto actual = classify(result);
    const bool ok = actual == expected;
    // The contract: only an explicit UNSAT counts as proved, and a non-UNSAT
    // answer may never be reported as a proof.
    const bool contract_ok = (actual == ProofStatus::proved) == counts_as_proved(result);
    std::cout << (ok && contract_ok ? "[ ok ] " : "[FAIL] ") << label << ": "
              << name(actual) << " (expected " << name(expected) << ")\n";
    switch (actual) {
    case ProofStatus::proved: ++proved; break;
    case ProofStatus::disproved: ++disproved; break;
    case ProofStatus::unknown: ++unknown; break;
    }
    if (!ok)
        failures.emplace_back(std::string(label) + ": got " + name(actual) +
                              ", expected " + name(expected));
    if (!contract_ok)
        failures.emplace_back(std::string(label) +
                              ": proof-status contract violated (non-UNSAT counted as proved)");
}

// The pre-existing FactIR identities, unchanged in substance.
bool known_bits_proof_inputs()
{
    using cephyr::factir::function_known_bits;
    using cephyr::factir::Bits;
    const ArchonMIRType types[] = {
        ARCHON_MIR_I64, ARCHON_MIR_I64, ARCHON_MIR_I64, ARCHON_MIR_I64,
        ARCHON_MIR_I64, ARCHON_MIR_I64
    };
    const ArchonValue initial = 1, parameter = 2, backedge = 5;
    const ArchonMIRInst entry[] = {{ARCHON_MIR_CONST, initial, ARCHON_MIR_NONE,
        ARCHON_MIR_NONE, 8, nullptr, nullptr, 0}};
    // The backedge OR has the same constant on the first run, but "partial"
    // case with the unknown ABI input can also produce other high/low bits.
    ArchonMIRInst loop[] = {
        {ARCHON_MIR_CONST, 3, ARCHON_MIR_NONE, ARCHON_MIR_NONE, 0, nullptr, nullptr, 0},
        {ARCHON_MIR_OR, 4, 3, initial, 0, nullptr, nullptr, 0},
        {ARCHON_MIR_COPY, backedge, 4, ARCHON_MIR_NONE, 0, nullptr, nullptr, 0},
    };
    ArchonMIRBlock blocks[] = {
        {nullptr, 0, entry, 1, {ARCHON_MIR_BR, ARCHON_MIR_NONE, {1, &initial, 1}, {}}},
        {&parameter, 1, loop, 3, {ARCHON_MIR_CBR, 0, {1, &backedge, 1}, {2, nullptr, 0}}},
        {nullptr, 0, nullptr, 0, {ARCHON_MIR_RETURN, parameter, {}, {}}},
    };
    const ArchonMIRFunction fn{"phi", ARCHON_MIR_I64, types, 6, 1, blocks, 3, nullptr, 0};
    const auto exact = function_known_bits(fn)[parameter];
    loop[1].a = 0;
    const auto partial = function_known_bits(fn)[parameter];
    loop[1].a = 3;
    loop[1].op = ARCHON_MIR_MUL_CHECKED_S;
    const auto unmodeled = function_known_bits(fn)[parameter];
    return exact.all_known(UINT64_MAX) && exact.one == 8 &&
           !partial.all_known(UINT64_MAX) && partial.zero == 0 && partial.one == 8 &&
           unmodeled.zero == 0 && unmodeled.one == 0;
}

} // namespace

int main()
{
    using cephyr::factir::prove_add_constant;
    using cephyr::factir::prove_boolize;

    // --- pre-existing FactIR identities -----------------------------------
    record("factir.add_zero_i64", ProofStatus::proved, prove_add_constant(0));
    record("factir.add_nonzero_i64", ProofStatus::disproved, prove_add_constant(1));
    record("factir.add_zero_i64_starved_budget", ProofStatus::unknown,
           prove_add_constant(0, 1));
    record("factir.boolize_canonical_i64", ProofStatus::proved, prove_boolize(~UINT64_C(1)));
    record("factir.boolize_noncanonical_i64", ProofStatus::disproved,
           prove_boolize(~UINT64_C(3)));

    // --- new verified identities at several supported widths --------------
    for (unsigned width : {8u, 16u, 32u, 64u}) {
        const auto suffix = "_i" + std::to_string(width);
        record(("mask_split" + suffix).c_str(), ProofStatus::proved, prove_mask_split(width));
        record(("xor_cancel" + suffix).c_str(), ProofStatus::proved, prove_xor_cancel(width, 4096));
        record(("shl_one_is_add" + suffix).c_str(), ProofStatus::proved,
               prove_shl_one_is_add(width));
        record(("mul_four_is_shl_two" + suffix).c_str(), ProofStatus::proved,
               prove_mul_four_is_shl_two(width));
    }

    // --- identities that must be reported disproved -----------------------
    const auto false_case = disprove_mul_four_is_shl_three(64);
    record("mul_four_is_shl_three_i64", ProofStatus::disproved, false_case.result);
    // A SAT verdict is only meaningful if the model really refutes the
    // identity. Re-check the extracted witness with plain arithmetic.
    if (false_case.result.satisfiable()) {
        if (!false_case.extracted) {
            failures.emplace_back("mul_four_is_shl_three_i64: SAT without an extractable model");
        } else if ((false_case.x * 4) == (false_case.x << 3)) {
            failures.emplace_back("mul_four_is_shl_three_i64: reported counterexample does not refute");
        } else {
            std::cout << "[ ok ] mul_four_is_shl_three_i64 counterexample x=" << false_case.x
                      << " (x*4=" << (false_case.x * 4) << ", x<<3=" << (false_case.x << 3)
                      << ")\n";
        }
    }
    record("or_constant_is_identity_i16", ProofStatus::disproved,
           disprove_or_constant_is_identity(16));

    // --- exhausted budget must be reported unproved -----------------------
    record("mul_four_is_shl_two_i64_starved_budget", ProofStatus::unknown,
           prove_mul_four_is_shl_two(64, 1));

    // Budget sensitivity: the same true identity is UNKNOWN under a tight
    // conflict budget and proved under a generous one. UNKNOWN describes the
    // search, not the identity, so it must never be reported as a proof.
    {
        const auto tight = prove_xor_cancel(64, 256);
        const auto generous = prove_xor_cancel(64, 4096);
        std::cout << "[info] xor_cancel_i64 at budget 256: " << name(classify(tight))
                  << ", at budget 4096: " << name(classify(generous)) << '\n';
        if (counts_as_proved(tight) != (tight.status == SolveStatus::UNSAT)) {
            failures.emplace_back("budget-sensitivity: tight-budget answer miscounted as proved");
        }
        if (!counts_as_proved(generous)) {
            failures.emplace_back("budget-sensitivity: generous budget did not prove xor_cancel_i64");
        }
    }

    // --- pre-existing known-bits loop-join test ---------------------------
    if (!known_bits_proof_inputs()) {
        std::cerr << "FactIR loop join did not distinguish exact, partial, and unmodeled bits\n";
        return 1;
    }

    std::cout << "proof status: proved=" << proved << " disproved=" << disproved
              << " unknown=" << unknown << '\n';

    if (!failures.empty()) {
        for (const auto &failure : failures)
            std::cerr << failure << '\n';
        return 1;
    }
    return 0;
}
