#ifndef DYNAMO_PROOF_ENGINE_HPP
#define DYNAMO_PROOF_ENGINE_HPP

// ===========================================================================
// Dynamo A06 — proof facet and generic translation-validation infrastructure.
//
// Header-only; depends ONLY on <dynamo/semantic.hpp> (the frozen canonical
// model). Protocol: dynamo.semantic-model/v1. Everything lives in the distinct
// namespace dynamo::sem::a06 so it can be included alongside every other
// agent's header without ODR collisions.
//
// Design / truth rules (instructions 38-42, 73, 77, 78, 79):
//
//  * SMT-LIB2 obligations are derived directly from canonical SemExpr semantics:
//    modular integers via QF_BV, control flow via ite (Select), comparisons,
//    explicit width coercions, and an explicitly modelled memory (an SMT Array
//    read with `select`). Effectful/trapping/undefined state transforms that a
//    pure bitvector/array term cannot represent faithfully are REJECTED with a
//    typed UnsupportedSemantics error rather than silently approximated.
//
//  * Verdict classification is the strongly typed dynamo::sem::Verdict. The
//    CRITICAL fix (instruction 73): a `sat` result under an `expect:sat`
//    obligation is a WITNESS, not a proof of validity, and is NEVER Proved or
//    Certified. Solver unknown/timeout/error, a malformed/tampered certificate,
//    and unsupported semantics are NEVER proof-grade (instruction 77).
//
//  * prove_equivalence never claims a proof without discharge. The only
//    proof-grade result is a SOUND structural-reflexivity fast path that emits
//    a versioned, independently checkable Certificate. Non-reflexive pairs
//    produce the SMT-LIB2 obligation text and an honest Unknown verdict.
//
//  * Verification is compositional/local/region-based (instruction 79): the
//    obligation builder decomposes a Seq into per-region local obligations and
//    never expands a whole program into one giant formula.
//
//  * Bindings (documented in contracts/A06-interface.md; NOT reimplemented):
//    - headstone/SMTLIB2 : bounded SMT discharge backend (trust: checked).
//    - novostone/PCC     : proof-carrying-code certificate format / independent
//                          replay (trust: checked). Certificates here are
//                          versioned and independently_checkable().
// ===========================================================================

#include <dynamo/semantic.hpp>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <functional>
#include <map>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dynamo {
namespace sem {
namespace a06 {

// ---------------------------------------------------------------------------
// 0. Public types and exceptions
// ---------------------------------------------------------------------------

// Thrown when a SemExpr contains a construct whose canonical semantics
// (traps, undefined/poison, effects, state threading, calls, division-by-zero
// traps) cannot be faithfully captured by a pure QF_BV / QF_AUFBV term. We
// refuse to approximate (instruction 77/86).
struct UnsupportedSemantics : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// A translation-validation / equivalence obligation. `expect` is either
//  "unsat" : negated-goal convention; `unsat` discharges the validity claim.
//  "sat"   : satisfiability query; a `sat` result is only a witness.
struct Obligation {
    std::string name;
    SemExpr lhs;
    SemExpr rhs;
    std::vector<std::string> assumptions; // SMT-LIB2 Boolean terms
    std::string expect = "unsat";         // "unsat" | "sat"
};

struct ProofOutcome {
    Verdict verdict = Verdict::Unknown;
    std::string discharge;       // solver/discharge description OR obligation text
    Certificate certificate;     // versioned, independently checkable (proof path)
    std::string detail;          // human-readable explanation / modelling notes
};

// Interchangeable solver interface (instruction 38-42). The standalone module
// never invokes a process; a host binds a concrete backend. Keeping this as a
// pure result ingest keeps headstone/SMTLIB2 pluggable and preserves it as the
// supported backend via adapters/proof.cpp.
struct SolverResult {
    std::string solver_result; // "sat" | "unsat" | "unknown" | "timeout" | "error" | ""
    std::string cert_status = "none"; // "none"|"certified"|"valid"|"malformed"|"tampered"|"missing"|"invalid"
    std::string model;          // optional witness/counterexample text
};

// ---------------------------------------------------------------------------
// 1. Corrected verdict truth table (the core fix, instruction 73)
// ---------------------------------------------------------------------------
//
// Truth table (solver_result, expect, has_assumptions, cert_status) -> Verdict:
//
//   solver_result in {unknown, timeout, error, ""}      -> Unknown   (NEVER proved)
//   cert_status in {malformed, tampered, missing,
//                   invalid}                           -> Error      (NEVER proved)
//
//   expect == "unsat" (negated-goal / validity):
//     "sat"   -> Disproved (counterexample)
//     "unsat" -> certified && !assumptions ? Certified
//                : assumptions ? TrustedAssumption : Proved
//
//   expect == "sat" (satisfiability):
//     "sat"   -> Disproved  (a WITNESS, not validity; NEVER Proved/Certified)
//     "unsat" -> Disproved  (no witness exists)
//     A certificate can NEVER turn a satisfiability witness into a proof.
//
//   otherwise -> Unknown (conservative).
//
inline Verdict classify_check(std::string_view solver_result,
                              std::string_view expect,
                              bool has_assumptions,
                              std::string_view cert_status) {
    // (0) Invalid, tampered or missing certificates are never proof-grade.
    if (cert_status == "malformed" || cert_status == "tampered" ||
        cert_status == "missing" || cert_status == "invalid")
        return Verdict::Error;

    // (1) A definitive solver answer is required. Anything else is Unknown.
    //     This covers "unknown", "timeout", "error", "" and any unrecognised
    //     token: a timeout or solver-unknown must never be promoted to proved.
    if (solver_result != "sat" && solver_result != "unsat")
        return Verdict::Unknown;

    const bool certified =
        (cert_status == "certified" || cert_status == "valid");

    if (expect == "unsat") {
        // A `sat` here is a concrete counterexample / refutation.
        if (solver_result == "sat")
            return Verdict::Disproved;
        // `unsat` genuinely discharges the negated goal (validity holds).
        // A valid certificate upgrades the discharge to Certified, but only
        // when there are no undischarged declared assumptions.
        if (certified && !has_assumptions)
            return Verdict::Certified;
        return has_assumptions ? Verdict::TrustedAssumption : Verdict::Proved;
    }

    if (expect == "sat") {
        // Satisfiability of a goal establishes only that SOME model exists; it
        // is NOT validity of the original equivalence claim. For an
        // equivalence obligation, a `sat` result is a concrete witness that
        // the two terms differ (a counterexample), and `unsat` means no such
        // witness exists. Neither outcome is a proof of validity, so neither
        // is ever Proved or Certified. cert_status/assumptions cannot change
        // that: a certificate cannot certify a satisfiability witness as a
        // universal proof.
        (void)certified;
        (void)has_assumptions;
        return Verdict::Disproved;
    }

    // Unrecognised expectation: conservative.
    return Verdict::Unknown;
}

// Convenience: classify a structured solver ingest for an Obligation.
inline Verdict classify(const Obligation &o, const SolverResult &r) {
    return classify_check(r.solver_result, o.expect,
                          !o.assumptions.empty(), r.cert_status);
}

// A certificate is proof-grade ONLY if it is BOTH independently checkable AND
// carries a proof-grade verdict. The frozen Certificate::is_proof() inspects
// only the verdict, so a tampered/malformed certificate with a Certified
// verdict would otherwise be mistakenly trusted. Consumers MUST gate on this
// combined predicate (instruction 77: never accept a malformed/tampered
// certificate as a successful proof) instead of is_proof() alone.
inline bool certificate_is_proof_grade(const Certificate &c) {
    return c.independently_checkable() && c.is_proof();
}

// ---------------------------------------------------------------------------
// 2. SMT-LIB2 term / obligation derivation from canonical SemExpr
// ---------------------------------------------------------------------------
namespace detail {

// Deterministic, collision-avoiding SMT symbol for a variable name.
inline std::string smt_symbol(std::string_view name) {
    static const char *kHex = "0123456789ABCDEF";
    std::string r = "v_";
    for (unsigned char c : name) {
        // Escape '_' as well: otherwise an escaped byte such as '-' (_2D)
        // collides with the literal name "_2D". Use ASCII explicitly so the
        // generated simple symbol is valid and stable regardless of locale.
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9')) {
            r += static_cast<char>(c);
        } else {
            r += '_';
            r += kHex[(c >> 4) & 0xF];
            r += kHex[c & 0xF];
        }
    }
    return r;
}

// Obligation names are diagnostic text, not SMT-LIB commands. Keep arbitrary
// control bytes from terminating a comment and injecting solver assertions.
inline std::string smt_comment(std::string_view text) {
    std::string result;
    for (unsigned char c : text)
        result += (c < 0x20 || c == 0x7f) ? ' ' : static_cast<char>(c);
    return result;
}

inline void require_bv_width(unsigned w) {
    if (w == 0 || w > 64)
        throw UnsupportedSemantics(
            "bitvector width out of the canonical model range (1..64): " +
            std::to_string(w));
}

// Coerce a already-emitted bitvector term from one width to another, mirroring
// the canonical model's modular width handling (zero-extend when growing,
// extract low bits when shrinking).
inline std::string coerce(const std::string &term, unsigned from, unsigned to) {
    require_bv_width(from);
    require_bv_width(to);
    if (from == to) return term;
    if (to > from)
        return "((_ zero_extend " + std::to_string(to - from) + ") " + term + ")";
    return "((_ extract " + std::to_string(to - 1) + " 0) " + term + ")";
}

// The explicitly modelled memory sort: a byte-addressed array over 64-bit
// addresses. Declared once by the obligation builder.
inline constexpr const char *kMemorySymbol = "|dynamo_mem|";
inline constexpr unsigned kMemAddrWidth = 64;
inline constexpr unsigned kMemByteWidth = 8;

inline std::string mem_sort() {
    return "(Array (_ BitVec " + std::to_string(kMemAddrWidth) + ") (_ BitVec " +
           std::to_string(kMemByteWidth) + "))";
}

// Emit a BitVec-sorted term for a pure expression. Throws UnsupportedSemantics
// for constructs that cannot be faithfully modelled (effects/traps/undefined).
inline std::string emit_bv(const SemExpr &e);

// ---------------------------------------------------------------------------
// 2.1 Definedness-aware encoding core (normative: docs/17 §2-§7)
// ---------------------------------------------------------------------------
//
// `Encoded` carries BOTH halves of the faithful encoding of one expression:
//
//   * `value`   : a BitVec term of exactly `width` bits. Where the canonical
//                 semantics is UNDEFINED the value is arbitrary and is NEVER
//                 observed, because callers conjoin `defined`.
//   * `defined` : a Bool term that is true exactly when `eval()` (docs/17 §7)
//                 yields a bit pattern for this expression: every operand is
//                 defined and no trap occurs on the *executed* path. It is the
//                 literal `true` when the expression is unconditionally total.
//
// Why both halves are required: docs/17 §6 makes division/remainder by zero a
// TRAP (undefined), and SMT-LIB bvudiv/bvurem are total ((bvudiv s 0) is
// all-ones, (bvurem s 0) is s). A single total term would therefore silently
// change behaviour. `value` uses bvudiv/bvurem/bvsdiv/bvsrem only underneath
// the emitted `defined` condition; SMT-LIB defines bvsdiv(min,-1) = min and
// bvsrem(min,-1) = 0, which is exactly the normative two's-complement
// wraparound of docs/17 §6 (verified against z3).
struct Encoded {
    std::string value;             // BitVec-sorted term, `width` bits
    std::string defined = "true";  // Bool-sorted definedness predicate
    unsigned width = 0;            // width of `value`
};

inline std::string bv_lit(std::uint64_t v, unsigned w) {
    return "(_ bv" + std::to_string(v) + " " + std::to_string(w) + ")";
}

inline std::string bool_and(const std::string &a, const std::string &b) {
    if (a == "true") return b;
    if (b == "true") return a;
    return "(and " + a + " " + b + ")";
}

inline std::string bool_ands(const std::vector<std::string> &xs) {
    std::string r = "true";
    for (const auto &x : xs)
        if (!x.empty() && x != r) r = bool_and(r, x);
    return r;
}

// Emit BOTH the value and the definedness predicate for an expression.
// `guarded == false` is the legacy strict mode: a TOTAL QF_BV/AUFBV term is
// requested, so trapping division/remainder is rejected (a total term cannot
// represent a trap). `guarded == true` is the faithful mode: division emits
// its divisor!=0 condition and reports it through `defined`.
//
// Semantics mirrored from docs/17 (never copied from eval()'s code paths):
//   §2 modular arithmetic at the node width (operands masked, results masked);
//   §3 comparisons at the OPERAND width max(arg0.width, arg1.width);
//   §4 zext = zero-extension from the source width, sext = real sign-extension,
//      trunc/bitcast = low destination bits;
//   §5 saturating shift amounts: s >= w yields 0 / sign-fill;
//   §6 udiv/urem/sdiv/srem trap on a zero divisor; signed min/-1 wraps;
//   §7 Undef/Poison/traps propagate undefinedness, so those constructs are
//      rejected rather than approximated.
inline Encoded encode_expr(const SemExpr &e, bool guarded) {
    // Constructs whose canonical semantics is a MACHINE-STATE effect (a trap
    // flag, a state slot, a call frame) rather than a value. These cannot be
    // faithfully turned into a term even with definedness conditions, so they
    // are rejected explicitly: an explicit conservative outcome, never an
    // approximation.
    switch (e.op) {
    case Op::Store: case Op::StateRead: case Op::StateWrite:
    case Op::Seq: case Op::Parallel: case Op::Trap: case Op::Undef:
    case Op::Poison: case Op::Freeze: case Op::Call:
        throw UnsupportedSemantics(
            std::string("op '") + std::string(op_name(e.op)) +
            "' has effects/traps/undefinedness/state that cannot be faithfully "
            "modelled as a pure QF_BV/AUFBV term" +
            (guarded ? " even with explicit definedness conditions (a trap or a"
                       " state write is a machine-state effect, not a value"
                       " predicate)" : "") +
            "; use a compositional region rule");
    default:
        break;
    }

    // Every remaining op yields a bitvector, so the OPERATION width must be
    // inside the canonical model range (docs/17 §1/§15: 1 <= width <= 64). For
    // a value node the operation width is the node's declared width; this is
    // the same shared helper the evaluators call, so the encoder cannot drift.
    require_bv_width(sem::operation_width(e));
    const unsigned W = sem::operation_width(e);

    auto enc = [&](std::size_t i) -> Encoded {
        if (i >= e.args.size())
            throw UnsupportedSemantics(
                "malformed node '" + std::string(op_name(e.op)) +
                "': missing argument " + std::to_string(i));
        return encode_expr(e.args[i], guarded);
    };

    switch (e.op) {
    case Op::Const: {
        // Modular literal: mask the immediate to the node width.
        const std::uint64_t v =
            static_cast<std::uint64_t>(e.imm) & mask_of(e.width);
        return Encoded{bv_lit(v, e.width), "true", e.width};
    }
    case Op::Var:
        return Encoded{smt_symbol(e.name), "true", e.width};

    // Modular integer / bitwise arithmetic (QF_BV, docs/17 §2). Operands are
    // coerced to the node's result width, mirroring the canonical masking.
    case Op::Add: case Op::Sub: case Op::Mul:
    case Op::And: case Op::Or: case Op::Xor: {
        const Encoded a = enc(0);
        const Encoded b = enc(1);
        const char *f = "bvadd";
        switch (e.op) {
        case Op::Add: f = "bvadd"; break;
        case Op::Sub: f = "bvsub"; break;
        case Op::Mul: f = "bvmul"; break;
        case Op::And: f = "bvand"; break;
        case Op::Or:  f = "bvor";  break;
        default:      f = "bvxor"; break;
        }
        Encoded r;
        r.value = std::string("(") + f + " " + coerce(a.value, a.width, W) +
                  " " + coerce(b.value, b.width, W) + ")";
        r.defined = bool_and(a.defined, b.defined);
        r.width = W;
        return r;
    }

    // Shifts with the NORMATIVE saturating shift amount (docs/17 §5, §15): the
    // amount is the second operand CONVERTED to the operation width `W` by the
    // same modular rule as every other operand (`sem::convert_to_width`, i.e.
    // `raw mod 2^W`); `sem::shift_amount` is that rule's value-level form and
    // `coerce` below is its SMT image. `s >= W` saturates (0 for shl/lshr,
    // sign-fill for ashr). The saturation is an explicit `ite` so the encoding
    // states the rule instead of relying on a reader knowing that SMT-LIB
    // shifts happen to saturate too.
    case Op::Shl: case Op::LShr: case Op::AShr: {
        const Encoded a = enc(0);
        const Encoded b = enc(1);
        // W is `operation_width(e)` (the node's declared width); the amount
        // operand is converted to it below, never read at its own width and
        // never taken modulo W (`coerce` == sem::convert_to_width in SMT).
        const std::string av = coerce(a.value, a.width, W);
        const std::string bv = coerce(b.value, b.width, W);
        const std::string saturated = "(bvuge " + bv + " " + bv_lit(W, W) + ")";
        std::string val;
        if (e.op == Op::Shl) {
            val = "(ite " + saturated + " " + bv_lit(0, W) + " (bvshl " + av +
                  " " + bv + "))";
        } else if (e.op == Op::LShr) {
            val = "(ite " + saturated + " " + bv_lit(0, W) + " (bvlshr " + av +
                  " " + bv + "))";
        } else {
            const std::string sign =
                "(= ((_ extract " + std::to_string(W - 1) + " " +
                std::to_string(W - 1) + ") " + av + ") #b1)";
            const std::string fill = "(ite " + sign + " " + bv_lit(mask_of(W), W) +
                                     " " + bv_lit(0, W) + ")";
            val = "(ite " + saturated + " " + fill + " (bvashr " + av + " " + bv +
                  "))";
        }
        return Encoded{val, bool_and(a.defined, b.defined), W};
    }

    // Division / remainder (docs/17 §6). A zero divisor TRAPS => undefined.
    // In strict mode we must refuse (a total term would change behaviour); in
    // guarded mode we emit the divisor!=0 definedness condition alongside the
    // SMT-LIB operation whose signed overflow case is normative (min/-1 wraps).
    case Op::UDiv: case Op::URem: case Op::SDiv: case Op::SRem: {
        if (!guarded)
            throw UnsupportedSemantics(
                "division/remainder trap on a zero divisor in canonical "
                "semantics; QF_BV division is total and would silently change "
                "behaviour");
        const Encoded a = enc(0);
        const Encoded b = enc(1);
        const std::string av = coerce(a.value, a.width, W);
        const std::string bv = coerce(b.value, b.width, W);
        const char *f = "bvudiv";
        switch (e.op) {
        case Op::UDiv: f = "bvudiv"; break;
        case Op::URem: f = "bvurem"; break;
        case Op::SDiv: f = "bvsdiv"; break;
        default:       f = "bvsrem"; break;
        }
        Encoded r;
        r.value = std::string("(") + f + " " + av + " " + bv + ")";
        r.defined = bool_ands({a.defined, b.defined,
                               "(distinct " + bv + " " + bv_lit(0, W) + ")"});
        r.width = W;
        return r;
    }

    case Op::Not: {
        const Encoded a = enc(0);
        return Encoded{"(bvnot " + coerce(a.value, a.width, W) + ")", a.defined, W};
    }
    case Op::Neg: {
        const Encoded a = enc(0);
        return Encoded{"(bvneg " + coerce(a.value, a.width, W) + ")", a.defined, W};
    }

    // Comparisons (docs/17 §3): compare at the OPERAND width
    // ow = max(arg0.width, arg1.width), NEVER at the predicate result width.
    // Signed comparisons interpret the two's-complement value at ow (which is
    // what sign-extending both operands to 64 bits computes). The predicate is
    // bit 1/0 zero-extended to the node's declared result width.
    case Op::Eq: case Op::Ne: case Op::ULT: case Op::ULE: case Op::UGT:
    case Op::UGE: case Op::SLT: case Op::SLE: case Op::SGT: case Op::SGE: {
        const Encoded a = enc(0);
        const Encoded b = enc(1);
        // Shared §3 rule (same helper the evaluators call); `a.width`/`b.width`
        // are the encoded operand widths and must agree with the AST.
        const unsigned ow = sem::compare_operand_width(e);
        require_bv_width(ow);
        const std::string as = coerce(a.value, a.width, ow);
        const std::string bs = coerce(b.value, b.width, ow);
        std::string cmp;
        switch (e.op) {
        case Op::Eq:  cmp = "(= " + as + " " + bs + ")"; break;
        case Op::Ne:  cmp = "(distinct " + as + " " + bs + ")"; break;
        case Op::ULT: cmp = "(bvult " + as + " " + bs + ")"; break;
        case Op::ULE: cmp = "(bvule " + as + " " + bs + ")"; break;
        case Op::UGT: cmp = "(bvugt " + as + " " + bs + ")"; break;
        case Op::UGE: cmp = "(bvuge " + as + " " + bs + ")"; break;
        case Op::SLT: cmp = "(bvslt " + as + " " + bs + ")"; break;
        case Op::SLE: cmp = "(bvsle " + as + " " + bs + ")"; break;
        case Op::SGT: cmp = "(bvsgt " + as + " " + bs + ")"; break;
        default:      cmp = "(bvsge " + as + " " + bs + ")"; break;
        }
        return Encoded{"(ite " + cmp + " " + bv_lit(1, W) + " " + bv_lit(0, W) +
                           ")",
                       bool_and(a.defined, b.defined), W};
    }

    // Control flow via ite. docs/17 §7: a condition is TRUE iff it is
    // NON-ZERO (eval tests `c.value.bits ? 1 : 2`), not merely equal to 1.
    // Only the SELECTED branch is required to be defined.
    case Op::Select: {
        const Encoded c = enc(0);
        const Encoded t = enc(1);
        const Encoded f = enc(2);
        require_bv_width(c.width);
        const std::string cond =
            "(distinct " + c.value + " " + bv_lit(0, c.width) + ")";
        const std::string branch_defined =
            (t.defined == "true" && f.defined == "true")
                ? std::string("true")
                : "(ite " + cond + " " + t.defined + " " + f.defined + ")";
        Encoded r;
        r.value = "(ite " + cond + " " + coerce(t.value, t.width, W) + " " +
                  coerce(f.value, f.width, W) + ")";
        r.defined = bool_and(c.defined, branch_defined);
        r.width = W;
        return r;
    }

    // Width transformations (docs/17 §4). zext keeps the source's low bits and
    // zeros above them; sext is a GENUINE sign extension from the source width;
    // trunc/bitcast keep the low destination-width bits.
    case Op::Zext: case Op::Trunc: case Op::Bitcast: {
        const Encoded a = enc(0);
        return Encoded{coerce(a.value, a.width, W), a.defined, W};
    }
    case Op::Sext: {
        const Encoded a = enc(0);
        std::string v;
        if (W == a.width) {
            v = a.value;
        } else if (W > a.width) {
            v = "((_ sign_extend " + std::to_string(W - a.width) + ") " +
                a.value + ")";
        } else {
            v = "((_ extract " + std::to_string(W - 1) + " 0) " + a.value + ")";
        }
        return Encoded{v, a.defined, W};
    }

    // Explicitly modelled memory READ (QF_AUFBV array, select). `dynamo_mem` is
    // an unconstrained byte-addressed array, which is the faithful abstraction
    // of an ARBITRARY pre-state memory (docs/17 §8: each address has a stable
    // byte, loads of the same address agree). A wider load would require
    // assembling consecutive bytes (endianness + addressing-mode effects), so
    // only 8-bit loads are admitted; anything else is rejected, not guessed.
    case Op::Load: {
        if (e.width != kMemByteWidth)
            throw UnsupportedSemantics(
                "Load width != 8 cannot be modelled without approximating "
                "byte assembly/endianness");
        const Encoded a = enc(0);
        const std::string addr = coerce(a.value, a.width, kMemAddrWidth);
        return Encoded{"(select " + std::string(kMemorySymbol) + " " + addr + ")",
                       a.defined, e.width};
    }

    default:
        break;
    }
    throw UnsupportedSemantics("unhandled expression op");
}

inline std::string emit_bv(const SemExpr &e) {
    return encode_expr(e, /*guarded=*/false).value;
}

// Collect free variables (name -> width) from an expression, deterministically
// (sorted by name). Used to emit (declare-const ...) forms.
inline void collect_vars(const SemExpr &e, std::map<std::string, unsigned> &out) {
    if (e.op == Op::Var) {
        auto it = out.find(e.name);
        if (it == out.end()) out.emplace(e.name, e.width);
        else if (it->second != e.width)
            throw UnsupportedSemantics(
                "variable '" + e.name + "' used at inconsistent widths");
        return;
    }
    for (const auto &a : e.args) collect_vars(a, out);
}
inline std::map<std::string, unsigned> free_variables(const SemExpr &e) {
    std::map<std::string, unsigned> m;
    collect_vars(e, m);
    return m;
}

inline bool has_memory(const SemExpr &e) {
    if (e.op == Op::Load || e.op == Op::Store) return true;
    for (const auto &a : e.args) if (has_memory(a)) return true;
    return false;
}

// Whether the expression can be faithfully translated to a pure QF_BV/AUFBV
// term. Public helper (exposed below as supported_for_smt).
inline bool supported(const SemExpr &e) {
    try {
        (void)emit_bv(e);
        return true;
    } catch (const UnsupportedSemantics &) {
        return false;
    }
}

} // namespace detail

// to_smtlib2: a QF_BV (or QF_AUFBV) bitvector TERM for a pure SemExpr.
// Callers declare the referenced variables / memory (see obligation builder).
// Throws UnsupportedSemantics for constructs that cannot be modelled faithfully.
//
// IMPORTANT (faithfulness): this function's contract is a TOTAL term, so it
// MUST reject trapping division/remainder (docs/17 §6) instead of letting
// SMT-LIB's total bvudiv/bvurem silently change behaviour. For such
// expressions use encode_term() / obligation_to_smtlib2_conditional(), which
// emit the explicit `defined` (non-zero-divisor) condition alongside the value.
inline std::string to_smtlib2(const SemExpr &e) {
    return detail::emit_bv(e);
}

// Whether to_smtlib2(e) will succeed (does not throw).
inline bool supported_for_smt(const SemExpr &e) {
    return detail::supported(e);
}

// Free variables (name -> width) referenced by an expression.
inline std::map<std::string, unsigned> free_variables(const SemExpr &e) {
    return detail::free_variables(e);
}

// ---------------------------------------------------------------------------
// 2b. Definedness-conditional encoding (ADDITIVE; normative: docs/17 §5-§7)
// ---------------------------------------------------------------------------
//
// Why this exists. `to_smtlib2` returns a TOTAL QF_BV/AUFBV term, so it MUST
// reject trapping division/remainder (docs/17 §6). A caller that wants to
// encode such an expression faithfully — without approximating it — uses the
// pair below: the value term AND the Bool condition under which the canonical
// evaluator produces that value at all. The pair is the normative "partial
// term": (defined => value is the docs/17 result).
//
// The three encodings that are easy to get wrong, and are normative here:
//   * comparisons compare at the OPERAND width, never at the 1-bit result
//     width (docs/17 §3);
//   * sign extension is a REAL sign extension from the source width (§4);
//   * shift amounts SATURATE at the operation width (§5), encoded as an
//     explicit `ite`, and a Select condition is true iff NON-ZERO (§7).
struct EncodedTerm {
    std::string value;             // BitVec-sorted term of `width` bits
    std::string defined = "true";  // Bool-sorted definedness/partiality guard
    unsigned width = 0;
    bool conditional() const { return defined != "true"; }
};

// Defined below (section 3); forward-declared so the conditional builder can
// reuse the vetted legacy script verbatim for unconditional expressions.
inline std::string obligation_to_smtlib2(const Obligation &o);

// Encode an expression faithfully, emitting explicit definedness conditions for
// trapping division/remainder. Throws UnsupportedSemantics (never approximates)
// for state/effect/undefined constructs: Store, StateRead, StateWrite, Seq,
// Parallel, Trap, Undef, Poison, Freeze, Call and non-8-bit Loads.
inline EncodedTerm encode_term(const SemExpr &e) {
    const detail::Encoded r = detail::encode_expr(e, /*guarded=*/true);
    EncodedTerm t;
    t.value = r.value;
    t.defined = r.defined;
    t.width = r.width;
    return t;
}

// Whether encode_term(e) succeeds (throws only UnsupportedSemantics).
inline bool supported_for_smt_conditional(const SemExpr &e) {
    try {
        (void)encode_term(e);
        return true;
    } catch (const UnsupportedSemantics &) {
        return false;
    }
}

// A complete SMT-LIB2 script plus the sub-terms that were emitted, so a caller
// can inspect (and independently re-check) what was claimed.
struct ConditionalScript {
    std::string script;
    std::string lhs_value;
    std::string rhs_value;
    std::string lhs_defined = "true";
    std::string rhs_defined = "true";
    bool conditional = false;   // a non-trivial definedness condition was used
    std::string logic = "QF_BV";
};

namespace detail {

// The SMT-LIB logic needed for a pair of expressions.
inline std::string logic_for(const SemExpr &a, const SemExpr &b) {
    return (has_memory(a) || has_memory(b)) ? "QF_AUFBV" : "QF_BV";
}

// Declare every free variable (deterministic order) and the memory array when
// needed. Call AFTER (set-logic ...), as the SMT-LIB standard requires.
inline void declare_terms(std::ostream &s, const SemExpr &a, const SemExpr &b) {
    std::map<std::string, unsigned> vars = free_variables(a);
    for (const auto &[n, w] : free_variables(b)) {
        auto it = vars.find(n);
        if (it == vars.end()) vars.emplace(n, w);
        else if (it->second != w)
            throw UnsupportedSemantics(
                "variable '" + n +
                "' used at inconsistent widths across lhs/rhs");
    }
    for (const auto &[n, w] : vars) {
        require_bv_width(w);
        s << "(declare-const " << smt_symbol(n) << " (_ BitVec " << w << "))\n";
    }
    if (has_memory(a) || has_memory(b))
        s << "(declare-const " << kMemorySymbol << " " << mem_sort() << ")\n";
}

inline std::size_t node_count(const SemExpr &e, unsigned depth = 0) {
    // Defensive: an absurdly deep expression is refused (the caller compares
    // this against budget.max_nodes) instead of overflowing the stack here.
    if (depth > 4096) return std::size_t{1} << 30;
    std::size_t n = 1;
    for (const auto &a : e.args) n += node_count(a, depth + 1);
    return n;
}

} // namespace detail

// Build a complete SMT-LIB2 script whose goal is
//   expect:unsat -> (dl ∧ dr ∧ ¬(lhs = rhs))     (unsat == validity)
//   expect:sat   -> (dl ∧ dr ∧  (lhs = rhs))     (sat == witness, NOT validity)
// with `dl`/`dr` the definedness conditions (omitted when unconditionally
// total, in which case the script is byte-identical to
// obligation_to_smtlib2(), so the legacy contract is preserved exactly).
inline ConditionalScript obligation_to_smtlib2_conditional(const Obligation &o) {
    const std::string expect = (o.expect == "sat") ? "sat" : "unsat";
    const EncodedTerm lt = encode_term(o.lhs);
    const EncodedTerm rt = encode_term(o.rhs);

    ConditionalScript out;
    out.lhs_value = lt.value;
    out.rhs_value = rt.value;
    out.lhs_defined = lt.defined;
    out.rhs_defined = rt.defined;
    out.conditional = lt.conditional() || rt.conditional();

    // Unconditional: reuse the vetted legacy builder verbatim. This is safe
    // because a total (unconditional) expression contains no division by a
    // possibly-zero divisor, so the legacy strict encoder cannot throw.
    if (!out.conditional) {
        out.script = obligation_to_smtlib2(o);
        out.logic = (detail::has_memory(o.lhs) || detail::has_memory(o.rhs))
                        ? "QF_AUFBV"
                        : "QF_BV";
        return out;
    }

    std::ostringstream s;
    s << "; Dynamo A06 translation-validation obligation: " << detail::smt_comment(o.name) << "\n";
    s << "; expect:" << expect
      << " (negated-goal convention: unsat discharges validity)\n";
    s << "; conditional: the goal is asserted only where BOTH sides are defined"
         " (docs/17 §7: a trap or an undefined operand yields no value)\n";
    out.logic = detail::logic_for(o.lhs, o.rhs);
    s << "(set-logic " << out.logic << ")\n";
    detail::declare_terms(s, o.lhs, o.rhs);
    for (const auto &a : o.assumptions)
        if (!a.empty()) s << "(assert " << a << ")\n";

    std::string l = lt.value;
    std::string r = rt.value;
    if (o.lhs.width != o.rhs.width) {
        const unsigned w = mask_width(o.lhs.width, o.rhs.width);
        l = detail::coerce(l, o.lhs.width, w);
        r = detail::coerce(r, o.rhs.width, w);
    }
    const std::string eq = "(= " + l + " " + r + ")";
    const std::string goal =
        std::string("(and ") + lt.defined + " " + rt.defined + " " +
        (expect == "sat" ? eq : "(not " + eq + ")") + ")";
    s << "(assert " << goal << ")\n";
    s << "(check-sat)\n";
    out.script = s.str();
    return out;
}

// Separate obligation for DEFINEDNESS/TRAP AGREEMENT:
//   expect:unsat -> unsat means "both sides are defined on exactly the same
//                   inputs"; sat is a trap-mismatch witness.
// This is the check that turns a ConditionalValidity equivalence into a
// trap-preserving one; it is never implicit.
inline std::string definedness_agreement_to_smtlib2(const Obligation &o) {
    const EncodedTerm lt = encode_term(o.lhs);
    const EncodedTerm rt = encode_term(o.rhs);
    std::ostringstream s;
    s << "; Dynamo A06 definedness-agreement obligation: " << detail::smt_comment(o.name) << "\n";
    s << "; expect:unsat (unsat == the two sides trap / are undefined under"
         " exactly the same inputs)\n";
    s << "(set-logic " << detail::logic_for(o.lhs, o.rhs) << ")\n";
    detail::declare_terms(s, o.lhs, o.rhs);
    for (const auto &a : o.assumptions)
        if (!a.empty()) s << "(assert " << a << ")\n";
    s << "(assert (distinct " << lt.defined << " " << rt.defined << "))\n";
    s << "(check-sat)\n";
    return s.str();
}

// ---------------------------------------------------------------------------
// 3. Full obligation script
// ---------------------------------------------------------------------------
// Produces a complete SMT-LIB2 script: set-logic, declare-const for every free
// variable, an explicit memory array declaration (when needed), asserted
// assumptions, the (negated) goal and (check-sat).
//
// For expect == "unsat" we assert (not (= lhs rhs)) and discharge by unsat.
// For expect == "sat"   we assert (= lhs rhs) and look for a witness (which is
// NOT a validity proof; see classify_check).
inline std::string obligation_to_smtlib2(const Obligation &o) {
    const std::string expect =
        (o.expect == "sat") ? "sat" : "unsat";

    std::ostringstream s;
    s << "; Dynamo A06 translation-validation obligation: " << detail::smt_comment(o.name) << "\n";
    s << "; expect:" << expect
      << " (negated-goal convention: unsat discharges validity)\n";

    // Detect unsupported semantics conservatively: do NOT emit a script that
    // silently drops effects/traps/undefinedness. Signal it in-band via an
    // (assert false) is wrong (would claim unsat); instead we throw so callers
    // turn the result into Unknown.
    const std::string lhs_term = to_smtlib2(o.lhs);
    const std::string rhs_term = to_smtlib2(o.rhs);

    const bool mem = detail::has_memory(o.lhs) || detail::has_memory(o.rhs);
    s << "(set-logic " << (mem ? "QF_AUFBV" : "QF_BV") << ")\n";

    // Declare free variables (deterministic order).
    std::map<std::string, unsigned> vars = detail::free_variables(o.lhs);
    for (const auto &[n, w] : detail::free_variables(o.rhs)) {
        auto it = vars.find(n);
        if (it == vars.end()) vars.emplace(n, w);
        else if (it->second != w)
            throw UnsupportedSemantics(
                "variable '" + n + "' used at inconsistent widths across lhs/rhs");
    }
    for (const auto &[n, w] : vars) {
        detail::require_bv_width(w);
        s << "(declare-const " << detail::smt_symbol(n) << " (_ BitVec " << w
          << "))\n";
    }
    if (mem)
        s << "(declare-const " << detail::kMemorySymbol << " "
          << detail::mem_sort() << ")\n";

    // Declared assumptions are SMT Boolean terms. An obligation with
    // assumptions discharges only relative to them (TrustedAssumption).
    for (const auto &a : o.assumptions)
        if (!a.empty()) s << "(assert " << a << ")\n";

    // The goal. Widths must match for (= ...); if they differ, build the
    // equality at the wider width by coercing the narrower term.
    if (o.lhs.width != o.rhs.width) {
        const unsigned w = mask_width(o.lhs.width, o.rhs.width);
        const std::string l = detail::coerce(lhs_term, o.lhs.width, w);
        const std::string r = detail::coerce(rhs_term, o.rhs.width, w);
        s << "(assert " << (expect == "sat" ? "" : "(not ")
          << "(= " << l << " " << r << ")" << (expect == "sat" ? "" : ")")
          << ")\n";
    } else {
        s << "(assert " << (expect == "sat" ? "" : "(not ")
          << "(= " << lhs_term << " " << rhs_term << ")"
          << (expect == "sat" ? "" : ")") << ")\n";
    }

    s << "(check-sat)\n";
    return s.str();
}

// ---------------------------------------------------------------------------
// 4. Compositional / local / region-based decomposition (instruction 79)
// ---------------------------------------------------------------------------
// Rather than expand a whole program into a single formula, split two Seq
// expressions into per-region local equivalence obligations. Non-Seq inputs
// yield a single region. This keeps SMT obligations small and locally
// dischargeable; the caller discharges each region independently.
inline std::vector<Obligation> decompose_local(const SemExpr &a,
                                               const SemExpr &b,
                                               std::string base_name = "region",
                                               std::string expect = "unsat") {
    auto regions = [](const SemExpr &e) -> std::vector<SemExpr> {
        if (e.op == Op::Seq) return e.args;
        return {e};
    };
    const auto ra = regions(a);
    const auto rb = regions(b);
    const std::size_t n = std::min(ra.size(), rb.size());
    std::vector<Obligation> out;
    out.reserve(n ? n : 1);
    for (std::size_t i = 0; i < n; ++i) {
        Obligation o;
        o.name = base_name + "[" + std::to_string(i) + "]";
        o.lhs = ra[i];
        o.rhs = rb[i];
        o.expect = expect;
        out.push_back(std::move(o));
    }
    if (ra.size() != rb.size()) {
        // Unequal region counts cannot be discharged compositionally: return a
        // single whole-program obligation so the caller reports Unknown rather
        // than silently dropping trailing regions.
        Obligation o;
        o.name = base_name + "[structural-mismatch]";
        o.lhs = a;
        o.rhs = b;
        o.expect = expect;
        return {std::move(o)};
    }
    if (out.empty()) {
        Obligation o;
        o.name = base_name + "[0]";
        o.lhs = a;
        o.rhs = b;
        o.expect = expect;
        out.push_back(std::move(o));
    }
    return out;
}

// ---------------------------------------------------------------------------
// 5. prove_equivalence — sound reflexivity fast path + honest SMT obligation
// ---------------------------------------------------------------------------
inline ProofOutcome prove_equivalence(const SemExpr &a, const SemExpr &b,
                                      const Budget &budget) {
    ProofOutcome out;
    const std::string sa = expr_to_sexp(a);
    const std::string sb = expr_to_sexp(b);

    // SOUND fast path: an expression is trivially equivalent to itself.
    // Structural equality of the canonical S-expression (width is part of
    // identity) justifies a Certified verdict without any solver discharge.
    if (sa == sb) {
        const EntityId src = stable_id(sa);
        const EntityId tgt = stable_id(sb);
        const std::string subject = "reflexivity:" + std::to_string(src);
        const std::vector<std::string> rules = {
            "structural-reflexivity", "canonical-sexpr-equality"};

        Certificate c;
        c.kind = "equivalence";
        c.subject = subject;
        c.source_hash = src;
        c.target_hash = tgt;
        c.verdict = Verdict::Certified;
        c.solver = "reflexivity";
        c.rules = rules;
        c.evidence = Certificate::compute_evidence(
            c.source_hash, c.target_hash, c.verdict, c.subject, c.rules);

        out.verdict = Verdict::Certified;
        out.discharge = "reflexivity (structural equality of canonical "
                        "S-expression; no solver invoked)";
        out.certificate = std::move(c);
        out.detail =
            "prove_equivalence: lhs and rhs are structurally identical under "
            "the canonical serialization (width included). This is a sound "
            "fast path; the attached versioned Certificate is independently "
            "checkable. Budget: " + budget.to_string() + ".";
        return out;
    }

    // Non-reflexive: emit the SMT-LIB2 obligation text but DO NOT discharge it.
    // The standalone module invokes no solver (a host binds headstone/SMTLIB2
    // or novostone/PCC). Honest verdict: Unknown. We never claim proved here.
    Obligation o;
    o.name = "prove_equivalence";
    o.lhs = a;
    o.rhs = b;
    o.expect = "unsat";

    // A non-proof-grade placeholder certificate (verdict Unknown, no matching
    // evidence): independently_checkable() and is_proof() are both false.
    Certificate c;
    c.kind = "equivalence";
    c.subject = "undischarged:" + std::to_string(stable_id(sa)) + "->" +
                std::to_string(stable_id(sb));
    c.source_hash = stable_id(sa);
    c.target_hash = stable_id(sb);
    c.verdict = Verdict::Unknown;
    c.solver = "none";
    c.rules = {"smt-obligation-generated"};
    // evidence intentionally left empty -> independently_checkable() == false.

    try {
        out.discharge = obligation_to_smtlib2(o);
        out.detail =
            "prove_equivalence: canonical S-expressions differ; generated an "
            "SMT-LIB2 translation-validation obligation (see discharge). NO "
            "solver was invoked in the standalone module, so the equivalence "
            "is NOT discharged and the verdict is honestly Unknown. A host "
            "must bind headstone/SMTLIB2 (or replay a novostone/PCC "
            "certificate) and pass its result through classify_check. Budget: " +
            budget.to_string() + ". Prefer discharging the compositional "
            "regions (decompose_local) rather than this whole expression.";
    } catch (const UnsupportedSemantics &ex) {
        // Unsupported semantics must NEVER be reported as proved or silently
        // approximated; return Unknown with the reason.
        out.discharge = std::string{};
        out.detail =
            std::string("prove_equivalence: obligation generation rejected "
                        "unsupported semantics (verdict Unknown): ") +
            ex.what() + ". Budget: " + budget.to_string() + ".";
    }
    out.verdict = Verdict::Unknown;
    out.certificate = std::move(c);
    return out;
}

// ===========================================================================
// 6. EXTENDED discharge (ADDITIVE): interchangeable solver hook + SOUND
//    non-reflexive canonicalization discharge.
// ===========================================================================
//
// Interchangeable solver interface (composition GLUE only; NO algorithm is
// reimplemented here):
//   * SolverFn is std::function<SolverOutcome(const std::string& smtlib2)>.
//     A host binds a concrete backend. The DOCUMENTED, SUPPORTED backend is
//     headstone/SMTLIB2 via the EXISTING adapters/proof.cpp; novostone/PCC
//     supplies independently replayable certificates. The standalone module
//     itself links NO solver and NEVER invokes a process.
//   * The solver's raw check-sat token is ALWAYS mapped through the EXISTING
//     a06::classify_check truth table (sat/unsat/unknown). Under an
//     expect:"unsat" negated-goal obligation ONLY an "unsat" result discharges
//     the claim (Proved / TrustedAssumption / Certified); solver-unknown,
//     timeout, error and malformed/tampered results are NEVER proof-grade.
//     This is pure composition glue over the vetted classification; the
//     truth table and SMT derivation are NOT duplicated.
//   * Bounded/differential testing is NEVER used to claim a proof.
//   * prove_equivalence is left exactly as it is; all new behaviour lives in
//     the new functions below so existing tests stay green.
// ---------------------------------------------------------------------------

// Result of a pluggable solver backend. `verdict` is the backend's typed hint;
// `reason` is a human detail AND (by convention) may carry the raw SMT-LIB2
// check-sat token ("sat"|"unsat"|"unknown"|"timeout"|"error"). The final,
// authoritative verdict is re-derived by discharge_with_solver through
// classify_check, so the hint is never trusted directly (defense in depth).
struct SolverOutcome {
    Verdict verdict = Verdict::Unknown;
    std::string reason;
};

// Interchangeable solver hook. Empty => no solver bound (honest Unknown).
//
// NOTE (trust boundary): this legacy hook receives a raw SolverOutcome and is
// therefore only as trustworthy as the binding. Use it only for a REAL solver.
// The gated API in section 7 (SolverBackend + discharge_obligation +
// authorized_as_proof) is the sound path: it refuses to authorize a proof from
// a backend that is not declared BackendKind::Real, and it accepts only the
// literal raw check-sat token.
using SolverFn =
    std::function<SolverOutcome(const std::string& smtlib2_script)>;

struct DischargeConfig {
    SolverFn solver;   // may be empty
    Budget budget;
};

namespace discharge_detail {

// Ops whose canonical semantics involve effects, traps, undefinedness, state
// threading or non-total behaviour. Canonicalization is NOT applied to any
// expression containing one of these (instruction 77/86: never normalize away
// effects, never silently approximate). This is conservative: exprs with a
// forbidden op simply fall through to the solver / Unknown path.
inline bool forbidden(Op o) {
    switch (o) {
    case Op::Load: case Op::Store: case Op::StateRead: case Op::StateWrite:
    case Op::Trap: case Op::Undef: case Op::Poison: case Op::Call:
    case Op::Freeze:
    case Op::UDiv: case Op::URem: case Op::SDiv: case Op::SRem: // trap on zero
    case Op::Seq:  case Op::Parallel:                            // state threading
        return true;
    default:
        return false;
    }
}
inline bool contains_forbidden(const SemExpr &e) {
    if (forbidden(e.op)) return true;
    for (const auto &a : e.args) if (contains_forbidden(a)) return true;
    return false;
}

// Pure commutative operators whose two args may be sorted into a normal form.
inline bool commutative(Op o) {
    switch (o) {
    case Op::Add: case Op::Mul: case Op::And: case Op::Or:
    case Op::Xor: case Op::Eq: case Op::Ne:
        return true;
    default:
        return false;
    }
}

// Rule-name tags (each rule is individually SOUND; documented below).
inline constexpr const char *kNegToSub = "NegToSub";
inline constexpr const char *kAddZero  = "AddZero";
inline constexpr const char *kMulOne   = "MulOne";
inline constexpr const char *kSelTrue  = "SelectTrueConst";
inline constexpr const char *kSelFalse = "SelectFalseConst";
inline constexpr const char *kCommSort = "CommutativeSort";

inline bool is_const_value(const SemExpr &e, long long v) {
    return e.op == Op::Const && e.imm == v;
}
// Width-preserving replacement for a rewritten subterm. A rule that returns a
// narrower operand must ZERO-EXTEND it to the node width (docs/17 §13), never
// silently narrow the term: Add_32(x_8, 0) is zext_32(x_8), not x_8. A
// narrowing replacement is refused (returns false).
inline bool coerce_width(const SemExpr &x, unsigned w, SemExpr &out) {
    if (x.width == w) { out = x; return true; }
    if (x.width < w) { out = e_conv(Op::Zext, w, x); return true; }
    return false;
}
inline void add_rule(std::vector<std::string> &applied, const char *r) {
    applied.push_back(r);
}

// SOUND compositional canonicalization. Each rewrite preserves the modular
// (UB-free) VALUE of the expression: eval masks every operand to the PARENT
// node width, so retaining a child's bits preserves semantics even when the
// child's declared width differs from the rewritten node's width.
//   R1 Neg(x)        -> Sub(0, x)  : two's-complement negation == 0 - x.
//   R2 Add(x, 0)     -> x          : 0 is the additive identity.
//   R3 Mul(x, 1)     -> x          : 1 is the multiplicative identity.
//   R4 Select(1,t,f) -> t          : a nonzero (1) condition selects t.
//   R5 Select(0,t,f) -> f          : a zero condition selects f.
//   R6 commutative binary ops sort their two already-canonical args by their
//      canonical S-expression, yielding a deterministic normal form.
// NO rule pair can cycle: R1 yields a Sub node (non-commutative, no inverse
// rule); we deliberately do NOT implement Sub -> Add(a, Neg(b)). Processing
// children first (bottom-up) means each result is already in normal form, so
// a SINGLE pass reaches the fixpoint: termination is structural, NOT iterative.
inline SemExpr canonical_form_rules(const SemExpr &e,
                                    std::vector<std::string> &applied) {
    // Purity gate: never canonicalize an effectful / non-total subtree.
    if (contains_forbidden(e)) return e;

    // (1) Canonicalize children first (bottom-up).
    SemExpr c = e;
    c.args.clear();
    c.args.reserve(e.args.size());
    for (const auto &a : e.args)
        c.args.push_back(canonical_form_rules(a, applied));

    // (2) Node-level sound rewrites.
    switch (c.op) {
    case Op::Neg:
        if (c.args.size() == 1) {
            // Sub(0_W, x_W): e_bin sets width = max(W, W) = W (e_unary kept W).
            SemExpr zero = e_const(0, c.width);
            SemExpr sub = e_bin(Op::Sub, zero, c.args[0]);
            add_rule(applied, kNegToSub);
            c = std::move(sub);
        }
        break;
    case Op::Add:
        if (c.args.size() == 2) {
            if (is_const_value(c.args[1], 0)) {
                SemExpr r;
                if (coerce_width(c.args[0], c.width, r)) {
                    c = std::move(r); add_rule(applied, kAddZero);
                }
            } else if (is_const_value(c.args[0], 0)) {
                SemExpr r;
                if (coerce_width(c.args[1], c.width, r)) {
                    c = std::move(r); add_rule(applied, kAddZero);
                }
            }
        }
        break;
    case Op::Mul:
        if (c.args.size() == 2) {
            if (is_const_value(c.args[1], 1)) {
                SemExpr r;
                if (coerce_width(c.args[0], c.width, r)) {
                    c = std::move(r); add_rule(applied, kMulOne);
                }
            } else if (is_const_value(c.args[0], 1)) {
                SemExpr r;
                if (coerce_width(c.args[1], c.width, r)) {
                    c = std::move(r); add_rule(applied, kMulOne);
                }
            }
        }
        break;
    case Op::Select:
        if (c.args.size() == 3) {
            if (is_const_value(c.args[0], 1)) {
                SemExpr r;
                if (coerce_width(c.args[1], c.width, r)) {
                    c = std::move(r); add_rule(applied, kSelTrue);
                }
            } else if (is_const_value(c.args[0], 0)) {
                SemExpr r;
                if (coerce_width(c.args[2], c.width, r)) {
                    c = std::move(r); add_rule(applied, kSelFalse);
                }
            }
        }
        break;
    default:
        break;
    }

    // (3) Commutativity sort on the (possibly rewritten) node.
    if (commutative(c.op) && c.args.size() == 2) {
        if (expr_to_sexp(c.args[1]) < expr_to_sexp(c.args[0])) {
            std::swap(c.args[0], c.args[1]);
            add_rule(applied, kCommSort);
        }
    }
    return c;
}

// Deterministic, deduplicated applied-rule list + method markers.
inline std::vector<std::string> finalize_rules(std::vector<std::string> applied) {
    applied.push_back("sound-compositional-canonicalization");
    applied.push_back("canonical-form-equality");
    std::sort(applied.begin(), applied.end());
    applied.erase(std::unique(applied.begin(), applied.end()), applied.end());
    return applied;
}

inline bool raw_token(const std::string &r) {
    return r == "sat" || r == "unsat" || r == "unknown" ||
           r == "timeout" || r == "error" || r.empty();
}

// Derive the canonical SMT-LIB2 check-sat token. We deliberately do NOT trust
// the backend's typed `verdict` as the final answer: prefer a raw token in
// `reason` (headstone/SMTLIB2 adapters), else derive one from `verdict`.
inline std::string solver_token(const SolverOutcome &so) {
    // ONLY a literal check-sat token counts as a solver answer. A typed verdict
    // is a backend hint, not an answer: mapping Certified/Proved + prose to
    // "unsat" let an unvetted hook fabricate a proof (defect found by W09).
    const std::string &r = so.reason;
    if (!r.empty() && raw_token(r)) return r;
    return "unknown";
}

// A backend explicitly reporting a checkable certificate may upgrade an unsat
// discharge to Certified; the unsat token is STILL required by classify_check
// (unknown/timeout/malformed never proof-grade).
inline std::string cert_status_for(const SolverOutcome &so) {
    return so.verdict == Verdict::Certified ? "certified" : "none";
}

// A deliberately non-checkable, non-proof certificate for non-discharge paths.
inline Certificate non_proof_certificate(Verdict v, const std::string &subject,
                                         EntityId src, EntityId tgt) {
    Certificate c;
    c.protocol = "dynamo.certificate/v1";
    c.version = kModelVersion;
    c.kind = "equivalence";
    c.subject = subject;
    c.source_hash = src;
    c.target_hash = tgt;
    c.verdict = v;
    c.solver = "none";
    c.rules = {"no-discharge"};
    // evidence intentionally empty -> independently_checkable() == false.
    return c;
}

} // namespace discharge_detail

// SOUND compositional canonicalization of a pure, total SemExpr (public).
// Returns the expression UNCHANGED if it contains any effectful/non-total op.
inline SemExpr canonical_form(const SemExpr &e) {
    std::vector<std::string> applied;
    return discharge_detail::canonical_form_rules(e, applied);
}

// Helper: build the SMT-LIB2 script, call the interchangeable solver hook, and
// map its result through the EXISTING a06::classify_check truth table.
inline ProofOutcome discharge_with_solver(const Obligation &o,
                                          const SolverFn &fn,
                                          const Budget &budget) {
    ProofOutcome out;
    const EntityId src = stable_id(expr_to_sexp(o.lhs));
    const EntityId tgt = stable_id(expr_to_sexp(o.rhs));
    const std::string subject =
        "solver-discharge:" + std::to_string(src) + "->" + std::to_string(tgt);

    // Build the SMT-LIB2 obligation. Unsupported semantics -> Unknown, never a
    // proof (instruction 77/86).
    std::string script;
    try {
        script = obligation_to_smtlib2(o);
    } catch (const UnsupportedSemantics &ex) {
        out.verdict = Verdict::Unknown;
        out.certificate = discharge_detail::non_proof_certificate(
            Verdict::Unknown, subject, src, tgt);
        out.detail =
            std::string("discharge_with_solver: obligation generation rejected "
                        "unsupported semantics, verdict Unknown (NOT proved): ") +
            ex.what() + ". Budget: " + budget.to_string() + ".";
        return out;
    }
    out.discharge = script;

    if (!fn) {
        out.verdict = Verdict::Unknown;
        out.certificate = discharge_detail::non_proof_certificate(
            Verdict::Unknown, subject, src, tgt);
        out.detail =
            "discharge_with_solver: no solver bound; a bound headstone/SMTLIB2 "
            "backend is required to discharge the obligation. Verdict Unknown "
            "(NOT proved).";
        return out;
    }

    const SolverOutcome so = fn(script);
    const std::string token = discharge_detail::solver_token(so);
    const std::string cert_status = discharge_detail::cert_status_for(so);
    const bool has_assumptions = !o.assumptions.empty();

    // SOUND gate: the typed verdict is ALWAYS derived from the vetted
    // classify_check truth table, never from the backend's hint directly.
    const Verdict v = classify_check(token, o.expect, has_assumptions, cert_status);
    out.verdict = v;

    Certificate c;
    c.protocol = "dynamo.certificate/v1";
    c.version = kModelVersion;
    c.kind = "equivalence";
    c.subject = subject;
    c.source_hash = src;
    c.target_hash = tgt;
    c.verdict = v;
    c.solver = "headstone/SMTLIB2";
    c.rules = {"smt-obligation", "negated-goal", "classify_check-gate"};
    if (is_proof_grade(v)) {
        // ONLY a genuine proof-grade verdict carries recomputable evidence.
        c.evidence = Certificate::compute_evidence(
            c.source_hash, c.target_hash, c.verdict, c.subject, c.rules);
    }
    out.certificate = std::move(c);

    out.detail =
        std::string("discharge_with_solver: SMT-LIB2 obligation built (expect:") +
        o.expect + "); backend check-sat token='" + token +
        "' mapped through a06::classify_check -> " +
        std::string(to_string(v)) + ". " +
        (is_proof_grade(v)
             ? "ONLY an 'unsat' discharge of the negated goal is proof-grade; "
               "an independently-checkable Certificate (evidence = "
               "Certificate::compute_evidence) is attached."
             : "Verdict is NOT proof-grade: unknown/timeout/malformed/sat are "
               "NEVER a proof, and bounded/differential testing cannot prove "
               "universal equivalence.") +
        " solver reason: " + (so.reason.empty() ? "(none)" : so.reason) +
        ". Budget: " + budget.to_string() + ".";
    return out;
}

// Extended, SOUND equivalence discharge. Order:
//   (1) reflexivity                -> Certified (existing behaviour, unchanged)
//   (2) sound canonicalization     -> Certified (pure/total subtrees only)
//   (3) interchangeable solver      -> classify_check-gated typed verdict
//   (4) otherwise                  -> honest Unknown (never a false proof)
inline ProofOutcome prove_equivalence_ext(const SemExpr &a, const SemExpr &b,
                                          const DischargeConfig &cfg) {
    const std::string sa = expr_to_sexp(a);
    const std::string sb = expr_to_sexp(b);

    // (1) Reflexivity: byte-identical to the existing prove_equivalence path.
    if (sa == sb) return prove_equivalence(a, b, cfg.budget);

    // (2) SOUND compositional canonicalization (pure/total subtrees only).
    const bool pure = !discharge_detail::contains_forbidden(a) &&
                      !discharge_detail::contains_forbidden(b);
    if (pure) {
        std::vector<std::string> applied;
        const SemExpr ca = discharge_detail::canonical_form_rules(a, applied);
        const SemExpr cb = discharge_detail::canonical_form_rules(b, applied);
        if (expr_to_sexp(ca) == expr_to_sexp(cb)) {
            const std::vector<std::string> rules =
                discharge_detail::finalize_rules(std::move(applied));
            const EntityId src = stable_id(sa);
            const EntityId tgt = stable_id(sb);
            const std::string subject =
                "canonicalization:" + std::to_string(src) + "->" +
                std::to_string(tgt);

            Certificate c;
            c.protocol = "dynamo.certificate/v1";
            c.version = kModelVersion;
            c.kind = "equivalence";
            c.subject = subject;
            c.source_hash = src;
            c.target_hash = tgt;
            c.verdict = Verdict::Certified;
            c.solver = "canonicalization+reflexivity";
            c.rules = rules;
            c.evidence = Certificate::compute_evidence(
                c.source_hash, c.target_hash, c.verdict, c.subject, c.rules);

            ProofOutcome out;
            out.verdict = Verdict::Certified;
            out.discharge =
                "sound compositional canonicalization; canonical forms equal "
                "(reflexivity of =). No solver invoked.";
            out.certificate = std::move(c);
            out.detail =
                "prove_equivalence_ext: lhs and rhs are NOT structurally "
                "identical, but their SOUND canonical forms (documented finite "
                "rewrite set NegToSub/AddZero/MulOne/SelectTrueConst/"
                "SelectFalseConst/CommutativeSort over pure, total, "
                "side-effect-free subtrees) are identical, so equivalence is "
                "certified WITHOUT a solver. The attached versioned "
                "Certificate (dynamo.certificate/v1, evidence = "
                "Certificate::compute_evidence) is independently checkable and "
                "lists the applied rules. Bounded/differential testing is NOT "
                "used as a proof. Budget: " + cfg.budget.to_string() + ".";
            return out;
        }
    }

    // (3) Interchangeable solver discharge.
    if (cfg.solver) {
        Obligation o;
        o.name = "prove_equivalence_ext";
        o.lhs = a;
        o.rhs = b;
        o.expect = "unsat"; // negated-goal validity obligation
        return discharge_with_solver(o, cfg.solver, cfg.budget);
    }

    // (4) Honest Unknown: no reflexivity, no canonical equality, no solver.
    ProofOutcome out;
    out.verdict = Verdict::Unknown;
    const EntityId src = stable_id(sa);
    const EntityId tgt = stable_id(sb);
    const std::string subject =
        "undischarged:" + std::to_string(src) + "->" + std::to_string(tgt);
    out.certificate = discharge_detail::non_proof_certificate(
        Verdict::Unknown, subject, src, tgt);
    try {
        Obligation o;
        o.name = "prove_equivalence_ext";
        o.lhs = a;
        o.rhs = b;
        o.expect = "unsat";
        out.discharge = obligation_to_smtlib2(o);
    } catch (const UnsupportedSemantics &) {
        out.discharge = "";
    }
    out.detail =
        "prove_equivalence_ext: canonical S-expressions differ and their SOUND "
        "canonical forms differ (or the expressions are not pure/total). NO "
        "solver is bound in cfg.solver, so the equivalence is NOT discharged "
        "and the verdict is honestly Unknown. A host must bind "
        "headstone/SMTLIB2 (via adapters/proof.cpp) through the interchangeable "
        "SolverFn and pass its result through a06::classify_check; "
        "unknown/timeout/malformed results are NEVER proof-grade, and bounded/"
        "differential testing can NEVER prove universal equivalence. Budget: " +
        cfg.budget.to_string() + ".";
    return out;
}

// ===========================================================================
// 7. REAL-backend discharge with SEPARATED outcome categories (ADDITIVE)
// ===========================================================================
//
// The legacy discharge_with_solver() openly trusts its SolverFn to be a real
// backend (its tests bind fakes). The API below makes the trust boundary
// explicit, so unsound authorization is impossible:
//
//   * A backend DECLARES BackendKind::Real. Only a Real backend, whose reason
//     is literally one of the raw check-sat tokens (sat|unsat|unknown|timeout|
//     error), whose token is "unsat", for an EXPECTED-UNSAT obligation, with no
//     declared assumptions and no definedness conditions, can produce
//     OutcomeKind::ProvedValidity / Verdict::Proved. Nothing else is ever a
//     proof: Mock/None backends, an inferred token, a solver
//     unknown/timeout/error, or a sat (counterexample) never prove.
//   * Satisfiability (expect:sat) is a WITNESS search (OutcomeKind::
//     SatisfiabilityWitness / NoWitness). It is never validity, and never a
//     proof, even with a certificate.
//   * Definedness conditions (docs/17 §6/§7: division by zero, or any operand
//     that may be undefined) downgrade an unsat discharge to
//     OutcomeKind::ConditionalValidity with Verdict::Conditional: the claim is
//     only "equal WHERE BOTH SIDES ARE DEFINED". Trap agreement is a separate
//     obligation (definedness_agreement_to_smtlib2) and is never assumed.
//   * Declared assumptions downgrade to ConditionalValidity with
//     Verdict::TrustedAssumption (the unchanged legacy truth table).
//   * authorized_as_proof() is the ONLY gate a consumer may use to accept a
//     proof; it is false for every other category.
//
// Truth-table summary (expect, raw token, guards, assumptions) -> category:
//
//   ("sat",    sat,     -)                  -> SatisfiabilityWitness (never proved)
//   ("sat",    unsat,   -)                  -> NoWitness              (never proved)
//   ("unsat",  sat,     -)                  -> Counterexample         (never proved)
//   ("unsat",  unknown/timeout/error/"", -) -> Inconclusive           (never proved)
//   ("unsat",  unsat,  guards)              -> ConditionalValidity    (never proved)
//   ("unsat",  unsat,  assumptions)         -> ConditionalValidity    (never proved)
//   ("unsat",  unsat,  neither)             -> ProvedValidity         (PROOF)
//
// The verdict is always re-derived through the existing classify_check truth
// table (a backend's typed hint is never trusted) and then downgraded when the
// discharged statement is only conditional.

enum class BackendKind {
    None, // no backend bound
    Mock, // explicitly NOT a real solver (test double, simulator harness, ...)
    Real  // a real independent satisfiability solver
};

enum class OutcomeKind {
    ProvedValidity,        // real unsat of the negated goal: universal validity
    Counterexample,        // real sat of the negated goal: concrete refutation
    SatisfiabilityWitness, // expect:sat + sat: a witness, NOT a validity proof
    NoWitness,             // expect:sat + unsat: no witness exists
    ConditionalValidity,   // valid only under declared assumptions/definedness
    Inconclusive,          // unknown/timeout/error/unsupported/no real backend
    Malformed              // malformed obligation (never discharged)
};

inline std::string_view outcome_name(OutcomeKind k) {
    switch (k) {
    case OutcomeKind::ProvedValidity: return "proved-validity";
    case OutcomeKind::Counterexample: return "counterexample";
    case OutcomeKind::SatisfiabilityWitness: return "satisfiability-witness";
    case OutcomeKind::NoWitness: return "no-witness";
    case OutcomeKind::ConditionalValidity: return "conditional-validity";
    case OutcomeKind::Inconclusive: return "inconclusive";
    case OutcomeKind::Malformed: return "malformed";
    }
    return "inconclusive";
}

// A raw check-sat answer from a backend. There is deliberately NO verdict
// field: the only thing a backend may report about provability is the solver's
// own token, so there is nothing to trust beyond it.
struct BackendReply {
    std::string token;  // "sat" | "unsat" | "unknown" | "timeout" | "error"
    std::string model;  // optional witness/counterexample text (evidence only)
    std::string note;   // optional human note (NEVER interpreted as a verdict)
};

// Interchangeable REAL-solver hook: receives the complete SMT-LIB2 script.
using BackendFn = std::function<BackendReply(const std::string &smtlib2_script)>;

// A backend binding, with an explicit trust declaration.
struct SolverBackend {
    std::string name = "none";
    BackendKind kind = BackendKind::None;
    BackendFn run;
};

// One discharge attempt, with the categories kept apart.
struct DischargeResult {
    OutcomeKind outcome = OutcomeKind::Inconclusive;
    Verdict verdict = Verdict::Unknown;
    BackendKind backend_kind = BackendKind::None;
    std::string backend = "none";
    std::string expect = "unsat";   // "unsat" (validity) | "sat" (satisfiability)
    std::string token;              // raw check-sat token, "" when not reached
    std::string model;              // counterexample/witness text (may be empty)
    std::string script;             // the exact SMT-LIB2 script that was sent
    std::string lhs_defined = "true";
    std::string rhs_defined = "true";
    bool used_definedness_conditions = false;
    bool used_assumptions = false;
    bool conditional = false;       // either of the above
    std::string unsupported_reason; // set when the obligation was rejected
    Certificate certificate;
    std::string detail;
};

// Admissible raw tokens. A backend reason that is not one of these is NOT
// accepted as a check-sat answer (no inference from a claimed verdict).
inline bool is_raw_token(std::string_view t) {
    return t == "sat" || t == "unsat" || t == "unknown" || t == "timeout" ||
           t == "error" || t.empty();
}

// THE authorization gate. True ONLY for an unconditional validity proof that a
// declared-real backend discharged with a literal "unsat" answer and that
// carries an independently checkable, proof-grade certificate.
inline bool authorized_as_proof(const DischargeResult &r) {
    if (r.outcome != OutcomeKind::ProvedValidity) return false;
    if (r.backend_kind != BackendKind::Real) return false;
    if (r.token != "unsat") return false;
    if (!(r.expect == "unsat")) return false;
    if (r.used_definedness_conditions || r.used_assumptions || r.conditional)
        return false;
    if (!is_proof_grade(r.verdict)) return false;
    if (!certificate_is_proof_grade(r.certificate)) return false;
    return true;
}

// Discharge one obligation through a declared backend. Never throws for a
// well-formed Obligation: every failure mode is an explicit outcome.
inline DischargeResult discharge_obligation(const Obligation &o,
                                            const SolverBackend &backend,
                                            const Budget &budget) {
    DischargeResult r;
    r.backend = backend.name.empty() ? "none" : backend.name;
    r.backend_kind = backend.kind;
    r.expect = (o.expect == "sat") ? "sat" : "unsat";

    // (1) Malformed obligation: refuse, never discharge.
    if (o.expect != "sat" && o.expect != "unsat") {
        r.outcome = OutcomeKind::Malformed;
        r.verdict = Verdict::Error;
        r.detail = "discharge_obligation: obligation '" + o.name +
                   "' has expect='" + o.expect +
                   "' but only 'unsat' (negated-goal validity) or 'sat' "
                   "(satisfiability) are well-formed. Nothing was discharged.";
        return r;
    }

    // (2) Resource budget: refuse explicitly rather than truncate the encoding.
    const std::size_t nodes =
        detail::node_count(o.lhs) + detail::node_count(o.rhs);
    if (nodes > budget.max_nodes) {
        r.outcome = OutcomeKind::Inconclusive;
        r.detail = "discharge_obligation: obligation '" + o.name + "' has " +
                   std::to_string(nodes) +
                   " term nodes, exceeding budget.max_nodes=" +
                   std::to_string(budget.max_nodes) +
                   ". Nothing was discharged (verdict Unknown).";
        return r;
    }

    // (3) Build the SMT-LIB2 script. Unsupported semantics => explicit refusal.
    ConditionalScript cs;
    try {
        cs = obligation_to_smtlib2_conditional(o);
    } catch (const UnsupportedSemantics &ex) {
        r.outcome = OutcomeKind::Inconclusive;
        r.unsupported_reason = ex.what();
        r.detail =
            std::string("discharge_obligation: the obligation could not be "
                        "encoded faithfully and was REJECTED (verdict Unknown, "
                        "never approximated): ") +
            ex.what() + ".";
        r.certificate = discharge_detail::non_proof_certificate(
            Verdict::Unknown,
            "rejected:" + std::to_string(stable_id(expr_to_sexp(o.lhs))),
            stable_id(expr_to_sexp(o.lhs)),
            stable_id(expr_to_sexp(o.rhs)));
        return r;
    } catch (const std::exception &ex) {
        r.outcome = OutcomeKind::Inconclusive;
        r.unsupported_reason = ex.what();
        r.detail = std::string("discharge_obligation: encoding failed: ") +
                   ex.what() + ". Verdict Unknown.";
        return r;
    }
    r.script = cs.script;
    r.lhs_defined = cs.lhs_defined;
    r.rhs_defined = cs.rhs_defined;
    r.used_definedness_conditions = cs.conditional;
    r.used_assumptions = !o.assumptions.empty();
    r.conditional = r.used_definedness_conditions || r.used_assumptions;

    // (4) A bound backend is required. A Mock/None backend is recorded but can
    //     never discharge a proof (defense in depth: even an "unsat" from a
    //     mock leaves the category Inconclusive).
    if (!backend.run || backend.kind == BackendKind::None) {
        r.outcome = OutcomeKind::Inconclusive;
        r.verdict = Verdict::Unknown;
        r.detail = "discharge_obligation: no backend bound (backend='" +
                   r.backend + "'); the script was generated but NOT "
                   "discharged. Verdict Unknown (never proved).";
        r.certificate = discharge_detail::non_proof_certificate(
            Verdict::Unknown,
            "undischarged:" + std::to_string(stable_id(cs.script)),
            stable_id(expr_to_sexp(o.lhs)), stable_id(expr_to_sexp(o.rhs)));
        return r;
    }

    // (5) Invoke the backend. Only a literal raw token is accepted.
    BackendReply reply;
    try {
        reply = backend.run(cs.script);
    } catch (const std::exception &ex) {
        r.outcome = OutcomeKind::Inconclusive;
        r.detail = std::string("discharge_obligation: backend '") + r.backend +
                   "' threw: " + ex.what() +
                   ". Verdict Unknown (a crashing backend proves nothing).";
        return r;
    }
    if (!is_raw_token(reply.token)) {
        r.outcome = OutcomeKind::Inconclusive;
        r.verdict = Verdict::Unknown;
        r.detail = "discharge_obligation: backend '" + r.backend +
                   "' did not return a raw check-sat token (got '" + reply.token +
                   "'); a self-reported verdict is NOT accepted as a solver "
                   "answer. Verdict Unknown (never proved).";
        return r;
    }
    r.token = reply.token;
    r.model = reply.model;

    // (6) Classify. A definitive answer from a declared-real backend is needed
    //     before the legacy classify_check truth table is consulted at all.
    const bool definitive = (r.token == "sat" || r.token == "unsat");
    if (!definitive || backend.kind != BackendKind::Real) {
        r.outcome = OutcomeKind::Inconclusive;
        r.verdict = Verdict::Unknown;
        r.certificate = discharge_detail::non_proof_certificate(
            Verdict::Unknown,
            "inconclusive:" + std::to_string(stable_id(cs.script)),
            stable_id(expr_to_sexp(o.lhs)), stable_id(expr_to_sexp(o.rhs)));
        r.detail =
            std::string("discharge_obligation: ") +
            (definitive
                 ? "backend '" + r.backend +
                       "' is declared NOT real (BackendKind::Mock/None), so its "
                       "'" + r.token + "' answer cannot authorize a proof."
                 : "solver returned '" + r.token +
                       "' (unknown/timeout/error), which is never a proof.") +
            " Verdict Unknown.";
        return r;
    }

    // The legacy truth table is the single classification authority.
    const Verdict tv =
        classify_check(r.token, o.expect, r.used_assumptions, "none");

    if (r.expect == "sat") {
        // Satisfiability is never a validity proof.
        r.outcome = (r.token == "sat") ? OutcomeKind::SatisfiabilityWitness
                                       : OutcomeKind::NoWitness;
        r.verdict = tv; // Disproved in both cases by classify_check
    } else if (r.token == "sat") {
        r.outcome = OutcomeKind::Counterexample;
        r.verdict = Verdict::Disproved;
    } else if (r.used_assumptions) {
        r.outcome = OutcomeKind::ConditionalValidity;
        r.verdict = Verdict::TrustedAssumption;
    } else if (r.used_definedness_conditions) {
        // The discharge is real, but the assertion carried definedness guards:
        // it says nothing about inputs where a side traps (docs/17 §6/§7).
        r.outcome = OutcomeKind::ConditionalValidity;
        r.verdict = Verdict::Conditional;
    } else {
        r.outcome = OutcomeKind::ProvedValidity;
        r.verdict = tv; // Proved (no certificate was supplied by the backend)
    }

    // (7) Certificate: bound to the exact script that was discharged, and
    //     equipped with recomputable evidence ONLY for a proof-grade verdict.
    Certificate c;
    c.protocol = "dynamo.certificate/v1";
    c.version = kModelVersion;
    c.kind = "equivalence";
    c.subject = "smt-discharge:" + std::to_string(stable_id(cs.script)) + ":" +
                o.name;
    c.source_hash = stable_id(expr_to_sexp(o.lhs));
    c.target_hash = stable_id(expr_to_sexp(o.rhs));
    c.verdict = r.verdict;
    c.solver = r.backend;
    c.rules = {"smt-obligation", "negated-goal", "classify_check-gate",
               "declared-real-backend"};
    if (r.used_definedness_conditions)
        c.rules.push_back("definedness-conditional");
    if (r.used_assumptions) c.rules.push_back("declared-assumptions");
    if (is_proof_grade(r.verdict)) {
        c.evidence = Certificate::compute_evidence(
            c.source_hash, c.target_hash, c.verdict, c.subject, c.rules);
    }
    r.certificate = std::move(c);

    r.detail =
        std::string("discharge_obligation: expect:") + r.expect +
        ", backend '" + r.backend + "' (declared real), raw token='" + r.token +
        "' -> " + std::string(outcome_name(r.outcome)) + " / Verdict " +
        std::string(to_string(r.verdict)) + ". " +
        (r.outcome == OutcomeKind::ProvedValidity
             ? "ONLY this category is proof-grade: a real solver returned "
               "'unsat' for the negated goal with no assumptions and no "
               "definedness conditions."
             : "NOT proof-grade: only an unconditional real 'unsat' discharge "
               "of an expected-unsat obligation authorizes a proof; bounded or "
               "differential execution cannot.") +
        (r.used_definedness_conditions
             ? " The obligation carried definedness conditions, so equivalence "
               "holds only where both sides are defined; check trap agreement "
               "with definedness_agreement_to_smtlib2()."
             : "") +
        " Budget: " + budget.to_string() + ".";
    return r;
}

// Convenience: validity (equivalence) obligation for two expressions.
inline DischargeResult discharge_equivalence(const SemExpr &a, const SemExpr &b,
                                             const SolverBackend &backend,
                                             const Budget &budget) {
    Obligation o;
    o.name = "discharge_equivalence";
    o.lhs = a;
    o.rhs = b;
    o.expect = "unsat"; // negated-goal validity obligation
    return discharge_obligation(o, backend, budget);
}

} // namespace a06
} // namespace sem
} // namespace dynamo

#endif // DYNAMO_PROOF_ENGINE_HPP
