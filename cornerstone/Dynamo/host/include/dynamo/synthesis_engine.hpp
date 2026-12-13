#ifndef DYNAMO_SYNTHESIS_ENGINE_HPP
#define DYNAMO_SYNTHESIS_ENGINE_HPP

// ===========================================================================
// A07 - scalable, bounded program synthesis / superoptimization.
// Namespace: dynamo::sem::a07. Header-only. Depends ONLY on the frozen
// <dynamo/semantic.hpp> (canonical model C00).
//
// Design (instructions 43-46, 44, 74):
//   * Eager recursive candidate materialization is REPLACED by a lazy,
//     cost-ordered, on-demand `CandidateStream` (next()). Cost levels are built
//     one at a time, only when the previous level is drained.
//   * Enumeration is MEMOIZED by exact canonical commutation-sorted terms,
//     so commutative duplicates are collapsed (memoized dedup),
//     and pruned by canonicalization / node / depth budgets.
//   * ONE BudgetLedger (a single shared work counter) is decremented by BOTH
//     candidate generation AND candidate verification, so generation and
//     verification share one global resource budget.
//   * Counterexamples are cached and REUSED: bounded, distinct refuting inputs
//     are moved ahead of the other samples for all subsequent candidates.
//   * EVERY adopted candidate is independently verified. Adoption requires a
//     SOUND proof: structural reflexivity / canonical-form identity with the
//     target, backed by a proof-grade, independently-checkable Certificate
//     (Verdict::Certified). Bounded concrete evaluation can only DISPROVE or
//     remain INCONCLUSIVE; it is a cross-check, NEVER a proof. No candidate is
//     ever adopted on solver-unknown/timeout/inconclusive.
//
// Pebble bindings (composition glue only - algorithms are NOT reimplemented):
//   * headstone/SMTLIB2  - solver-backed equivalence discharge (trust: backend,
//     used by the legacy adapter; this module does not call it directly).
//   * moonstone/supersonic - bounded integer-expression CEGIS (trust: heuristic
//     search, evidence-only).
//   * novostone/ActionSemantics - .acsem grammar/synthesis targets (trust:
//     specification-driven, evidence-only unless proof-carrying).
//   This module consumes ONLY the frozen canonical model; it emits a sound
//   reflexivity certificate of its own rather than trusting any Pebble verdict.
// ===========================================================================
#include <dynamo/normalize.hpp>
#include <dynamo/semantic.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace dynamo {
namespace sem {
namespace a07 {

// --------------------------------------------------------------------------
// 1. Canonicalization + semantic hashing
//
// DELEGATED to the single shared, effect-safe implementation in
// <dynamo/normalize.hpp>. This module deliberately uses the STRUCTURAL policy
// (commutation sort only, no elimination rules): `semantic_hash` is a stable
// content hash that is embedded in synthesis certificates, so the policy stays
// hash-compatible. Crucially the sort is now EFFECT-GATED: operands that may
// read/write memory/state, call, trap or be undefined are never reordered (the
// previous private copy sorted them unconditionally).
// --------------------------------------------------------------------------
inline bool is_commutative(Op o) { return normalize::is_commutative_op(o); }

inline normalize::Options canonical_options() {
    return normalize::Options::structural_hash();
}
inline SemExpr canonical_expr(const SemExpr &e) {
    return normalize::canonical_expr(e, canonical_options());
}
inline std::string canonical_sexp(const SemExpr &e) {
    return normalize::canonical_sexp(e, canonical_options());
}
// Stable content hash of the canonical S-expression.
inline EntityId canonical_hash(const SemExpr &e) {
    return stable_id(canonical_sexp(e));
}
// EXACT C10 signature: hash of canonical expr_to_sexp after commutation sort.
inline std::size_t semantic_hash(const SemExpr &e) {
    return static_cast<std::size_t>(canonical_hash(e));
}

// Coarse structural signature (sorted multiset of opcodes). Two expressions
// sharing it are "structurally similar" for counterexample reuse purposes.
inline void collect_ops(const SemExpr &e, std::vector<int> &out) {
    out.push_back(static_cast<int>(e.op));
    for (const auto &a : e.args) collect_ops(a, out);
}
inline std::size_t structural_signature(const SemExpr &e) {
    std::vector<int> ops;
    collect_ops(e, ops);
    std::sort(ops.begin(), ops.end());
    std::uint64_t h = 1469598103934665603ULL;
    for (int v : ops) {
        unsigned u = static_cast<unsigned>(v);
        for (int b = 0; b < 4; ++b) {
            unsigned char byte = static_cast<unsigned char>((u >> (8 * b)) & 0xFFu);
            h ^= byte;
            h *= 1099511628211ULL;
        }
    }
    return static_cast<std::size_t>(h);
}
inline std::size_t node_count(const SemExpr &e) {
    std::size_t n = 1;
    for (const auto &a : e.args) n += node_count(a);
    return n;
}
inline void collect_leaves(const SemExpr &e, std::vector<SemExpr> &out) {
    if (e.op == Op::Const || e.op == Op::Var) {
        out.push_back(e);
        return;
    }
    for (const auto &a : e.args) collect_leaves(a, out);
}

// --------------------------------------------------------------------------
// 2. Grammar op classification (conservative: unsupported ops are skipped)
// --------------------------------------------------------------------------
inline bool is_conv_op(Op o) {
    return o == Op::Zext || o == Op::Sext || o == Op::Trunc || o == Op::Bitcast;
}
inline bool is_unary_op(Op o) {
    switch (o) {
    case Op::Not:
    case Op::Neg:
    case Op::Freeze:
    case Op::Zext:
    case Op::Sext:
    case Op::Trunc:
    case Op::Bitcast:
        return true;
    default:
        return false;
    }
}
inline bool is_compare_op(Op o) {
    switch (o) {
    case Op::Eq:
    case Op::Ne:
    case Op::ULT:
    case Op::ULE:
    case Op::UGT:
    case Op::UGE:
    case Op::SLT:
    case Op::SLE:
    case Op::SGT:
    case Op::SGE:
        return true;
    default:
        return false;
    }
}
inline bool is_binary_op(Op o) {
    if (is_compare_op(o)) return true;
    switch (o) {
    case Op::Add:
    case Op::Sub:
    case Op::Mul:
    case Op::And:
    case Op::Or:
    case Op::Xor:
    case Op::Shl:
    case Op::LShr:
    case Op::AShr:
    case Op::UDiv:
    case Op::URem:
    case Op::SDiv:
    case Op::SRem:
        return true;
    default:
        return false;
    }
}
inline SemExpr make_unary(Op o, const SemExpr &a, unsigned width) {
    if (is_conv_op(o)) return e_conv(o, width, a);
    return e_unary(o, a);
}
inline SemExpr make_binary(Op o, const SemExpr &a, const SemExpr &b) {
    if (is_compare_op(o)) return e_cmp(o, a, b);
    return e_bin(o, a, b);
}

// --------------------------------------------------------------------------
// 3. ONE global BudgetLedger - shared across generation AND verification.
//    `steps` is a single shared work counter decremented by BOTH.
// --------------------------------------------------------------------------
struct BudgetLedger {
    Budget limits;
    std::size_t steps;           // remaining shared work units
    std::size_t emitted = 0;     // distinct candidates pulled (<= max_candidates)
    std::size_t nodes = 0;       // cumulative nodes of pulled candidates
    std::size_t spent = 0;       // total work units spent (all phases)
    std::size_t eval_work = 0;   // the subset charged to concrete evaluation

    explicit BudgetLedger(const Budget &b) : limits(b), steps(b.max_steps) {}

    bool spend(std::size_t n = 1) {
        if (n > steps) { spent += steps; steps = 0; return false; }
        steps -= n;
        spent += n;
        return true;
    }
    // Concrete evaluation is charged to the SAME counter: work performed by
    // `eval` is never free, so one global budget really bounds the whole search
    // (generation + verification + evaluation).
    bool spend_eval(std::size_t n) {
        eval_work += std::min(n, steps);
        return spend(n);
    }
    bool can_emit(std::size_t nc) const {
        return steps > 0 && emitted < limits.max_candidates &&
               nc <= limits.max_nodes - nodes;
    }
    void did_emit(std::size_t nc) {
        ++emitted;
        nodes += nc;
    }
    bool exhausted() const {
        return steps == 0 || emitted >= limits.max_candidates ||
               nodes >= limits.max_nodes;
    }
};

// --------------------------------------------------------------------------
// 4. Exact C10 public request/outcome types
// --------------------------------------------------------------------------
struct SynthRequest {
    SemExpr target;
    std::vector<Op> grammar;
    std::vector<long long> immediates;
    unsigned width;
    Budget budget;
};

// A "null"/no-candidate sentinel (the target was never soundly reached).
inline SemExpr null_candidate() { return e_undef(0); }
inline bool is_null_candidate(const SemExpr &e) {
    return e.op == Op::Undef && e.width == 0 && e.args.empty();
}

struct SynthOutcome {
    SynthesisStatus status = SynthesisStatus::Unknown;
    SemExpr candidate = null_candidate();
    std::size_t explored = 0;
    Certificate certificate;     // default (Unknown) unless Found
    std::string detail;
};

// --------------------------------------------------------------------------
// 5. Lazy, cost-ordered, memoized, budgeted CandidateStream
// --------------------------------------------------------------------------
class CandidateStream {
public:
    struct Stats {
        std::size_t generated = 0;   // raw productions considered
        std::size_t distinct = 0;    // deduped candidates produced
        std::size_t memo_hits = 0;   // duplicates skipped (commutative, etc.)
        std::size_t pruned = 0;      // dropped by canonicalization/node/depth
        std::size_t levels_built = 0;
    };

    CandidateStream(const SynthRequest &req, BudgetLedger &ledger)
        : req_(req), ledger_(ledger) {
        classify_grammar();
        collect_atoms();
        unordered_arithmetic_pairs_ = unary_ops_.empty() &&
            std::ranges::all_of(binary_ops_, [](Op op) {
                return op == Op::Add || op == Op::Sub || op == Op::Mul;
            }) &&
            std::ranges::all_of(atoms_, [](const SemExpr &e) {
                return e.width >= 1 && e.width <= 64 && e.args.empty();
            });
        max_cost_ = std::min<std::size_t>(req_.budget.max_depth, 64);
        build_level(0); // level 0 (atoms) built here; higher levels on demand
    }

    // Pull ONE candidate in non-decreasing cost order, or nullopt when the
    // shared budget is exhausted or the bounded cost ceiling is reached.
    std::optional<SemExpr> next() {
        for (;;) {
            if (ledger_.exhausted()) return std::nullopt;
            if (cost_ > max_cost_) return std::nullopt;
            if (cost_ >= by_cost_.size()) {
                if (generation_limited_) return std::nullopt;
                if (!build_level(cost_)) return std::nullopt;
            }
            if (emit_pos_ < by_cost_[cost_].size()) {
                const SemExpr &cand = by_cost_[cost_][emit_pos_++];
                const std::size_t nc = node_count(cand);
                if (!ledger_.can_emit(nc)) {
                    generation_limited_ = true;
                    return std::nullopt;
                }
                if (!ledger_.spend(kPullCost)) return std::nullopt;
                ledger_.did_emit(nc);
                return cand;
            }
            // Level drained -> advance to next cost level (built on demand).
            ++cost_;
            emit_pos_ = 0;
            if (cost_ > max_cost_) return std::nullopt;
        }
    }

    const Stats &stats() const { return stats_; }
    bool budget_limited() const { return generation_limited_ || ledger_.exhausted(); }

private:
    static constexpr std::size_t kPullCost = 1;

    const SynthRequest &req_;
    BudgetLedger &ledger_;
    std::vector<Op> unary_ops_;
    std::vector<Op> binary_ops_;
    std::vector<std::vector<SemExpr>> by_cost_; // deduped canonical exprs per cost
    std::unordered_set<std::string> seen_;     // exact keys, including on hash collisions
    std::vector<SemExpr> atoms_;
    std::size_t cost_ = 0;
    std::size_t emit_pos_ = 0;
    std::size_t max_cost_ = 1;
    std::size_t stored_nodes_ = 0;
    bool generation_limited_ = false;
    bool unordered_arithmetic_pairs_ = false;
    Stats stats_;

    static void add_unique(std::vector<Op> &v, Op o) {
        if (std::find(v.begin(), v.end(), o) == v.end()) v.push_back(o);
    }
    void classify_grammar() {
        for (Op o : req_.grammar) {
            if (is_unary_op(o)) add_unique(unary_ops_, o);
            else if (is_binary_op(o)) add_unique(binary_ops_, o);
            // Const/Var are leaves (atoms); other unsupported ops are skipped
            // conservatively - they can never produce unsound candidates.
        }
    }
    void collect_atoms() {
        atoms_.clear();
        for (long long v : req_.immediates) atoms_.push_back(e_const(v, req_.width));
        std::vector<SemExpr> leaves;
        collect_leaves(req_.target, leaves);
        for (const auto &l : leaves) atoms_.push_back(l);
    }

    // Consider one raw production; returns false when the shared budget has run
    // out and level building must stop.
    bool consider(const SemExpr &cand, std::size_t c, std::vector<SemExpr> &level) {
        ++stats_.generated;
        const std::size_t nc = node_count(cand);
        if (!ledger_.spend(nc)) return false;
        if (c > max_cost_ || nc > ledger_.limits.max_nodes) {
            ++stats_.pruned;
            return true;
        }
        SemExpr canon = canonical_expr(cand);
        std::string key = expr_to_sexp(canon);
        if (seen_.contains(key)) {
            ++stats_.memo_hits; // memoized dedup (incl. commutative variants)
            return true;
        }
        if (seen_.size() >= ledger_.limits.max_candidates ||
            nc > ledger_.limits.max_nodes - stored_nodes_) {
            generation_limited_ = true;
            return false;
        }
        seen_.insert(std::move(key));
        stored_nodes_ += nc;
        level.push_back(std::move(canon));
        ++stats_.distinct;
        return true;
    }

    // Build cost level c from levels < c. Capped by the shared budget and the
    // max_candidates ceiling; never materializes an unbounded cross product.
    bool build_level(std::size_t c) {
        std::vector<SemExpr> level;
        if (c == 0) {
            for (const auto &a : atoms_) {
                if (!consider(a, 0, level)) break;
            }
        } else {
            bool stop = false;
            for (std::size_t ui = 0; ui < unary_ops_.size() && !stop && !ledger_.exhausted(); ++ui) {
                for (const auto &arg : by_cost_[c - 1]) {
                    if (!consider(make_unary(unary_ops_[ui], arg, req_.width), c, level)) {
                        stop = true;
                        break;
                    }
                }
            }
            for (std::size_t bi = 0; bi < binary_ops_.size() && !stop && !ledger_.exhausted(); ++bi) {
                const Op op = binary_ops_[bi];
                // In the pure modular arithmetic grammar the mirrored
                // production is guaranteed equal. Visit it only once.
                const bool unordered = unordered_arithmetic_pairs_ && is_commutative(op);
                for (std::size_t l = 0; l < c && !stop && !ledger_.exhausted(); ++l) {
                    const std::size_t r = c - 1 - l;
                    if (unordered && l > r) break;
                    const auto &left = by_cost_[l];
                    const auto &right = by_cost_[r];
                    for (std::size_t li = 0; li < left.size(); ++li) {
                        const auto first = unordered && l == r ? li : 0;
                        for (std::size_t ri = first; ri < right.size(); ++ri) {
                            if (!consider(make_binary(op, left[li], right[ri]), c, level)) {
                                stop = true;
                                break;
                            }
                        }
                        if (stop) break;
                    }
                }
            }
        }
        by_cost_.push_back(std::move(level));
        ++stats_.levels_built;
        return true;
    }
};

// --------------------------------------------------------------------------
// 6. EquivalenceVerifier: independent, sound-only verification with
//    counterexample caching + reuse. Concrete evaluation can only DISPROVE.
// --------------------------------------------------------------------------
class EquivalenceVerifier {
public:
    enum class Check { SoundIdentity, Disproved, Inconclusive };

    EquivalenceVerifier(const SemExpr &target, BudgetLedger &ledger,
                        const SemanticModel *model = nullptr)
        : target_(target), ledger_(ledger), model_(model) {
        target_sexp_ = canonical_sexp(target_);
        collect_vars(target_);
        build_inputs();
    }

    // Verify ONE candidate. Shared-budget decrement happens here (verification
    // side of the single ledger). Identity is a SOUND fast path; everything else
    // is bounded concrete evidence (DISPROVE or INCONCLUSIVE, never a proof).
    Check check(const SemExpr &candidate, std::string &why) {
        if (!ledger_.spend(kVerifyCost)) {
            why = "verification budget (shared) exhausted - inconclusive";
            return Check::Inconclusive;
        }
        if (canonical_sexp(candidate) == target_sexp_) {
            why = "structural reflexivity (canonical-form identity with target)";
            return Check::SoundIdentity;
        }
        // Every cached input belongs to the bounded, deterministic sample
        // catalogue. Reuse it even across unrelated opcode signatures.
        for (const auto index : counterexamples_) {
            std::string rwhy;
            const EvalMatch m = matches(candidate, inputs_[index], rwhy);
            if (m == EvalMatch::BudgetOut) {
                why = rwhy + " - INCONCLUSIVE (no refutation is claimed)";
                return Check::Inconclusive;
            }
            if (m == EvalMatch::Mismatch) {
                ++reuse_skips_;
                why = "refuted by a CACHED counterexample (reuse) - evidence only";
                return Check::Disproved;
            }
        }

        // Full bounded concrete evaluation. A mismatch DISPROVES (and is cached);
        // matching on ALL sampled inputs is INCONCLUSIVE, never a proof.
        ++full_evals_;
        for (std::size_t index = 0; index < inputs_.size(); ++index) {
            if (refuting_inputs_[index]) continue; // already checked above
            std::string ewhy;
            const EvalMatch m = matches(candidate, inputs_[index], ewhy);
            if (m == EvalMatch::BudgetOut) {
                why = ewhy + " - INCONCLUSIVE (no refutation is claimed)";
                return Check::Inconclusive;
            }
            if (m == EvalMatch::Mismatch) {
                refuting_inputs_[index] = true;
                counterexamples_.push_back(index);
                why = "disproved by a concrete counterexample - evidence only, not a proof";
                return Check::Disproved;
            }
        }
        why = "bounded concrete evaluation matched on all sampled inputs - "
              "INCONCLUSIVE, cannot prove universal equivalence";
        return Check::Inconclusive;
    }

    std::size_t counterexamples_cached() const { return counterexamples_.size(); }
    std::size_t reuse_skips() const { return reuse_skips_; }
    std::size_t full_evaluations() const { return full_evals_; }

private:
    using Env = std::map<std::string, Value>;
    static constexpr std::size_t kVerifyCost = 2;
    static constexpr std::size_t kTrials = 12;

    SemExpr target_;
    std::string target_sexp_;
    BudgetLedger &ledger_;
    const SemanticModel *model_;
    std::vector<std::string> var_names_;
    std::vector<unsigned> var_widths_;
    std::vector<Env> inputs_;
    std::array<bool, kTrials> refuting_inputs_{};
    std::vector<std::size_t> counterexamples_;
    std::size_t reuse_skips_ = 0;
    std::size_t full_evals_ = 0;

    void collect_vars(const SemExpr &e) {
        if (e.op == Op::Var) {
            if (std::find(var_names_.begin(), var_names_.end(), e.name) == var_names_.end()) {
                var_names_.push_back(e.name);
                var_widths_.push_back(e.width);
            }
        }
        for (const auto &a : e.args) collect_vars(a);
    }
    void build_inputs() {
        // Deterministic spread of environments, including 0 and all-ones edges.
        for (std::size_t t = 0; t < kTrials; ++t) {
            Env env;
            for (std::size_t j = 0; j < var_names_.size(); ++j) {
                std::uint64_t bits;
                if (t == 0) bits = 0;
                else if (t == 1) bits = ~std::uint64_t{0};
                else {
                    std::uint64_t h = 0x9E3779B97F4A7C15ULL;
                    h ^= static_cast<std::uint64_t>(t + 1) * 0xBF58476D1CE4E5B9ULL;
                    h ^= static_cast<std::uint64_t>(j + 1) * 0x94D049BB133111EBULL;
                    h ^= h >> 30;
                    h *= 0xBF58476D1CE4E5B9ULL;
                    h ^= h >> 27;
                    bits = h;
                }
                bits &= mask_of(var_widths_[j]);
                env[var_names_[j]] = Value{bits, var_widths_[j]};
            }
            inputs_.push_back(env);
        }
    }
    enum class EvalMatch { Match, Mismatch, BudgetOut };
    static bool same(const EvalResult &a, const EvalResult &b) {
        if (a.defined != b.defined) return false;
        if (!a.defined) return true;
        const unsigned w = std::max(a.value.width, b.value.width);
        return (a.value.bits & mask_of(w)) == (b.value.bits & mask_of(w));
    }
    static void complete_env(const SemExpr &e, Env &env) {
        if (e.op == Op::Var)
            env.try_emplace(e.name, Value{0, e.width});
        for (const auto &arg : e.args) complete_env(arg, env);
    }
    // Evaluate one sampled environment pair and CHARGE the work performed to the
    // single global ledger. `kMaxEval` bounds one pair; the ledger bounds the sum.
    EvalMatch matches(const SemExpr &candidate, const Env &env, std::string &why) {
        static constexpr std::size_t kMaxEval = 4096;
        const std::size_t afford = std::min<std::size_t>(ledger_.steps, kMaxEval);
        if (afford == 0) {
            why = "global budget exhausted before concrete evaluation";
            return EvalMatch::BudgetOut;
        }
        // A public verifier may receive candidates with variables absent from
        // the target. Missing bindings make eval undefined, not a concrete
        // counterexample; assign those variables a valid zero-valued input.
        Env complete = env;
        complete_env(candidate, complete);
        MachineState st;
        st.max_steps = afford;
        const EvalResult t = eval(target_, complete, st, model_, 0);
        if (!ledger_.spend_eval(st.steps) || st.budget_exhausted || ledger_.steps == 0) {
            why = "global or per-evaluation budget exhausted on target";
            return EvalMatch::BudgetOut;
        }
        MachineState st2;
        st2.max_steps = std::min<std::size_t>(ledger_.steps, kMaxEval);
        const EvalResult c = eval(candidate, complete, st2, model_, 0);
        if (!ledger_.spend_eval(st2.steps) || st2.budget_exhausted) {
            why = "global budget exhausted during concrete evaluation";
            return EvalMatch::BudgetOut;
        }
        return same(t, c) ? EvalMatch::Match : EvalMatch::Mismatch;
    }
};

// --------------------------------------------------------------------------
// 7. Extended stats + outcome (additive API), synthesize, certificate check
// --------------------------------------------------------------------------
struct SynthStats {
    std::size_t generated = 0;              // raw productions considered
    std::size_t distinct = 0;               // deduped candidates (memoized)
    std::size_t memo_hits = 0;              // duplicates collapsed
    std::size_t pruned = 0;                 // canonicalization/node/depth prune
    std::size_t examined = 0;               // candidates pulled + verified
    std::size_t refuted = 0;                // disproved by concrete eval
    std::size_t inconclusive = 0;           // matched samples, NOT adopted
    std::size_t counterexamples_cached = 0;
    std::size_t counterexample_reuses = 0;
    bool budget_exhausted = false;
    // ONE global ledger (generation + verification + concrete evaluation).
    std::size_t work_units = 0;  // total units spent
    std::size_t eval_work = 0;   // units charged to concrete evaluation
};
struct SynthOutcomeEx {
    SynthOutcome outcome;
    SynthStats stats;
};

inline Certificate make_reflexivity_certificate(const SemExpr &target,
                                                const SemExpr &candidate) {
    Certificate cert;
    cert.protocol = "dynamo.certificate/v1";
    cert.version = kModelVersion;
    cert.kind = "equivalence";
    cert.subject = "synthesis";
    cert.source_hash = canonical_hash(target);
    cert.target_hash = canonical_hash(candidate);
    cert.verdict = Verdict::Certified;
    cert.solver = "reflexivity";
    cert.rules = {"structural-reflexivity", "commutative-canonicalization"};
    cert.evidence = Certificate::compute_evidence(
        cert.source_hash, cert.target_hash, cert.verdict, cert.subject, cert.rules);
    return cert;
}

// Independent re-check a consumer can run on an adopted outcome. Returns true
// ONLY for a proof-grade, independently-checkable certificate whose structural
// (reflexivity) claim actually holds against the target.
inline bool verify_synthesis_certificate(const SynthOutcome &out, const SemExpr &target) {
    const Certificate &c = out.certificate;
    if (out.status != SynthesisStatus::Found) return false;
    if (is_null_candidate(out.candidate)) return false;
    if (!is_proof_grade(c.verdict)) return false;
    if (!c.independently_checkable()) return false;
    if (c.source_hash != canonical_hash(target)) return false;
    if (c.target_hash != canonical_hash(out.candidate)) return false;
    if (c.source_hash != c.target_hash) return false;
    if (canonical_sexp(out.candidate) != canonical_sexp(target)) return false;
    if (c.solver != "reflexivity") return false;
    return true;
}

inline SynthOutcomeEx synthesize_ex(const SynthRequest &req, const SemanticModel *model) {
    BudgetLedger ledger(req.budget);
    CandidateStream stream(req, ledger);
    EquivalenceVerifier verifier(req.target, ledger, model);

    SynthOutcomeEx ex;
    SynthStats &st = ex.stats;
    SynthOutcome &out = ex.outcome;

    while (auto cand = stream.next()) {
        ++st.examined;
        std::string why;
        const auto verdict = verifier.check(*cand, why);
        if (verdict == EquivalenceVerifier::Check::SoundIdentity) {
            // INDEPENDENTLY verify EVERY adopted candidate (fresh recomputation +
            // a proof-grade, independently-checkable certificate). Concrete eval
            // is NOT the basis of this proof.
            const bool structurally_same =
                canonical_sexp(*cand) == canonical_sexp(req.target);
            Certificate cert = make_reflexivity_certificate(req.target, *cand);
            const bool cert_ok = cert.independently_checkable() && cert.is_proof();
            if (!structurally_same || !cert_ok) {
                // Defensive: a failed independent check must never be adopted.
                continue;
            }
            out.status = SynthesisStatus::Found;
            out.candidate = *cand;
            out.explored = st.examined;
            out.certificate = std::move(cert);
            out.detail =
                "SOUND PROOF: structural reflexivity / canonical-form identity with "
                "the target; adopted with a proof-grade, independently-checkable "
                "Certificate (Verdict::Certified). Bounded concrete evaluation is a "
                "cross-check ONLY and is NOT the basis of this proof; no universal-"
                "equivalence claim is made from bounded or differential execution. "
                "No solver unknown/timeout was relied upon.";
            st.generated = stream.stats().generated;
            st.distinct = stream.stats().distinct;
            st.memo_hits = stream.stats().memo_hits;
            st.pruned = stream.stats().pruned;
            st.counterexamples_cached = verifier.counterexamples_cached();
            st.counterexample_reuses = verifier.reuse_skips();
            st.budget_exhausted = stream.budget_limited();
            st.work_units = ledger.spent;
            st.eval_work = ledger.eval_work;
            return ex;
        }
        if (verdict == EquivalenceVerifier::Check::Disproved) ++st.refuted;
        else ++st.inconclusive;
    }

    st.generated = stream.stats().generated;
    st.distinct = stream.stats().distinct;
    st.memo_hits = stream.stats().memo_hits;
    st.pruned = stream.stats().pruned;
    st.counterexamples_cached = verifier.counterexamples_cached();
    st.counterexample_reuses = verifier.reuse_skips();
    st.budget_exhausted = stream.budget_limited();
    st.work_units = ledger.spent;
    st.eval_work = ledger.eval_work;

    out.status = st.budget_exhausted ? SynthesisStatus::Exhausted
                                     : SynthesisStatus::Unknown;
    out.candidate = null_candidate();
    out.explored = st.examined;
    out.certificate = Certificate{}; // Unknown verdict -> NOT a proof
    out.detail =
        "No soundly-equivalent candidate found within the shared budget; no candidate "
        "adopted (null). Bounded concrete evaluation cannot prove universal "
        "equivalence (only disprove); inconclusive matches were NOT adopted; no "
        "false proof was emitted. counterexamples_cached=" +
        std::to_string(st.counterexamples_cached) +
        " counterexample_reuses=" + std::to_string(st.counterexample_reuses);
    return ex;
}

// EXACT C10 signature.
inline SynthOutcome synthesize(const SynthRequest &req, const SemanticModel *model) {
    return synthesize_ex(req, model).outcome;
}

// ==========================================================================
// 8. EXTENDED synthesis (ADDITIVE): proof-grade verifier-gated adoption.
// ==========================================================================
// Limitation being fixed (FINAL_REPORT §7): the original `synthesize` adopts
// ONLY reflexivity-identical candidates. `synthesize_ext` keeps that sound
// reflexivity fast path AND adds an interchangeable, externally-supplied
// equivalence verifier: a NON-reflexive candidate may be adopted ONLY when the
// verifier returns a PROOF-GRADE verdict (Proved / Certified). Bounded /
// differential / inconclusive / solver-unknown / timeout / disproved results
// are NEVER adopted (no false proof — instruction 76).
//
// `synthesize` and `synthesize_ex` are left EXACTLY as they are. This function
// is independent and shares ONE BudgetLedger between lazy, memoized candidate
// generation (CandidateStream) and verification, so the search is bounded.
//
// The verifier is a trusted, externally-bound proof authority (e.g. a host
// binding a06::prove_equivalence_ext / headstone-SMTLIB2 / novostone-PCC).
// This module does NOT reimplement any equivalence algorithm; it only gates
// adoption on the typed Verdict and emits a versioned, independently-checkable
// Certificate for every adopted candidate.
// --------------------------------------------------------------------------

// Independent re-check a consumer can run on an extended (verifier-discharged)
// outcome. Returns true ONLY for a proof-grade, independently-checkable
// "synthesis" certificate. Unlike verify_synthesis_certificate (the reflexivity
// verifier), this does NOT require source_hash == target_hash, because a
// verifier-discharged candidate is NON-reflexive by design.
inline bool verify_synthesis_ext_certificate(const SynthOutcome &out,
                                             const SemExpr &target) {
    const Certificate &c = out.certificate;
    if (out.status != SynthesisStatus::Found) return false;
    if (is_null_candidate(out.candidate)) return false;
    if (c.kind != "synthesis") return false;
    if (!is_proof_grade(c.verdict)) return false;
    if (!c.independently_checkable()) return false;
    if (c.source_hash != canonical_hash(target)) return false;
    if (c.target_hash != canonical_hash(out.candidate)) return false;
    if (c.evidence != Certificate::compute_evidence(
                          c.source_hash, c.target_hash, c.verdict, c.subject,
                          c.rules))
        return false;
    return true;
}

// verifier signature: a typed Verdict for (candidate, target). A proof-grade
// Verdict (Proved/Certified) is the ONLY thing that can authorize adoption of a
// NON-reflexive candidate. Empty verifier => only sound reflexivity can adopt.
using SynthVerifier =
    std::function<Verdict(const SemExpr &candidate, const SemExpr &target)>;

inline SynthOutcome synthesize_ext(const SynthRequest &req,
                                   const SemanticModel *model,
                                   SynthVerifier verifier) {
    // `model` is retained for API parity with synthesize(); the verifier is the
    // discharge authority here, so no concrete evaluation is used as a proof.
    (void)model;

    BudgetLedger ledger(req.budget);     // ONE shared budget
    CandidateStream stream(req, ledger); // lazy, cost-ordered, memoized, bounded
    SynthOutcome out;                    // default: Unknown / null candidate

    std::size_t examined = 0;
    while (auto cand = stream.next()) {
        // Verification draws from the SAME shared budget as generation.
        if (!ledger.spend(1)) break;
        ++examined;

        // SOUND fast path: canonical reflexivity (no verifier needed).
        const bool reflexive =
            canonical_sexp(*cand) == canonical_sexp(req.target);

        Verdict v = Verdict::Unknown;
        if (reflexive) {
            v = Verdict::Certified; // sound structural discharge
        } else if (verifier) {
            v = verifier(*cand, req.target);
        }

        // GATE: adopt ONLY a sound reflexivity fast path OR a proof-grade
        // verifier verdict. Unknown / Disproved / timeout / TrustedAssumption /
        // Conditional / Error are NEVER adopted (no false proof).
        const bool proof_grade = is_proof_grade(v); // Proved | Certified
        if (!reflexive && !proof_grade) continue;

        // Independently-checkable, versioned Certificate for EVERY adoption.
        Certificate cert;
        cert.protocol = "dynamo.certificate/v1";
        cert.version = kModelVersion;
        cert.kind = "synthesis";
        cert.subject = "synthesis";
        cert.source_hash = canonical_hash(req.target);
        cert.target_hash = canonical_hash(*cand);
        cert.verdict = Verdict::Certified; // proof-grade (verdict Certified)
        if (reflexive) {
            cert.solver = "reflexivity+canonicalization";
            cert.rules = {"structural-reflexivity", "commutative-canonicalization"};
        } else {
            cert.solver = "equivalence-verifier";
            cert.rules = {"proof-grade-equivalence-verifier", "verifier-discharge"};
        }
        cert.evidence = Certificate::compute_evidence(
            cert.source_hash, cert.target_hash, cert.verdict, cert.subject,
            cert.rules);

        // Defensive independent gate: a failed check is never adopted.
        if (!cert.independently_checkable() || !cert.is_proof()) continue;

        out.status = SynthesisStatus::Found;
        out.candidate = *cand;
        out.explored = examined;
        out.certificate = std::move(cert);
        if (!verify_synthesis_ext_certificate(out, req.target)) {
            out = SynthOutcome{}; // should be unreachable; never adopt a bad cert
            continue;
        }
        out.detail =
            std::string("SOUND PROOF: ") +
            (reflexive
                 ? "canonical reflexivity (structural identity with the target)"
                 : "the interchangeable equivalence verifier returned a "
                   "PROOF-GRADE verdict (Proved/Certified) for a NON-reflexive "
                   "candidate; it was discharged by a trusted proof authority, "
                   "NOT by bounded/differential testing") +
            ". Adopted with a versioned, independently-checkable Certificate "
            "(kind 'synthesis', verdict Certified, evidence = "
            "Certificate::compute_evidence). Bounded concrete evaluation is "
            "evidence ONLY and is NOT the basis of this proof; no solver "
            "unknown/timeout was relied upon; no universal-equivalence claim "
            "is made from differential testing. Budget: " +
            req.budget.to_string() + ".";
        return out;
    }

    out.status = stream.budget_limited() ? SynthesisStatus::Exhausted
                                         : SynthesisStatus::Unknown;
    out.candidate = null_candidate();
    out.explored = examined;
    out.certificate = Certificate{}; // Unknown verdict -> NOT a proof
    out.detail =
        "No soundly-equivalent candidate found within the shared budget: no "
        "reflexive candidate and NO candidate discharged by a proof-grade "
        "verifier verdict. Bounded/differential/inconclusive evaluation can "
        "NEVER prove universal equivalence, so nothing was adopted (null) and "
        "no false proof was emitted. Budget: " + req.budget.to_string() + ".";
    return out;
}

} // namespace a07
} // namespace sem
} // namespace dynamo

#endif // DYNAMO_SYNTHESIS_ENGINE_HPP
