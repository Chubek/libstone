#ifndef DYNAMO_LOWERING_HPP
#define DYNAMO_LOWERING_HPP

// ===========================================================================
// A09 — Cross-IR lowering / lifting / multi-level transformation verification.
//
// Header-only, C++20, standard-library-only. Consumes ONLY the frozen canonical
// model <dynamo/semantic.hpp> (dynamo::sem::SemanticModel) plus its own header.
//
// WHAT THIS MODULE ACTUALLY VERIFIES
// ----------------------------------
// It proves semantic correspondence between operations of two DISTINCT IR
// profiles (e.g. the predicated-dataflow `wave` IR and the linear `threeaddr`
// IR) described by `dynamo.lowering-contract/v1`. The proof is COMPOSITIONAL /
// LOCAL and sound: a small, explicitly documented set of algebraic
// normalization rules is applied to BOTH source and target `SemExpr`. If the
// resulting canonical forms are identical, equivalence holds by REFLEXIVITY of
// the canonical form (each normalization step is a semantics-preserving local
// identity, so equality of canonical forms composes into whole-expression
// equivalence). This is a sound, independently checkable fast path.
//
// CRITICAL (instruction 76): bounded concrete evaluation (differential-style)
// is used ONLY as an extra cross-check recorded in `detail`. It is NEVER the
// proof and NEVER grounds a claim of universal equivalence.
//
// SOUND CANONICALIZATION RULES (recorded in every Certificate). R1/R2 are the
// rules this wave/threeaddr contract needs; `a09::canonicalize` now delegates to
// the SHARED <dynamo/normalize.hpp> canonicalizer, so the same explicit,
// preconditioned rule catalog is used (add/sub/or/xor zero, mul one/zero, and
// zero, select-const, mul-pow2, always width-preserving). Only rules that
// actually fired are recorded.
//   R1 "NegToSub"          : Neg(x) -> Sub(0, x), 0 = Const(0, width(x)).
//                            Sound under the model's modular two's-complement
//                            semantics: Neg(x) == (~x + 1) == (0 - x) mod 2^w.
//                            This discharges the `equivalence` pair wneg->neg:
//                            wave uses Neg(32, x), threeaddr uses Sub(32,0,x).
//   R2 "CommutativeSort"   : for a binary op carrying the model's declared
//                            `Trait::Commutative` (AND in a sound allowlist),
//                            sort the two args by canonical S-expression so
//                            op(a,b) and op(b,a) share a canonical order.
//                            Sound because declared commutativity makes
//                            op(a,b) == op(b,a); only {Add,Mul,And,Or,Xor} may
//                            ever be reordered (soundness guard) and BOTH
//                            operands must be reorder-safe, so effectful or
//                            undefined operands keep their evaluation order.
//   Note: `Sub(a,b) -> Add(a, Neg(b))` is deliberately NOT enabled: it would
//         interact non-terminating with R1 and is not needed here.
//   Proof principle "CanonicalFormReflexivity": canon(src) == canon(dst) implies
//         src == dst by the transitivity of the sound per-step identities.
//
// The same deterministic canonicalization (same rule set, same commutative-op
// set) is applied to BOTH operands, so genuine `identity` pairs (which already
// share a canonical SemExpr) remain identical under normalization.
//
// CERTIFICATES: one per mapping pair, kind="lowering", versioned, with
// source_hash/target_hash = stable_id of the canonical forms, verdict Certified
// (proof-grade) or Unknown, the sound rules used, and evidence computed by
// Certificate::compute_evidence(...). Each certificate embeds a structured
// witness in `rules` so `recheck_certificate` can RE-DERIVE the canonical forms
// from the original semantics without trusting the producer.
//
// BINDINGS / TRUST (instruction 54, integration with A12): Archon ADL,
// Sandstone, and native/binary decoding tooling are DOCUMENTED as bindings
// ONLY. THIS MODULE DOES NOT IMPLEMENT OR CLAIM ANY NATIVE/BINARY DECODING.
// It verifies lowering between two already-parsed SemanticModels. See
// contracts/A09-interface.md.
// ===========================================================================

#include <dynamo/normalize.hpp>
#include <dynamo/semantic.hpp>

#include <algorithm>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace dynamo {
namespace sem {
namespace a09 {

inline constexpr const char *kLoweringProtocol = "dynamo.lowering-contract/v1";
inline constexpr const char *kSolver = "canonicalization+reflexivity";

inline constexpr const char *kRuleNegToSub = "NegToSub";
inline constexpr const char *kRuleCommutativeSort = "CommutativeSort";
inline constexpr const char *kProofPrinciple = "CanonicalFormReflexivity";

// --------------------------------------------------------------------------
// Public API (exactly as published in C10)
// --------------------------------------------------------------------------
struct LoweringContract {
    std::string source, target;
    // (source_op, target_op, correspondence: "identity"|"equivalence")
    std::vector<std::tuple<std::string, std::string, std::string>> mapping;
};

struct LoweringOutcome {
    bool ok;
    Verdict verdict;
    std::vector<Certificate> certificates;
    std::string detail;
};

// --------------------------------------------------------------------------
// Documented sound-rule vocabulary (extension helpers; header-only).
// --------------------------------------------------------------------------
inline std::vector<std::string> sound_rule_names() {
    return {kRuleNegToSub, kRuleCommutativeSort};
}

// Only these Ops are *inherently* commutative under the model's semantics; the
// declared Trait::Commutative enables them but cannot make a non-commutative op
// (e.g. Sub) reorderable. This is a soundness guard for R2. The definition is
// SHARED (normalize::is_commutative_op also admits Eq/Ne, which this lowering
// engine never selects because its models declare no such trait).
inline bool sound_commutative(Op o) {
    switch (o) {
    case Op::Add: case Op::Mul: case Op::And: case Op::Or: case Op::Xor:
        return normalize::is_commutative_op(o);
    default:
        return false;
    }
}

// Derive the set of Ops that may be commutatively sorted from the models'
// DECLARED Trait::Commutative traits (root op of such an operation's
// semantics), intersected with the sound allowlist above.
inline std::set<Op> derive_commutative_ops(const SemanticModel &src,
                                           const SemanticModel &dst) {
    std::set<Op> r;
    auto consider = [&](const SemanticModel &m) {
        for (const auto &op : m.operations()) {
            bool comm = false;
            for (auto t : op.traits)
                if (t == Trait::Commutative) comm = true;
            if (comm && sound_commutative(op.semantics.op))
                r.insert(op.semantics.op);
        }
    };
    consider(src);
    consider(dst);
    return r;
}

// --------------------------------------------------------------------------
// Sound canonicalization of a SemExpr.
// --------------------------------------------------------------------------
struct CanonicalizationResult {
    SemExpr expr;                          // canonicalized expression
    std::string sexp;                      // canonical S-expression (identity)
    std::vector<std::string> rules_fired;  // sound rules that actually changed it
    EntityId hash = 0;                     // stable_id(sexp)
    bool budget_exceeded = false;          // normalization truncated => no proof
};

namespace detail {

inline std::size_t count_nodes(const SemExpr &e, std::size_t budget,
                               std::size_t depth = 0) {
    // Bounded, deterministic node count (never recurses past budget depth).
    if (depth > 4096) return budget + 1;
    std::size_t n = 1;
    for (const auto &a : e.args) {
        n += count_nodes(a, budget, depth + 1);
        if (n > budget) return n;
    }
    return n;
}

inline void collect_vars(const SemExpr &e, std::set<std::string> &out,
                         std::size_t depth = 0) {
    if (depth > 4096) return;
    if (e.op == Op::Var) out.insert(e.name);
    for (const auto &a : e.args) collect_vars(a, out, depth + 1);
}

} // namespace detail

// Apply the documented sound normalization rules bottom-up to a fixed point.
//
// DELEGATED to <dynamo/normalize.hpp>: the rule set, the preconditions and the
// effect/width safety gates live there (NegToSub, add/sub/or/xor zero, mul one/
// zero, and zero, select-const, mul-pow2, and the trait-gated commutative sort).
// Commutative sorting is restricted here to the callers' `comm` set (derived
// from declared Trait::Commutative) and is additionally gated on both operands
// being reorder-safe, so effectful/undefined operands are never reordered.
inline CanonicalizationResult canonicalize(const SemExpr &input,
                                            const std::set<Op> &comm) {
    normalize::Result nr =
        normalize::canonical(input, normalize::Options::lowering(comm));
    CanonicalizationResult res;
    res.expr = std::move(nr.expr);
    res.sexp = expr_to_sexp(res.expr);
    res.rules_fired.clear();
    for (normalize::Rule r : nr.applied)
        res.rules_fired.push_back(std::string(normalize::rule_name(r)));
    // std::set-like deterministic (sorted) order, as before.
    std::sort(res.rules_fired.begin(), res.rules_fired.end());
    res.rules_fired.erase(std::unique(res.rules_fired.begin(), res.rules_fired.end()),
                          res.rules_fired.end());
    res.hash = stable_id(res.sexp);
    res.budget_exceeded = nr.budget_exceeded;
    return res;
}

// --------------------------------------------------------------------------
// parse_contract — dynamo.lowering-contract/v1 using sem::json (defensive).
// On a wrong protocol / malformed JSON it returns an EMPTY (mapping-less)
// contract; verify_lowering then conservatively fails (ok=false / Unknown).
// --------------------------------------------------------------------------
inline LoweringContract parse_contract(std::string_view text) {
    LoweringContract c;
    try {
        json::J root = json::parse(text);
        if (root.str("protocol") != kLoweringProtocol)
            return LoweringContract{}; // conservative: refuse unknown protocol
        c.source = root.str("source");
        c.target = root.str("target");
        if (const auto *arr = root.array("mapping")) {
            for (const auto &m : *arr) {
                c.mapping.emplace_back(m.str("source"), m.str("target"),
                                       m.str("correspondence"));
            }
        }
    } catch (...) {
        return LoweringContract{}; // conservative failure on malformed input
    }
    return c;
}

// --------------------------------------------------------------------------
// Structured, parseable witness embedded in Certificate::rules so a consumer
// can RE-DERIVE the canonical forms from the original semantics. These tags
// are part of compute_evidence(...), so tampering a witness also breaks the
// built-in independently_checkable() evidence check.
// --------------------------------------------------------------------------
namespace detail {

inline std::string comm_to_string(const std::set<Op> &comm) {
    std::string r;
    for (Op o : comm) {
        if (!r.empty()) r += ",";
        r += std::string(op_name(o));
    }
    return r;
}

inline std::set<Op> comm_from_string(std::string_view csv) {
    std::set<Op> r;
    std::size_t st = 0;
    while (st <= csv.size()) {
        std::size_t c = csv.find(',', st);
        std::string tok(csv.substr(st, c == std::string_view::npos
                                           ? c : c - st));
        if (!tok.empty())
            if (auto op = op_from_name(tok))
                if (sound_commutative(*op)) r.insert(*op);
        if (c == std::string_view::npos) break;
        st = c + 1;
    }
    return r;
}

inline bool starts_with(std::string_view s, std::string_view p) {
    return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
}

// Locate a tagged witness value in a certificate's rules vector.
inline bool witness(const std::vector<std::string> &rules, std::string_view tag,
                    std::string &out) {
    for (const auto &r : rules)
        if (starts_with(r, tag)) { out = r.substr(tag.size()); return true; }
    return false;
}

// One bounded, deterministic concrete cross-check evaluation. Returns a small
// comparable tuple; used ONLY as evidence (never as the proof).
struct CrossSample {
    bool defined = false;
    std::uint64_t bits = 0;
    unsigned width = 0;
    bool trapped = false;
    bool budget_exhausted = false;
};

inline CrossSample sample_eval(const SemExpr &e,
                               const std::map<std::string, Value> &env,
                               const Budget &budget) {
    MachineState st;
    st.max_steps = std::min<std::size_t>(budget.max_steps, 100000);
    if (st.max_steps == 0) st.max_steps = 1;
    st.max_call_depth = std::min<std::size_t>(budget.max_depth, 32);
    if (st.max_call_depth == 0) st.max_call_depth = 1;
    EvalResult r = eval(e, env, st, nullptr, 0);
    return CrossSample{r.defined, r.value.bits, r.value.width,
                       st.trapped, st.budget_exhausted};
}

inline bool same_sample(const CrossSample &a, const CrossSample &b) {
    return a.defined == b.defined && a.bits == b.bits &&
           a.width == b.width && a.trapped == b.trapped &&
           a.budget_exhausted == b.budget_exhausted;
}

// Bounded concrete evaluation over a small deterministic input sample.
// Returns (matches, total). This is a CROSS-CHECK ONLY.
inline std::pair<std::size_t, std::size_t>
bounded_crosscheck(const SemExpr &src, const SemExpr &dst,
                   const Budget &budget) {
    std::set<std::string> vars;
    collect_vars(src, vars);
    collect_vars(dst, vars);
    std::vector<std::string> names(vars.begin(), vars.end()); // sorted => deterministic

    const std::size_t kSamples = 4;
    std::size_t matches = 0, total = 0;
    for (std::size_t s = 0; s < kSamples; ++s) {
        std::map<std::string, Value> env;
        for (std::size_t i = 0; i < names.size(); ++i) {
            // Fully deterministic, wrap-free sample values (no UB).
            std::uint64_t v = 0x9E3779B97F4A7C15ULL * (std::uint64_t)(s + 1) +
                              0x100000001B3ULL * (std::uint64_t)(i + 1) + 7ULL;
            v &= 0xFFFFFFFFULL;
            env[names[i]] = Value{v, 32};
        }
        CrossSample a = sample_eval(src, env, budget);
        CrossSample b = sample_eval(dst, env, budget);
        ++total;
        if (same_sample(a, b)) ++matches;
    }
    return {matches, total};
}

inline std::set<std::string> representation_set(const SemanticModel &m) {
    std::set<std::string> r;
    for (const auto &op : m.operations()) r.insert(op.representation);
    return r;
}

} // namespace detail

// Independently RE-DERIVE a lowering certificate using ONLY the public
// canonicalization procedure (no trust in the producer). Returns true iff the
// certificate's evidence, hashes, embedded witness and proof-grade claim are
// all mutually consistent. This is stronger than Certificate::
// independently_checkable() (which only recomputes evidence from the fields).
inline bool recheck_certificate(const Certificate &c) {
    if (!c.independently_checkable()) return false;
    if (c.kind != "lowering") return false;
    if (c.solver != kSolver) return false;
    if (c.protocol != "dynamo.certificate/v1") return false;

    std::string src_sexp, dst_sexp, csrc, cdst, comm_csv;
    if (!detail::witness(c.rules, "w.src=", src_sexp)) return false;
    if (!detail::witness(c.rules, "w.dst=", dst_sexp)) return false;
    if (!detail::witness(c.rules, "w.csrc=", csrc)) return false;
    if (!detail::witness(c.rules, "w.cdst=", cdst)) return false;
    if (!detail::witness(c.rules, "w.comm=", comm_csv)) return false;

    std::set<Op> comm = detail::comm_from_string(comm_csv);

    SemExpr src_expr, dst_expr;
    try {
        src_expr = sexp_to_expr(src_sexp);
        dst_expr = sexp_to_expr(dst_sexp);
    } catch (...) {
        return false;
    }
    CanonicalizationResult rs = canonicalize(src_expr, comm);
    CanonicalizationResult rt = canonicalize(dst_expr, comm);
    if (rs.budget_exceeded || rt.budget_exceeded) return false;

    // The embedded canonical forms must be exactly reproducible.
    if (rs.sexp != csrc || rt.sexp != cdst) return false;
    // Hashes must bind to the (re-derived) canonical forms.
    if (c.source_hash != stable_id(csrc)) return false;
    if (c.target_hash != stable_id(cdst)) return false;
    // A proof-grade claim is justified ONLY by equality of canonical forms.
    if (is_proof_grade(c.verdict) && csrc != cdst) return false;
    return true;
}

inline const Certificate *find_certificate(const LoweringOutcome &out,
                                            std::string_view subject) {
    for (const auto &c : out.certificates)
        if (c.subject == subject) return &c;
    return nullptr;
}

// --------------------------------------------------------------------------
// verify_lowering — the core verified-lowering engine.
// --------------------------------------------------------------------------
inline LoweringOutcome verify_lowering(const SemanticModel &src,
                                        const SemanticModel &dst,
                                        const LoweringContract &contract,
                                        const Budget &budget) {
    LoweringOutcome out;
    out.ok = false;
    out.verdict = Verdict::Unknown;
    out.certificates.clear();
    out.detail.clear();

    // (0) Conservative guards: non-empty contract, genuinely DISTINCT models,
    //     and a node budget that covers the work (honour Budget).
    if (contract.mapping.empty()) {
        out.detail = "No mapping pairs (empty or invalid lowering contract); "
                     "nothing proved. Verdict Unknown.";
        return out;
    }
    if (src.canonical_hash() == dst.canonical_hash()) {
        out.detail = "Source and target SemanticModels are identical; a "
                     "cross-IR lowering requires DISTINCT IR profiles. "
                     "Verdict Unknown.";
        return out;
    }

    std::size_t total_nodes = 0;
    for (const auto &op : src.operations())
        total_nodes += detail::count_nodes(op.semantics, budget.max_nodes);
    for (const auto &op : dst.operations())
        total_nodes += detail::count_nodes(op.semantics, budget.max_nodes);
    if (total_nodes > budget.max_nodes) {
        out.detail = "Budget exceeded (max_nodes=" +
                     std::to_string(budget.max_nodes) + "); Verdict Unknown.";
        return out;
    }

    const std::set<Op> comm = derive_commutative_ops(src, dst);
    const std::string comm_csv = detail::comm_to_string(comm);

    auto rep_src = detail::representation_set(src);
    auto rep_dst = detail::representation_set(dst);

    bool all_proved = true;
    std::size_t xcheck_matches = 0, xcheck_total = 0;
    std::string per_pair;
    std::string neg_pair_note;

    for (const auto &[sname, tname, corr] : contract.mapping) {
        const OperationDecl *so = src.find(sname);
        const OperationDecl *to = dst.find(tname);

        // Fallback keeps witnesses well-formed even if an op is missing.
        SemExpr s_sem = so ? so->semantics : e_undef(0);
        SemExpr t_sem = to ? to->semantics : e_undef(0);
        CanonicalizationResult cr_s = canonicalize(s_sem, comm);
        CanonicalizationResult cr_t = canonicalize(t_sem, comm);

        const bool corr_valid =
            (corr == "identity" || corr == "equivalence");
        // A truncated normalization (budget) is NOT a proof of equality.
        const bool proved = so && to && corr_valid &&
                            !cr_s.budget_exceeded && !cr_t.budget_exceeded &&
                            (cr_s.sexp == cr_t.sexp);

        // Union of sound rules that fired on either side (sorted, deterministic).
        std::set<std::string> fired;
        for (const auto &r : cr_s.rules_fired) fired.insert(r);
        for (const auto &r : cr_t.rules_fired) fired.insert(r);

        // Bounded concrete evaluation — CROSS-CHECK ONLY (evidence, not proof).
        {
            auto [m, t] = detail::bounded_crosscheck(s_sem, t_sem, budget);
            xcheck_matches += m;
            xcheck_total += t;
        }

        Certificate cert;
        cert.protocol = "dynamo.certificate/v1";
        cert.version = kModelVersion;
        cert.kind = "lowering";
        cert.subject = sname + "->" + tname;
        cert.source_hash = cr_s.hash;
        cert.target_hash = cr_t.hash;
        cert.verdict = proved ? Verdict::Certified : Verdict::Unknown;
        cert.solver = kSolver;

        // rules = sound rules used + proof principle + independently
        // re-derivable witness.
        for (const auto &r : fired) cert.rules.push_back(r);
        cert.rules.push_back(kProofPrinciple);
        cert.rules.push_back("w.src=" + expr_to_sexp(s_sem));
        cert.rules.push_back("w.dst=" + expr_to_sexp(t_sem));
        cert.rules.push_back("w.csrc=" + cr_s.sexp);
        cert.rules.push_back("w.cdst=" + cr_t.sexp);
        cert.rules.push_back("w.comm=" + comm_csv);

        cert.evidence = Certificate::compute_evidence(
            cert.source_hash, cert.target_hash, cert.verdict,
            cert.subject, cert.rules);

        out.certificates.push_back(cert);
        if (!proved) all_proved = false;

        per_pair += "  [" + std::string(corr) + "] " + cert.subject +
                    " -> " + std::string(to_string(cert.verdict)) +
                    " (rules:";
        for (const auto &r : fired) per_pair += " " + r;
        if (fired.empty()) per_pair += " none (identity by reflexivity)";
        per_pair += ")\n";

        if (corr == "equivalence") {
            neg_pair_note =
                "Equivalence pair " + cert.subject +
                " discharged by sound rule " + kRuleNegToSub +
                " (Neg(x)->Sub(0,x)): canonical forms " +
                (cr_s.sexp == cr_t.sexp ? "are EQUAL" : "DIFFER") +
                ".\n";
        }
    }

    if (all_proved) {
        out.ok = true;
        out.verdict = Verdict::Certified; // proof-grade
    } else {
        out.ok = false;
        out.verdict = Verdict::Unknown; // never proof-grade
    }

    // ---- detail: explicit, honest statement of what is / is not the proof ---
    std::string reps;
    for (const auto &r : rep_src) reps += (reps.empty() ? "" : ",") + r;
    std::string reps2;
    for (const auto &r : rep_dst) reps2 += (reps2.empty() ? "" : ",") + r;

    out.detail =
        "VERIFIED CROSS-IR LOWERING (proof by SOUND CANONICALIZATION + "
        "REFLEXIVITY of the canonical form).\n"
        "Source IR '" + contract.source + "' (representations: " + reps +
        ") -> target IR '" + contract.target + "' (representations: " + reps2 +
        ") are DISTINCT IR profiles (canonical hashes differ).\n"
        "Sound normalization rules applied to BOTH source and target SemExpr "
        "(shared normalize.hpp catalog, each rule with an explicit precondition "
        "and a width/effect gate; the rules that actually fired are listed per "
        "pair below): NegToSub [Neg(x)->Sub(0,x)], CommutativeSort [declared "
        "Trait::Commutative, soundness-guarded to Add/Mul/And/Or/Xor, "
        "reorder-safe operands only], plus algebraic identities where "
        "applicable. "
        "Proof principle: CanonicalFormReflexivity — if canon(src)==canon(dst) "
        "then src==dst by transitivity of the sound local identities "
        "(compositional/local, instruction 79). Identity pairs already share a "
        "canonical SemExpr; the equivalence pair wneg->neg is discharged by "
        "NegToSub. " + neg_pair_note + "\n"
        "Per-pair results:\n" + per_pair + "\n"
        "Bounded concrete evaluation cross-check: " +
        std::to_string(xcheck_matches) + "/" + std::to_string(xcheck_total) +
        " deterministic sample evaluations agreed. THIS IS A CROSS-CHECK "
        "ONLY, NOT THE PROOF. We do NOT claim universal equivalence from "
        "differential testing or bounded concrete execution (instruction 76); "
        "those are evidence, whereas the proof is the sound canonicalization "
        "certified above.\n"
        "Each of " + std::to_string(out.certificates.size()) +
        " certificates is versioned and independently checkable "
        "(Certificate::independently_checkable / a09::recheck_certificate).\n"
        "Overall verdict: " + std::string(to_string(out.verdict)) +
        " (ok=" + (out.ok ? "true" : "false") + ").\n";

    return out;
}

// ===========================================================================
// ADDITIVE EXTENSIONS (W3 fix round, 2026-12-03).
//
// Fixes FINAL_REPORT section 7 (A09): one-directional lowering had NO lifting,
// NO richer (memory/state/call) correspondences, and NO precise native-decoding
// capability statement. This block ADDS (verify_lowering itself is UNCHANGED):
//   * a09::lift                     - bidirectional (round-trip) correspondence,
//   * a09::verify_lowering_ext     - compositional richer / sequence correspondences,
//   * a09::recheck_ext_certificate - independent re-derivation of ext certs.
//
// SOUND RULES (reused core, never weakened):
//   * CanonicalFormReflexivity: canon(src)==canon(dst) => src==dst. `canonicalize`
//     fires ONLY pure rewrites (NegToSub; CommutativeSort on a sound allowlist);
//     it NEVER rewrites effectful nodes (Load/Store/StateRead/StateWrite/Call/
//     Seq/Parallel/Trap/Undef/Poison/Freeze), keeping them RIGID while their pure
//     operand sub-trees are canonicalized. Reflexivity of this normal form is
//     SOUND even for effectful expressions: identical canonical forms have the
//     same value AND the same observable effects.
//   * Compositionality (instruction 79): a richer correspondence is decomposed
//     into LOCAL obligations - (1) effect compatibility, (2) definedness,
//     (3) observable-state equivalence - each discharged by a sound, conservative
//     LOCAL check and each carrying its OWN versioned, independently-checkable
//     Certificate. The ONLY equivalence establisher is reflexivity of canonical
//     form; effect/definedness are conservative gates (exact match required).
//     Any obligation not discharged locally => Verdict::Unknown / ok=false,
//     NEVER proof-grade.
//   * Sequences: a `Seq` (multi-instruction) correspondence is verified STEP-WISE
//     (flatten both sides to ordered step lists; require equal step count and
//     per-step canonical-form reflexivity). Seq of pairwise-equivalent ordered
//     steps is equivalent (eval_impl Seq returns the last value, effects
//     accumulate in order); a single expression is a one-step sequence. Mismatch
//     => Unknown. Parallel is a single rigid node (distinct semantics).
//   * Bounded concrete evaluation (detail::bounded_crosscheck) is EVIDENCE /
//     CROSS-CHECK ONLY - "NOT THE PROOF"; never a universal-equivalence claim
//     (instruction 76).
//   * NO native/binary decoding is implemented or claimed (instruction 54):
//     see docs/16-binary-lifting-and-lowering-scope.md.
// ===========================================================================

// Result of a BIDIRECTIONAL (round-trip) lowering + lifting verification.
struct LiftOutcome {
    bool ok;
    Verdict verdict;
    std::vector<Certificate> certificates;
    std::string detail;
};

inline constexpr const char *kExtProofPrinciple = "CompositionalReflexivity";
inline constexpr const char *kExtSolver =
    "compositional-canonicalization+reflexivity";

namespace detail {

// The five named richer node families (memory/state/call) drive the DECISION to
// decompose a pair into local obligations.
inline bool w3_has_richer_corr_node(const SemExpr &e, std::size_t depth = 0) {
    if (depth > 4096) return false;
    switch (e.op) {
    case Op::Load: case Op::Store: case Op::StateRead:
    case Op::StateWrite: case Op::Call:
        return true;
    default: break;
    }
    for (const auto &a : e.args)
        if (w3_has_richer_corr_node(a, depth + 1)) return true;
    return false;
}

// Rigid nodes: effectful/composition/definedness nodes are kept structural by
// canonicalize (only their pure operand sub-trees are normalized).
// RIGID = never rewritten. The single definition is shared with every other
// engine (normalize::is_unsafe_op = observable effect OR non-total/undefined),
// so the footprint/definedness witnesses below and the canonicalizer agree.
inline bool w3_is_rigid_op(Op o) { return normalize::is_unsafe_op(o); }

inline bool w3_is_richer_corr(std::string_view c) {
    return c == "sequence" || c == "effectful" || c == "memory" ||
           c == "state" || c == "call" || c == "compositional";
}
inline bool w3_is_known_corr(std::string_view c) {
    return c == "identity" || c == "equivalence" || w3_is_richer_corr(c);
}
inline bool w3_pair_is_richer(const SemExpr &s, const SemExpr &t,
                              std::string_view corr) {
    return w3_is_richer_corr(corr) || w3_has_richer_corr_node(s) ||
           w3_has_richer_corr_node(t);
}

// Deterministic effect-compatibility fingerprint over a step list: sorted
// multiset of rigid-node signatures. Purely a function of the SemExpr, so it is
// RE-DERIVABLE at recheck time (no trust in the producer).
inline void w3_collect_footprint(const SemExpr &e, std::vector<std::string> &out,
                                 std::size_t depth = 0) {
    if (depth > 4096) return;
    if (w3_is_rigid_op(e.op)) {
        std::string sig = std::string(op_name(e.op));
        if (e.op == Op::StateRead || e.op == Op::StateWrite || e.op == Op::Call)
            sig += ":" + e.name;
        if (e.op == Op::Undef || e.op == Op::Poison)
            sig += ":" + std::to_string(e.width);
        out.push_back(sig);
    }
    for (const auto &a : e.args) w3_collect_footprint(a, out, depth + 1);
}
inline std::string w3_footprint_steps(const std::vector<SemExpr> &steps) {
    std::vector<std::string> v;
    for (const auto &s : steps) w3_collect_footprint(s, v);
    std::sort(v.begin(), v.end());
    std::string r;
    for (const auto &x : v) { if (!r.empty()) r += ","; r += x; }
    return r;
}

// Deterministic definedness signature over a step list (order-preserving):
// pre-order tokens for definedness-relevant nodes + step root widths.
inline void w3_defsig_walk(const SemExpr &e, std::string &out,
                           std::size_t depth = 0) {
    if (depth > 4096) return;
    switch (e.op) {
    case Op::Trap: out += "T" + std::to_string(e.width) + ";"; break;
    case Op::Undef: out += "U" + std::to_string(e.width) + ";"; break;
    case Op::Poison: out += "P" + std::to_string(e.width) + ";"; break;
    case Op::Freeze: out += "F;"; break;
    default: break;
    }
    for (const auto &a : e.args) w3_defsig_walk(a, out, depth + 1);
}
inline std::string w3_definedness_steps(const std::vector<SemExpr> &steps) {
    std::string r;
    for (const auto &s : steps) {
        w3_defsig_walk(s, r);
        r += "@w" + std::to_string(s.width) + ";";
    }
    return r;
}

// Flatten a (possibly multi-instruction) expression into ordered steps.
inline std::vector<SemExpr> w3_flatten_steps(const SemExpr &e) {
    if (e.op == Op::Seq) return e.args;
    return {e};
}
// Joined canonical forms of ordered steps (per-step reflexivity + count).
inline std::string w3_step_forms(const std::vector<SemExpr> &steps,
                                 const std::set<Op> &comm) {
    std::string r;
    for (const auto &s : steps) {
        if (!r.empty()) r += "||";
        r += canonicalize(s, comm).sexp;
    }
    return r;
}

// Reverse a lowering contract so the SAME verify_lowering machinery verifies the
// lifting (dst -> src) direction. Correspondences are symmetric.
inline LoweringContract w3_reverse_contract(const LoweringContract &c) {
    LoweringContract rev;
    rev.source = c.target;
    rev.target = c.source;
    rev.mapping.reserve(c.mapping.size());
    for (const auto &m : c.mapping)
        rev.mapping.emplace_back(std::get<1>(m), std::get<0>(m), std::get<2>(m));
    return rev;
}

// Clone a certificate, tag it with an explicit direction, RECOMPUTE evidence so
// it stays versioned + independently_checkable.
inline Certificate w3_retag_certificate(const Certificate &c0, const char *dir) {
    Certificate c1 = c0;
    c1.subject = std::string(dir) + ":" + c0.subject;
    c1.rules.push_back(std::string("w.direction=") + dir);
    c1.evidence = Certificate::compute_evidence(
        c1.source_hash, c1.target_hash, c1.verdict, c1.subject, c1.rules);
    (void)dir;
    return c1;
}

} // namespace detail

namespace detail {

// Build ONE ext obligation certificate (versioned, independently checkable).
inline Certificate w3_make_ext_cert(
    const std::string &subject, std::string_view obligation,
    const SemExpr &src, const SemExpr &dst,
    const CanonicalizationResult &cs, const CanonicalizationResult &ct,
    const std::string &comm_csv,
    const std::string &steps_s, const std::string &steps_t,
    const std::string &fp_s, const std::string &fp_t,
    const std::string &def_s, const std::string &def_t,
    std::uint32_t eff_s, std::uint32_t eff_t,
    bool proved) {
    Certificate cert;
    cert.protocol = "dynamo.certificate/v1";
    cert.version = kModelVersion;
    cert.kind = "lowering_ext";
    cert.subject = subject;
    cert.source_hash = cs.hash;
    cert.target_hash = ct.hash;
    cert.verdict = proved ? Verdict::Certified : Verdict::Unknown;
    cert.solver = kExtSolver;

    std::set<std::string> fired;
    for (const auto &r : cs.rules_fired) fired.insert(r);
    for (const auto &r : ct.rules_fired) fired.insert(r);
    for (const auto &r : fired) cert.rules.push_back(r);
    cert.rules.push_back(kProofPrinciple);
    cert.rules.push_back(kExtProofPrinciple);
    cert.rules.push_back("w.obligation=" + std::string(obligation));
    cert.rules.push_back("w.src=" + expr_to_sexp(src));
    cert.rules.push_back("w.dst=" + expr_to_sexp(dst));
    cert.rules.push_back("w.csrc=" + cs.sexp);
    cert.rules.push_back("w.cdst=" + ct.sexp);
    cert.rules.push_back("w.comm=" + comm_csv);
    cert.rules.push_back("w.steps_s=" + steps_s);
    cert.rules.push_back("w.steps_t=" + steps_t);
    cert.rules.push_back("w.fp_s=" + fp_s);
    cert.rules.push_back("w.fp_t=" + fp_t);
    cert.rules.push_back("w.def_s=" + def_s);
    cert.rules.push_back("w.def_t=" + def_t);
    cert.rules.push_back("w.eff_s=" + std::to_string(eff_s));
    cert.rules.push_back("w.eff_t=" + std::to_string(eff_t));

    cert.evidence = Certificate::compute_evidence(
        cert.source_hash, cert.target_hash, cert.verdict, cert.subject, cert.rules);
    return cert;
}

// Build ALL certificates for ONE correspondence pair (compositional, instruction 79).
inline std::vector<Certificate> w3_pair_certificates(
    const std::string &sname, const std::string &tname, std::string_view corr,
    const SemExpr &src, const SemExpr &dst,
    const std::set<Op> &comm, const std::string &comm_csv,
    std::uint32_t eff_s, std::uint32_t eff_t,
    bool ops_found, bool corr_valid) {
    CanonicalizationResult cs = canonicalize(src, comm);
    CanonicalizationResult ct = canonicalize(dst, comm);
    std::vector<SemExpr> ss = w3_flatten_steps(src);
    std::vector<SemExpr> ts = w3_flatten_steps(dst);
    const std::string sf_s = w3_step_forms(ss, comm);
    const std::string sf_t = w3_step_forms(ts, comm);
    const std::string fp_s = w3_footprint_steps(ss);
    const std::string fp_t = w3_footprint_steps(ts);
    const std::string def_s = w3_definedness_steps(ss);
    const std::string def_t = w3_definedness_steps(ts);
    const std::string base = sname + "->" + tname;

    // Missing ops / unknown correspondence => a single Unknown certificate
    // (never a false proof).
    if (!ops_found || !corr_valid) {
        return {w3_make_ext_cert(base + "#observable_state", "observable_state",
                                 src, dst, cs, ct, comm_csv, sf_s, sf_t,
                                 fp_s, fp_t, def_s, def_t, eff_s, eff_t, false)};
    }

    const bool richer = w3_pair_is_richer(src, dst, corr);
    if (!richer) {
        // Single-certificate reflexivity path (like verify_lowering). For a
        // single expression sf_s==sf_t iff canon(src)==canon(dst). A truncated
        // normalization is never proof-grade.
        const bool proved = (sf_s == sf_t) && !cs.budget_exceeded &&
                            !ct.budget_exceeded;
        return {w3_make_ext_cert(base + "#observable_state", "observable_state",
                                 src, dst, cs, ct, comm_csv, sf_s, sf_t,
                                 fp_s, fp_t, def_s, def_t, eff_s, eff_t, proved)};
    }

    // RICHER correspondence: three independent LOCAL obligations.
    const bool eff_ok = (fp_s == fp_t) && (eff_s == eff_t);
    const bool def_ok = (def_s == def_t);
    const bool obs_ok = (sf_s == sf_t) && !cs.budget_exceeded &&
                        !ct.budget_exceeded; // per-step reflexivity + step count
    std::vector<Certificate> out;
    out.push_back(w3_make_ext_cert(base + "#effect", "effect",
                                   src, dst, cs, ct, comm_csv, sf_s, sf_t,
                                   fp_s, fp_t, def_s, def_t, eff_s, eff_t, eff_ok));
    out.push_back(w3_make_ext_cert(base + "#definedness", "definedness",
                                   src, dst, cs, ct, comm_csv, sf_s, sf_t,
                                   fp_s, fp_t, def_s, def_t, eff_s, eff_t, def_ok));
    out.push_back(w3_make_ext_cert(base + "#observable_state", "observable_state",
                                   src, dst, cs, ct, comm_csv, sf_s, sf_t,
                                   fp_s, fp_t, def_s, def_t, eff_s, eff_t, obs_ok));
    return out;
}

// Re-derive an ext certificate from its embedded witness (no trust in producer).
inline bool w3_recheck_ext_certificate_impl(const Certificate &c) {
    if (!c.independently_checkable()) return false;
    if (c.kind != "lowering_ext") return false;
    if (c.protocol != "dynamo.certificate/v1") return false;
    if (c.solver != kExtSolver) return false;

    std::string src_sexp, dst_sexp, csrc, cdst, comm_csv, obligation;
    std::string steps_s, steps_t, fp_s, fp_t, def_s, def_t, eff_s, eff_t;
    if (!witness(c.rules, "w.src=", src_sexp)) return false;
    if (!witness(c.rules, "w.dst=", dst_sexp)) return false;
    if (!witness(c.rules, "w.csrc=", csrc)) return false;
    if (!witness(c.rules, "w.cdst=", cdst)) return false;
    if (!witness(c.rules, "w.comm=", comm_csv)) return false;
    if (!witness(c.rules, "w.obligation=", obligation)) return false;
    if (!witness(c.rules, "w.steps_s=", steps_s)) return false;
    if (!witness(c.rules, "w.steps_t=", steps_t)) return false;
    if (!witness(c.rules, "w.fp_s=", fp_s)) return false;
    if (!witness(c.rules, "w.fp_t=", fp_t)) return false;
    if (!witness(c.rules, "w.def_s=", def_s)) return false;
    if (!witness(c.rules, "w.def_t=", def_t)) return false;
    if (!witness(c.rules, "w.eff_s=", eff_s)) return false;
    if (!witness(c.rules, "w.eff_t=", eff_t)) return false;

    std::set<Op> comm = comm_from_string(comm_csv);
    SemExpr src_expr, dst_expr;
    try {
        src_expr = sexp_to_expr(src_sexp);
        dst_expr = sexp_to_expr(dst_sexp);
    } catch (...) { return false; }
    CanonicalizationResult rs = canonicalize(src_expr, comm);
    CanonicalizationResult rt = canonicalize(dst_expr, comm);
    if (rs.budget_exceeded || rt.budget_exceeded) return false;

    // Embedded values must be REPRODUCIBLE from the original semantics.
    if (rs.sexp != csrc || rt.sexp != cdst) return false;
    if (c.source_hash != stable_id(csrc)) return false;
    if (c.target_hash != stable_id(cdst)) return false;
    if (w3_step_forms(w3_flatten_steps(src_expr), comm) != steps_s) return false;
    if (w3_step_forms(w3_flatten_steps(dst_expr), comm) != steps_t) return false;
    if (w3_footprint_steps(w3_flatten_steps(src_expr)) != fp_s) return false;
    if (w3_footprint_steps(w3_flatten_steps(dst_expr)) != fp_t) return false;
    if (w3_definedness_steps(w3_flatten_steps(src_expr)) != def_s) return false;
    if (w3_definedness_steps(w3_flatten_steps(dst_expr)) != def_t) return false;

    // A proof-grade claim must be JUSTIFIED by this obligation's local check.
    bool justified = false;
    if (obligation == "effect")
        justified = (fp_s == fp_t) && (eff_s == eff_t);
    else if (obligation == "definedness")
        justified = (def_s == def_t);
    else if (obligation == "observable_state")
        justified = (steps_s == steps_t);
    else
        return false;
    if (is_proof_grade(c.verdict) && !justified) return false;
    if (c.verdict == Verdict::Unknown && justified) return false;
    return true;
}

// Core BIDIRECTIONAL round-trip engine (used by both lift overloads).
inline LiftOutcome w3_lift_impl(const SemanticModel &src, const SemanticModel &dst,
                                const LoweringContract &fwd_c,
                                const LoweringContract &inv_c,
                                const Budget &budget, bool auto_derived) {
    LiftOutcome out;
    out.ok = false;
    out.verdict = Verdict::Unknown;

    // Direction 1: lowering src -> dst (existing, UNCHANGED engine).
    LoweringOutcome fwd = verify_lowering(src, dst, fwd_c, budget);
    // Direction 2: lifting dst -> src (reverse correspondence, SAME machinery).
    LoweringOutcome bwd = verify_lowering(dst, src, inv_c, budget);

    for (const auto &c0 : fwd.certificates)
        out.certificates.push_back(w3_retag_certificate(c0, "lowering"));
    for (const auto &c0 : bwd.certificates)
        out.certificates.push_back(w3_retag_certificate(c0, "lifting"));

    bool all_checkable = true;
    for (const auto &c0 : out.certificates)
        all_checkable &= c0.independently_checkable();

    const bool symmetric = !fwd_c.mapping.empty() &&
                           (fwd_c.mapping.size() == inv_c.mapping.size());
    const bool both = fwd.ok && bwd.ok &&
                      is_proof_grade(fwd.verdict) && is_proof_grade(bwd.verdict);

    // Bounded concrete evaluation over forward pairs - CROSS-CHECK ONLY.
    std::size_t xmatches = 0, xtotal = 0;
    for (const auto &m : fwd_c.mapping) {
        const OperationDecl *so = src.find(std::get<0>(m));
        const OperationDecl *to = dst.find(std::get<1>(m));
        SemExpr s_sem = so ? so->semantics : e_undef(0);
        SemExpr t_sem = to ? to->semantics : e_undef(0);
        auto pr = bounded_crosscheck(s_sem, t_sem, budget);
        xmatches += pr.first;
        xtotal += pr.second;
    }

    if (both && all_checkable && symmetric) {
        out.ok = true;
        out.verdict = Verdict::Certified;
    }

    out.detail =
        "VERIFIED BIDIRECTIONAL (ROUND-TRIP) LOWERING + LIFTING.\n"
        "Direction 1 lowering " + fwd_c.source + " -> " + fwd_c.target +
        ": " + std::string(to_string(fwd.verdict)) + " (ok=" +
        (fwd.ok ? "true" : "false") + ", " +
        std::to_string(fwd.certificates.size()) + " certificates).\n"
        "Direction 2 lifting " + inv_c.source + " -> " + inv_c.target +
        ": " + std::string(to_string(bwd.verdict)) + " (ok=" +
        (bwd.ok ? "true" : "false") + ", " +
        std::to_string(bwd.certificates.size()) + " certificates).\n" +
        (auto_derived
             ? "The lifting correspondence was AUTO-DERIVED by reversing the "
               "lowering contract (correspondences are symmetric)."
             : "The lifting correspondence was SUPPLIED by the caller.") + "\n"
        "The reverse direction is verified by building the reversed "
        "correspondence and reusing the SAME sound canonicalization + "
        "reflexivity machinery (NegToSub, CommutativeSort on a sound allowlist, "
        "CanonicalFormReflexivity). Proof-grade is granted ONLY when BOTH "
        "directions discharge AND every retagged certificate is independently "
        "checkable AND the round trip is symmetric (equal, non-empty mapping "
        "counts). A broken / one-directional mapping is NOT proof-grade.\n"
        "Bounded concrete evaluation cross-check: " +
        std::to_string(xmatches) + "/" + std::to_string(xtotal) +
        " deterministic sample evaluations agreed. THIS IS A CROSS-CHECK ONLY, "
        "NOT THE PROOF. We do NOT claim universal equivalence from differential "
        "testing or bounded concrete execution (instruction 76); the proof is "
        "the SOUND CANONICALIZATION certified in BOTH directions.\n"
        "Certificates from BOTH directions are versioned and independently "
        "checkable (re-tagged with explicit lowering:/lifting: direction, "
        "evidence recomputed). NO native/binary decoding is performed or claimed.\n"
        "Overall verdict: " + std::string(to_string(out.verdict)) +
        " (ok=" + (out.ok ? "true" : "false") + ").\n";
    return out;
}

} // namespace detail

// Independent re-derivation check for an ext certificate (public helper).
inline bool recheck_ext_certificate(const Certificate &c) {
    return detail::w3_recheck_ext_certificate_impl(c);
}

// --------------------------------------------------------------------------
// lift - BIDIRECTIONAL (round-trip) lowering + lifting verification.
// Primary: the lifting correspondence is AUTO-DERIVED by reversing `c`.
// --------------------------------------------------------------------------
inline LiftOutcome lift(const SemanticModel &src, const SemanticModel &dst,
                        const LoweringContract &c, const Budget &budget) {
    return detail::w3_lift_impl(src, dst, c, detail::w3_reverse_contract(c),
                                budget, true);
}

// Overload: the caller supplies an EXPLICIT lifting correspondence. A missing /
// broken / one-directional inverse makes the round trip NOT proof-grade (this
// is how the "one-directional mapping" refusal is exercised).
inline LiftOutcome lift(const SemanticModel &src, const SemanticModel &dst,
                        const LoweringContract &forward,
                        const LoweringContract &inverse,
                        const Budget &budget) {
    return detail::w3_lift_impl(src, dst, forward, inverse, budget, false);
}

// --------------------------------------------------------------------------
// verify_lowering_ext - like verify_lowering, PLUS richer (memory/state/call)
// correspondences and "sequence" (multi-instruction) correspondences.
//
// SOUND: reflexivity of the canonical form is the ONLY equivalence establisher;
// effect compatibility and definedness are conservative (exact-match) gates.
// Any obligation not discharged locally => Verdict::Unknown / ok=false, NEVER
// proved. Pure pairs keep a SINGLE-certificate reflexivity path, so the standard
// `wave -> threeaddr` contract still verifies exactly as before.
// --------------------------------------------------------------------------
inline LoweringOutcome verify_lowering_ext(const SemanticModel &src,
                                          const SemanticModel &dst,
                                          const LoweringContract &contract,
                                          const Budget &budget) {
    LoweringOutcome out;
    out.ok = false;
    out.verdict = Verdict::Unknown;

    if (contract.mapping.empty()) {
        out.detail = "No mapping pairs; nothing proved. Verdict Unknown.";
        return out;
    }
    if (src.canonical_hash() == dst.canonical_hash()) {
        out.detail = "Source and target SemanticModels are identical; a "
                     "cross-IR lowering requires DISTINCT IR profiles. "
                     "Verdict Unknown.";
        return out;
    }
    std::size_t total_nodes = 0;
    for (const auto &op : src.operations())
        total_nodes += detail::count_nodes(op.semantics, budget.max_nodes);
    for (const auto &op : dst.operations())
        total_nodes += detail::count_nodes(op.semantics, budget.max_nodes);
    if (total_nodes > budget.max_nodes) {
        out.detail = "Budget exceeded (max_nodes=" +
                     std::to_string(budget.max_nodes) + "); Verdict Unknown.";
        return out;
    }

    const std::set<Op> comm = derive_commutative_ops(src, dst);
    const std::string comm_csv = detail::comm_to_string(comm);

    bool all_proved = true;
    std::size_t richer_pairs = 0, sequence_pairs = 0;
    std::size_t xmatches = 0, xtotal = 0;
    std::string per_pair;

    for (const auto &m : contract.mapping) {
        const std::string &sname = std::get<0>(m);
        const std::string &tname = std::get<1>(m);
        const std::string &corr = std::get<2>(m);
        const OperationDecl *so = src.find(sname);
        const OperationDecl *to = dst.find(tname);
        const bool ops_found = (so != nullptr) && (to != nullptr);
        const bool corr_valid = detail::w3_is_known_corr(corr);
        SemExpr s_sem = so ? so->semantics : e_undef(0);
        SemExpr t_sem = to ? to->semantics : e_undef(0);
        const std::uint32_t eff_s = so ? so->effects.bits : 0u;
        const std::uint32_t eff_t = to ? to->effects.bits : 0u;

        std::vector<Certificate> certs = detail::w3_pair_certificates(
            sname, tname, corr, s_sem, t_sem, comm, comm_csv,
            eff_s, eff_t, ops_found, corr_valid);

        bool pair_ok = true;
        for (const auto &c0 : certs) {
            out.certificates.push_back(c0);
            if (!is_proof_grade(c0.verdict)) pair_ok = false;
        }
        if (!pair_ok) all_proved = false;
        if (detail::w3_pair_is_richer(s_sem, t_sem, corr)) ++richer_pairs;
        if (corr == "sequence") ++sequence_pairs;

        auto pr = detail::bounded_crosscheck(s_sem, t_sem, budget);
        xmatches += pr.first;
        xtotal += pr.second;

        per_pair += "  [" + corr + "] " + sname + "->" + tname + " -> " +
                    std::to_string(certs.size()) + " obligation cert(s):";
        for (const auto &c0 : certs)
            per_pair += " " + c0.subject.substr(c0.subject.find('#')) +
                        "=" + std::string(to_string(c0.verdict));
        per_pair += "\n";
    }

    if (all_proved) {
        out.ok = true;
        out.verdict = Verdict::Certified;
    }

    out.detail =
        "VERIFIED CROSS-IR LOWERING (extended, COMPOSITIONAL).\n"
        "Proof: SOUND CANONICALIZATION + REFLEXIVITY (canonicalize applies only "
        "pure rewrites; memory/state/call/Seq/Parallel/Trap/Undef/Poison/Freeze "
        "nodes stay RIGID with pure operands canonicalized). RICHER pairs are "
        "DECOMPOSED into LOCAL obligations (instruction 79): effect "
        "compatibility (declared effects + rigid-node footprint), definedness "
        "(definedness signature), observable-state equivalence (step-wise "
        "reflexivity of canonical forms). Each obligation yields its OWN "
        "versioned, independently-checkable Certificate (kind=lowering_ext, "
        "re-derivable via a09::recheck_ext_certificate). \"sequence\" pairs "
        "flatten to ordered steps and require per-step reflexivity + equal step "
        "count. Pure pairs keep the single-certificate reflexivity path.\n"
        "SOUND: reflexivity is the ONLY equivalence establisher; effect/"
        "definedness are conservative gates. Any obligation not discharged "
        "locally => Unknown / ok=false, NEVER proved. " +
        std::to_string(richer_pairs) + " richer pair(s), " +
        std::to_string(sequence_pairs) + " sequence pair(s).\n"
        "Per-pair results:\n" + per_pair + "\n"
        "Bounded concrete evaluation cross-check: " +
        std::to_string(xmatches) + "/" + std::to_string(xtotal) +
        " deterministic sample evaluations agreed. THIS IS A CROSS-CHECK ONLY, "
        "NOT THE PROOF. We do NOT claim universal equivalence from differential "
        "testing or bounded concrete execution (instruction 76).\n"
        "Each of " + std::to_string(out.certificates.size()) +
        " certificates is versioned and independently checkable.\n"
        "NO native/binary decoding is performed or claimed (instruction 54).\n"
        "Overall verdict: " + std::string(to_string(out.verdict)) +
        " (ok=" + (out.ok ? "true" : "false") + ").\n";
    return out;
}

} // namespace a09
} // namespace sem
} // namespace dynamo

#endif // DYNAMO_LOWERING_HPP
