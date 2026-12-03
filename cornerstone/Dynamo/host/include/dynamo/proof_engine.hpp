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
#include <map>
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
        if (std::isalnum(c) || c == '_') {
            r += static_cast<char>(c);
        } else {
            r += '_';
            r += kHex[(c >> 4) & 0xF];
            r += kHex[c & 0xF];
        }
    }
    return r;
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

// Emit a Bool-sorted comparison of two operands coerced to a common width.
inline std::string emit_cmp_bool(const SemExpr &e) {
    const SemExpr &a = e.args.at(0);
    const SemExpr &b = e.args.at(1);
    const unsigned w = mask_width(a.width, b.width);
    const std::string as = coerce(emit_bv(a), a.width, w);
    const std::string bs = coerce(emit_bv(b), b.width, w);
    switch (e.op) {
    case Op::Eq:  return "(= " + as + " " + bs + ")";
    case Op::Ne:  return "(distinct " + as + " " + bs + ")";
    case Op::ULT: return "(bvult " + as + " " + bs + ")";
    case Op::ULE: return "(bvule " + as + " " + bs + ")";
    case Op::UGT: return "(bvugt " + as + " " + bs + ")";
    case Op::UGE: return "(bvuge " + as + " " + bs + ")";
    case Op::SLT: return "(bvslt " + as + " " + bs + ")";
    case Op::SLE: return "(bvsle " + as + " " + bs + ")";
    case Op::SGT: return "(bvsgt " + as + " " + bs + ")";
    case Op::SGE: return "(bvsge " + as + " " + bs + ")";
    default: break;
    }
    throw UnsupportedSemantics("not a comparison op");
}

inline bool is_cmp(Op o) {
    switch (o) {
    case Op::Eq: case Op::Ne: case Op::ULT: case Op::ULE: case Op::UGT:
    case Op::UGE: case Op::SLT: case Op::SLE: case Op::SGT: case Op::SGE:
        return true;
    default: return false;
    }
}

inline std::string emit_bin_at(const SemExpr &e, unsigned w) {
    return coerce(emit_bv(e), e.width, w);
}

inline std::string emit_bv(const SemExpr &e) {
    require_bv_width(e.width);
    switch (e.op) {
    case Op::Const: {
        // Modular literal: mask the immediate to the node width.
        const std::uint64_t v =
            static_cast<std::uint64_t>(e.imm) & mask_of(e.width);
        return "(_ bv" + std::to_string(v) + " " +
               std::to_string(e.width) + ")";
    }
    case Op::Var:
        return smt_symbol(e.name);

    // Modular integer / bitwise arithmetic (QF_BV). Operands are coerced to the
    // node's result width, mirroring the canonical modular masking.
    case Op::Add:
    case Op::Sub:
    case Op::Mul:
    case Op::And:
    case Op::Or:
    case Op::Xor:
    case Op::Shl:
    case Op::LShr:
    case Op::AShr: {
        const std::string a = emit_bin_at(e.args.at(0), e.width);
        const std::string b = emit_bin_at(e.args.at(1), e.width);
        const char *op = "bvadd";
        switch (e.op) {
        case Op::Add: op = "bvadd"; break;
        case Op::Sub: op = "bvsub"; break;
        case Op::Mul: op = "bvmul"; break;
        case Op::And: op = "bvand"; break;
        case Op::Or:  op = "bvor";  break;
        case Op::Xor: op = "bvxor"; break;
        case Op::Shl: op = "bvshl"; break;
        case Op::LShr: op = "bvlshr"; break;
        case Op::AShr: op = "bvashr"; break;
        default: break;
        }
        return std::string("(") + op + " " + a + " " + b + ")";
    }

    case Op::Not: return "(bvnot " + emit_bin_at(e.args.at(0), e.width) + ")";
    case Op::Neg: return "(bvneg " + emit_bin_at(e.args.at(0), e.width) + ")";

    // Comparisons yield a 1-bit value in the canonical model; we encode the
    // Bool result back into (_ BitVec 1) via ite to stay well-sorted.
    case Op::Eq: case Op::Ne: case Op::ULT: case Op::ULE: case Op::UGT:
    case Op::UGE: case Op::SLT: case Op::SLE: case Op::SGT: case Op::SGE:
        return "(ite " + emit_cmp_bool(e) + " (_ bv1 1) (_ bv0 1))";

    // Control flow via ite. The condition is a 1-bit value in the model, so we
    // convert it to a Bool with (= cond #b1).
    case Op::Select: {
        const std::string c =
            "(= " + emit_bv(e.args.at(0)) + " (_ bv1 1))";
        const std::string t = emit_bin_at(e.args.at(1), e.width);
        const std::string f = emit_bin_at(e.args.at(2), e.width);
        return "(ite " + c + " " + t + " " + f + ")";
    }

    // Width transformations. The canonical model's eval() re-masks conversions
    // to the target width; we mirror that with zero_extend/extract. Sext uses
    // sign_extend for a faithful bitvector reading, but is documented as a
    // modelling choice in the interface contract.
    case Op::Zext:
    case Op::Trunc:
    case Op::Bitcast:
        return coerce(emit_bv(e.args.at(0)), e.args.at(0).width, e.width);
    case Op::Sext: {
        const unsigned from = e.args.at(0).width;
        const std::string a = emit_bv(e.args.at(0));
        if (e.width == from) return a;
        if (e.width > from)
            return "((_ sign_extend " + std::to_string(e.width - from) + ") " +
                   a + ")";
        return "((_ extract " + std::to_string(e.width - 1) + " 0) " + a + ")";
    }

    // Explicitly modelled memory READ (QF_AUFBV array, select). A Load reads a
    // byte-addressed array; a wider load is assembled from consecutive bytes is
    // NOT attempted (that would approximate endianness/effects), so only
    // 8-bit loads are admitted faithfully.
    case Op::Load: {
        if (e.width != kMemByteWidth)
            throw UnsupportedSemantics(
                "Load width != 8 cannot be modelled without approximating "
                "byte assembly/endianness");
        const std::string addr =
            coerce(emit_bv(e.args.at(0)), e.args.at(0).width, kMemAddrWidth);
        return "(select " + std::string(kMemorySymbol) + " " + addr + ")";
    }

    // The following constructs carry trapping, effect, undefinedness,
    // nondeterminism, control-transfer or state-threading semantics that a
    // pure QF_BV/QF_AUFBV term cannot capture without silent approximation.
    // They are REJECTED explicitly (instruction 77/86), never approximated.
    case Op::UDiv: case Op::URem: case Op::SDiv: case Op::SRem:
        throw UnsupportedSemantics(
            "division/remainder trap on a zero divisor in canonical semantics; "
            "QF_BV division is total and would silently change behaviour");
    case Op::Store: case Op::StateRead: case Op::StateWrite:
    case Op::Seq: case Op::Parallel: case Op::Trap: case Op::Undef:
    case Op::Poison: case Op::Freeze: case Op::Call:
        throw UnsupportedSemantics(
            std::string("op '") + std::string(op_name(e.op)) +
            "' has effects/traps/undefinedness/state that cannot be faithfully "
            "modelled as a pure QF_BV term; use a compositional region rule");
    }
    throw UnsupportedSemantics("unhandled expression op");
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
    s << "; Dynamo A06 translation-validation obligation: " << o.name << "\n";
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

} // namespace a06
} // namespace sem
} // namespace dynamo

#endif // DYNAMO_PROOF_ENGINE_HPP
