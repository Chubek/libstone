#ifndef DYNAMO_REWRITE_ENGINE_HPP
#define DYNAMO_REWRITE_ENGINE_HPP

// ===========================================================================
// A05 — generic rewriting / optimization over the canonical SemanticModel.
//
// Header-only, C++20, standard-library-only. Depends ONLY on the frozen
// <dynamo/semantic.hpp> (dynamo::sem::SemanticModel / SemExpr / Certificate /
// Verdict / RewriteStatus / Budget / Trait / expr_to_sexp / stable_id).
//
// SAFETY CONTRACT (instructions 34-37, 42, 72-79): a rewrite is APPLIED only
// when it carries a proof-grade, independently checkable Certificate
// (Verdict::Proved / Verdict::Certified) OR canonical-form reflexivity. Every
// other case (no match, guard/preservation failure, unestablished equivalence,
// tampered/missing certificate, budget exhaustion, malformed rule) is REJECTED
// or ERROR. An unverified rewrite is NEVER adopted. Verdicts/statuses are the
// strongly typed enums from the frozen header — never strings.
//
// Equivalence is decided by a SOUND, DOCUMENTED canonicalization (a fast path):
// equality of canonical forms => semantic equivalence for pure, total
// bitvector expressions (see `canonicalize`). A bounded differential check is
// NEVER used to claim universal equivalence. `check_certificate` re-runs the
// canonicalization/reflexivity decision so the equivalence claim itself is
// independently re-checkable, in addition to the frozen Certificate's
// evidence-integrity check (which detects tampering).
//
// Pebble binding (glue only, no algorithm reimplementation — see A05-interface):
//   * blackstone kernels (SMT equivalence discharge)   trust: external-discharge-rechecked
//   * firestone / librewrite (matching/strategy engines) trust: glue-only
//   * libeqsat (equality-saturation equivalence certs)  trust: external-discharge-rechecked
//   * A08 effect_interp is the authoritative effect/definedness inference;
//     A05 does a lightweight LOCAL preservation check only.
// External dischargers deliver a `Certificate` through `RewriteRule::proof`;
// `apply` independently re-checks it (never trusting it blindly).
// ===========================================================================

#include <dynamo/semantic.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace dynamo {
namespace sem {
namespace a05 {

// --------------------------------------------------------------------------
// Public types (C10 exact fields + additive, defaulted extensions).
// --------------------------------------------------------------------------
struct RewriteRule {
    std::string name;
    SemExpr pattern;
    SemExpr replacement;
    std::string guard;

    // Additive extensions (defaulted => 4-arg aggregate init from C10 still valid).
    std::string preserve = "type,definedness,effects"; // preservation conditions
    std::string strategy = "outermost";               // once|outermost|innermost
    // An external discharge (A06 / blackstone / libeqsat). When present it is
    // the AUTHORITATIVE gate; a tampered/absent one is rejected (no fallback).
    std::optional<Certificate> proof = std::nullopt;
};

struct RewriteOutcome {
    RewriteStatus status;
    SemExpr before;
    SemExpr after;
    Certificate certificate;
    std::string reason = {}; // additive (defaulted); diagnostics only
};

struct FixpointResult {
    SemExpr expr;
    std::size_t rewrites = 0;
};

// --------------------------------------------------------------------------
// Internal: shared traversal context (deterministic, budgeted).
// --------------------------------------------------------------------------
namespace detail {

struct Ctx {
    Budget budget;
    std::size_t steps = 0;
    bool exceeded = false;
    bool tick() {
        if (++steps > budget.max_steps) { exceeded = true; return false; }
        return true;
    }
};

inline bool starts_with(std::string_view s, std::string_view p) {
    return s.size() >= p.size() && s.substr(0, p.size()) == p;
}

inline std::vector<std::string> split_tokens(const std::string &s) {
    // Split on whitespace, commas and '&'. Keep parenthesised arguments intact.
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == ',' || c == '&' || c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            if (!cur.empty()) { out.push_back(cur); cur.clear(); }
        } else {
            cur += c;
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

// Effectful / non-total / trapping / nondeterministic op set. A subtree that
// contains any of these is NOT "pure-total"; the sound canonicalizer never
// reorders or eliminates inside such subtrees (conservative, prevents dropping
// side effects or traps). This is a LOCAL gate, not a reimplementation of A08.
inline bool dangerous_op(Op o) {
    switch (o) {
    case Op::Load: case Op::Store: case Op::StateRead: case Op::StateWrite:
    case Op::Trap: case Op::Undef: case Op::Poison: case Op::Call:
    case Op::Seq:  case Op::Parallel: case Op::Freeze:
    case Op::UDiv: case Op::URem: case Op::SDiv: case Op::SRem:
        return true;
    default:
        return false;
    }
}

inline bool has_effectful(const SemExpr &e) {
    if (dangerous_op(e.op)) return true;
    for (const auto &a : e.args) if (has_effectful(a)) return true;
    return false;
}

inline std::size_t count_nodes(const SemExpr &e) {
    std::size_t n = 1;
    for (const auto &a : e.args) n += count_nodes(a);
    return n;
}

inline std::size_t count_dangerous(const SemExpr &e) {
    std::size_t n = dangerous_op(e.op) ? 1 : 0;
    for (const auto &a : e.args) n += count_dangerous(a);
    return n;
}

inline bool is_commutative_binop(Op o) {
    switch (o) {
    case Op::Add: case Op::Mul: case Op::And: case Op::Or: case Op::Xor:
    case Op::Eq:  case Op::Ne:
        return true;
    default:
        return false;
    }
}
inline bool is_arith_binop(Op o) {
    switch (o) {
    case Op::Add: case Op::Sub: case Op::Mul: case Op::And: case Op::Or: case Op::Xor:
        return true;
    default:
        return false;
    }
}

inline bool is_const(const SemExpr &e) { return e.op == Op::Const; }
inline long long const_value(const SemExpr &e) {
    // Interpret the constant modulo its width (modular bitvector semantics).
    unsigned w = e.width;
    std::uint64_t m = mask_of(w);
    return static_cast<long long>(static_cast<std::uint64_t>(e.imm) & m);
}
inline bool is_positive_power_of_two(long long v) {
    return v > 0 && (v & (v - 1)) == 0;
}
inline int log2_of(long long v) {
    int k = 0;
    std::uint64_t x = static_cast<std::uint64_t>(v);
    while (x > 1) { x >>= 1; ++k; }
    return k;
}

// Fold a binary op over two constants using UB-free modular arithmetic.
inline std::optional<long long> fold_const(Op o, long long a, long long b, unsigned w) {
    std::uint64_t ua = static_cast<std::uint64_t>(a) & mask_of(w);
    std::uint64_t ub = static_cast<std::uint64_t>(b) & mask_of(w);
    std::uint64_t r = 0;
    switch (o) {
    case Op::Add: r = ua + ub; break;
    case Op::Sub: r = ua - ub; break;
    case Op::Mul: r = ua * ub; break;
    case Op::And: r = ua & ub; break;
    case Op::Or:  r = ua | ub; break;
    case Op::Xor: r = ua ^ ub; break;
    default: return std::nullopt;
    }
    return static_cast<long long>(r & mask_of(w));
}

// Apply ONE sound simplification at node `e` (children already canonical).
// Returns nullopt when no transformation applies (stable normal form). All
// transformations are semantics-preserving for pure, total bitvectors and are
// applied ONLY when both arguments are pure-total and width in (0,64].
inline std::optional<SemExpr> simplify_once(const SemExpr &e) {
    if (e.width == 0 || e.width > 64) return std::nullopt;
    if (has_effectful(e)) return std::nullopt;
    if (e.args.size() != 2) return std::nullopt;

    const SemExpr &a = e.args[0];
    const SemExpr &b = e.args[1];

    // (1) Constant folding.
    if (is_const(a) && is_const(b)) {
        if (auto v = fold_const(e.op, const_value(a), const_value(b), e.width))
            return e_const(*v, e.width);
    }

    if (is_arith_binop(e.op)) {
        // (2) Identities (x is pure-total by the has_effectful guard above).
        long long av = is_const(a) ? const_value(a) : -1;
        long long bv = is_const(b) ? const_value(b) : -1;
        if (e.op == Op::Add) {
            if (is_const(b) && bv == 0) return a;           // add x 0 -> x
            if (is_const(a) && av == 0) return b;           // add 0 x -> x
        } else if (e.op == Op::Sub) {
            if (is_const(b) && bv == 0) return a;           // sub x 0 -> x
        } else if (e.op == Op::Mul) {
            if ((is_const(b) && bv == 1) || (is_const(a) && av == 1)) return is_const(a) ? b : a;
            if ((is_const(b) && bv == 0) || (is_const(a) && av == 0)) return e_const(0, e.width);
        } else if (e.op == Op::Or || e.op == Op::Xor) {
            if (is_const(b) && bv == 0) return a;
            if (is_const(a) && av == 0) return b;
        } else if (e.op == Op::And) {
            if ((is_const(b) && bv == 0) || (is_const(a) && av == 0)) return e_const(0, e.width);
        }

        // (3) mul by 2^k (1<=k<min(w,63)) -> shl by k  (sound modulo 2^w).
        if (e.op == Op::Mul) {
            auto try_shift = [&](const SemExpr &c, const SemExpr &other) -> std::optional<SemExpr> {
                if (!is_const(c)) return std::nullopt;
                long long cv = const_value(c);
                if (!is_positive_power_of_two(cv)) return std::nullopt;
                int k = log2_of(cv);
                int limit = static_cast<int>(std::min<unsigned>(e.width, 62));
                if (k < 1 || k >= limit) return std::nullopt;
                SemExpr sh = e_bin(Op::Shl, other, e_const(k, e.width));
                sh.width = e.width;
                return sh;
            };
            if (auto s = try_shift(b, a)) return *s;
            if (auto s = try_shift(a, b)) return *s;
        }
    }

    // (4) Commutative normalization: sort the two args by canonical sexp.
    // Only when unchanged order differs (guarantees termination of the loop).
    if (is_commutative_binop(e.op)) {
        std::string sa = expr_to_sexp(a), sb = expr_to_sexp(b);
        if (sb < sa) {
            SemExpr out = e;
            out.args[0] = b;
            out.args[1] = a;
            return out;
        }
    }
    return std::nullopt;
}

inline SemExpr canon_node(const SemExpr &e, Ctx &c, unsigned depth) {
    if (depth > c.budget.max_depth) { c.exceeded = true; return e; }
    if (!c.tick()) return e;
    SemExpr cur = e;
    for (auto &a : cur.args) a = canon_node(a, c, depth + 1);
    // Iterate sound simplifications to a fixpoint (bounded by the global step
    // budget so unbounded normalization is impossible).
    for (std::size_t i = 0; i < c.budget.max_steps; ++i) {
        if (c.exceeded) break;
        auto s = simplify_once(cur);
        if (!s) break;
        cur = *s;
        if (!c.tick()) break;
    }
    return cur;
}

// --------------------------------------------------------------------------
// Pattern matching (typed wildcards: `$name` Vars).
// --------------------------------------------------------------------------
using Bindings = std::map<std::string, SemExpr>;

inline bool match(const SemExpr &pat, const SemExpr &e, Bindings &b, Ctx &c, unsigned depth) {
    if (depth > c.budget.max_depth) { c.exceeded = true; return false; }
    if (!c.tick()) return false;

    if (pat.op == Op::Var && starts_with(pat.name, "$")) {
        // Typed wildcard: non-zero width constrains the matched subexpr width.
        if (pat.width != 0 && pat.width != e.width) return false;
        auto it = b.find(pat.name);
        if (it != b.end())
            return it->second.width == e.width &&
                   expr_to_sexp(it->second) == expr_to_sexp(e);
        b.emplace(pat.name, e);
        return true;
    }
    if (pat.op != e.op || pat.width != e.width || pat.imm != e.imm ||
        pat.name != e.name || pat.args.size() != e.args.size())
        return false;
    for (std::size_t i = 0; i < pat.args.size(); ++i)
        if (!match(pat.args[i], e.args[i], b, c, depth + 1)) return false;
    return true;
}

// Substitution, including computed wildcards (`@log2:$var`).
inline std::optional<SemExpr> substitute(const SemExpr &r, const Bindings &b) {
    if (r.op == Op::Var && starts_with(r.name, "$")) {
        auto it = b.find(r.name);
        if (it == b.end()) return std::nullopt; // malformed rule
        return it->second;
    }
    if (r.op == Op::Var && starts_with(r.name, "@")) {
        // Computed wildcard: "@log2:$k" -> Const(r.width, log2(bound[$k])).
        std::string_view spec(r.name);
        spec.remove_prefix(1); // drop '@'
        auto colon = spec.find(':');
        if (colon == std::string_view::npos) return std::nullopt;
        std::string fn(spec.substr(0, colon));
        std::string arg(spec.substr(colon + 1));
        auto it = b.find(arg);
        if (it == b.end() || !is_const(it->second)) return std::nullopt;
        long long cv = const_value(it->second);
        if (!is_positive_power_of_two(cv)) return std::nullopt;
        if (fn == "log2") return e_const(log2_of(cv), r.width);
        return std::nullopt; // unsupported computed fn -> malformed
    }
    SemExpr out = r;
    for (auto &a : out.args) {
        auto s = substitute(a, b);
        if (!s) return std::nullopt;
        a = *s;
    }
    return out;
}

// --------------------------------------------------------------------------
// Guards: all atoms must hold; an UNKNOWN atom fails (conservative).
// --------------------------------------------------------------------------
inline std::string inner_arg(std::string_view atom) {
    auto lp = atom.find('(');
    auto rp = atom.rfind(')');
    if (lp == std::string_view::npos || rp == std::string_view::npos || rp <= lp)
        return {};
    return std::string(atom.substr(lp + 1, rp - lp - 1));
}

inline bool eval_guard(const std::string &guard, const Bindings &b, std::string &why) {
    for (const auto &tok0 : split_tokens(guard)) {
        std::string tok = tok0;
        if (tok.empty() || tok == "true") continue;
        if (starts_with(tok, "preserve:")) continue; // preservation checked separately

        auto pred = [&](std::string_view name) -> std::string {
            if (name == "is_power_of_two" || name == "is_const" ||
                name == "nonzero" || name == "eq" || name == "fits_signed")
                return std::string(name);
            return {};
        };
        auto lp = tok.find('(');
        std::string fn = lp == std::string::npos ? "" : pred(std::string_view(tok).substr(0, lp));
        if (fn.empty()) { why = "unknown guard atom: '" + tok + "'"; return false; }
        std::string body = inner_arg(tok);
        auto comma = body.find(',');
        std::string var = comma == std::string::npos ? body : body.substr(0, comma);
        long long param = 0;
        if (comma != std::string::npos)
            std::sscanf(body.c_str() + comma + 1, " %lld", &param);
        auto it = b.find(var);
        if (it == b.end()) { why = "guard references unbound '" + var + "'"; return false; }
        const SemExpr &v = it->second;
        if (fn == "is_const") {
            if (!is_const(v)) { why = "is_const failed on '" + var + "'"; return false; }
        } else if (fn == "is_power_of_two") {
            if (!is_const(v) || !is_positive_power_of_two(const_value(v))) {
                why = "is_power_of_two failed on '" + var + "'"; return false;
            }
        } else if (fn == "nonzero") {
            if (!is_const(v) || const_value(v) == 0) {
                why = "nonzero failed on '" + var + "'"; return false;
            }
        } else if (fn == "eq") {
            if (!is_const(v) || const_value(v) != param) {
                why = "eq failed on '" + var + "'"; return false;
            }
        } else if (fn == "fits_signed") {
            if (!is_const(v)) { why = "fits_signed needs const '" + var + "'"; return false; }
            if (param < 1 || param >= 63) {
                why = "fits_signed invalid width on '" + var + "'"; return false;
            }
            long long x = const_value(v);
            long long lo = -(1LL << (param - 1)), hi = (1LL << (param - 1)) - 1;
            if (x < lo || x > hi) {
                why = "fits_signed failed on '" + var + "'"; return false;
            }
        }
    }
    return true;
}

// --------------------------------------------------------------------------
// Preservation conditions (LOCAL checks; A08 is authoritative).
// --------------------------------------------------------------------------
inline bool check_preservation(const std::string &preserve, const SemExpr &before,
                               const SemExpr &after, std::string &why) {
    for (const auto &cond : split_tokens(preserve)) {
        if (cond == "type") {
            if (before.width != after.width) { why = "type preservation failed (width)"; return false; }
        } else if (cond == "definedness") {
            if (count_dangerous(after) > count_dangerous(before)) {
                why = "definedness preservation failed (new trap/undef/div)"; return false;
            }
        } else if (cond == "effects") {
            if (has_effectful(after) && !has_effectful(before)) {
                why = "effects preservation failed"; return false;
            }
        } else if (cond == "purity") {
            if (has_effectful(before) || has_effectful(after)) {
                why = "purity preservation failed"; return false;
            }
        } else if (cond.empty()) {
            continue;
        } else {
            why = "unknown preservation condition: '" + cond + "'"; return false;
        }
    }
    return true;
}

// --------------------------------------------------------------------------
// Find ONE match by strategy and produce the rewritten whole expression.
// --------------------------------------------------------------------------
struct RewriteOne {
    bool found = false;
    bool malformed = false;
    SemExpr whole_after;            // rewritten version of the input expr
    SemExpr sub_before, sub_after; // the matched subterm, before/after
    Bindings bindings;
};

inline RewriteOne rewrite_one(const SemExpr &e, const RewriteRule &rule, Ctx &c, unsigned depth) {
    RewriteOne none;
    if (depth > c.budget.max_depth) { c.exceeded = true; return none; }
    if (!c.tick()) return none;

    auto try_root = [&]() -> RewriteOne {
        RewriteOne r;
        Bindings b;
        if (!match(rule.pattern, e, b, c, depth)) return r;
        r.found = true;
        // Record bindings BEFORE substituting so the guard can be evaluated
        // even when a computed wildcard later fails (e.g. is_power_of_two).
        r.bindings = std::move(b);
        auto sa = substitute(rule.replacement, r.bindings);
        if (!sa) { r.malformed = true; return r; }
        r.whole_after = *sa;
        r.sub_before = e;
        r.sub_after = *sa;
        return r;
    };

    const bool innermost = (rule.strategy == "innermost");
    const bool once = (rule.strategy == "once");
    // Unknown strategy is treated as outermost (documented conservative default).

    if (!innermost) {
        RewriteOne r = try_root();
        if (r.found) return r;
        if (once || c.exceeded) return none;
    }

    SemExpr rebuilt = e;
    for (std::size_t i = 0; i < e.args.size(); ++i) {
        RewriteOne cr = rewrite_one(e.args[i], rule, c, depth + 1);
        if (cr.found) {
            rebuilt.args[i] = cr.whole_after;
            cr.whole_after = rebuilt;
            return cr;
        }
        if (c.exceeded) return none;
    }

    if (innermost) return try_root();
    return none;
}

// --------------------------------------------------------------------------
// Equivalence decision (SOUND fast path only — never from testing).
// --------------------------------------------------------------------------
struct Decision {
    Verdict verdict = Verdict::Unknown;
    std::string solver;
    std::vector<std::string> rules;
};

inline Decision decide(const SemExpr &before, const SemExpr &after, const Budget &budget) {
    Decision d;
    // (a) Reflexivity fast path (structural identity).
    if (expr_to_sexp(before) == expr_to_sexp(after)) {
        d.verdict = Verdict::Proved;
        d.solver = "reflexivity";
        d.rules = {"reflexivity"};
        return d;
    }
    // (a) Canonical-form equality under the documented sound normalization.
    Ctx c1{budget, 0, false}, c2{budget, 0, false};
    std::string cb = expr_to_sexp(canon_node(before, c1, 0));
    std::string ca = expr_to_sexp(canon_node(after, c2, 0));
    if (!c1.exceeded && !c2.exceeded && cb == ca) {
        d.verdict = Verdict::Certified;
        d.solver = "canonicalization";
        d.rules = {"add_zero", "sub_zero", "mul_one", "mul_zero",
                   "and_or_xor_zero", "mul_pow2_to_shl", "const_fold",
                   "commutative_sort"};
    } else {
        d.verdict = Verdict::Unknown;
        d.solver = "none";
        d.rules = {"equivalence not established by sound canonicalization"};
    }
    return d;
}

inline std::string canonical_sexp_impl(const SemExpr &e, const Budget &budget) {
    Ctx c{budget, 0, false};
    return expr_to_sexp(canon_node(e, c, 0));
}

// --------------------------------------------------------------------------
// Certificate minting + independent re-check.
// --------------------------------------------------------------------------
inline EntityId hash_expr(const SemExpr &e) { return stable_id(expr_to_sexp(e)); }

inline Certificate mint_certificate(Verdict v, const std::string &subject,
                                    const std::string &solver,
                                    const std::vector<std::string> &rules,
                                    const SemExpr &before, const SemExpr &after) {
    Certificate cert;
    cert.kind = "rewrite";
    cert.subject = subject;
    cert.source_hash = hash_expr(before);
    cert.target_hash = hash_expr(after);
    cert.verdict = v;
    cert.solver = solver;
    cert.rules = rules;
    cert.evidence = Certificate::compute_evidence(cert.source_hash, cert.target_hash,
                                                   cert.verdict, cert.subject, cert.rules);
    return cert;
}

} // namespace detail

// --------------------------------------------------------------------------
// Public helpers (additive).
// --------------------------------------------------------------------------
inline SemExpr canonicalize(const SemExpr &e, const Budget &budget) {
    detail::Ctx c{budget, 0, false};
    return detail::canon_node(e, c, 0);
}
inline std::string canonical_sexp(const SemExpr &e, const Budget &budget) {
    return detail::canonical_sexp_impl(e, budget);
}

// Independent, proof-grade check of a rewrite certificate. Re-runs the sound
// canonicalization/reflexivity decision (not just evidence integrity), so the
// equivalence CLAIM is re-derived, and verifies hash binding + verdict grade.
inline bool check_certificate(const Certificate &cert, const SemExpr &before,
                              const SemExpr &after, const Budget &budget) {
    if (!cert.independently_checkable()) return false;     // tamper detection
    if (!cert.is_proof()) return false;                     // proof-grade only
    if (cert.kind != "rewrite") return false;
    if (cert.source_hash != detail::hash_expr(before)) return false;
    if (cert.target_hash != detail::hash_expr(after)) return false;
    if (cert.solver == "canonicalization" || cert.solver == "reflexivity") {
        detail::Decision d = detail::decide(before, after, budget);
        if (!is_proof_grade(d.verdict)) return false;      // re-derive equivalence
    }
    // External-solver certificates (smt/libeqsat/blackstone) are accepted on
    // integrity + proof-grade + hash binding; their discharge is trusted at the
    // documented trust level (external-discharge-rechecked). `apply` additionally
    // requires the internal sound decision to be proof-grade before adoption.
    return true;
}

// --------------------------------------------------------------------------
// derive_rules — from model TRAITS + declared algebraic identities.
// --------------------------------------------------------------------------
inline std::vector<RewriteRule> derive_rules(const SemanticModel &model) {
    std::vector<RewriteRule> rules;

    // (1) Commutativity rules, derived from the Commutative TRAIT on pure
    //     binary operations (wadd/wmul/wand in the wave model, add/mul/and in
    //     threeaddr). A trait alone never makes a property trusted: each
    //     derived rule must still pass the certificate/reflexivity gate.
    for (const auto &op : model.operations()) {
        bool commutative = false;
        for (auto t : op.traits) if (t == Trait::Commutative) commutative = true;
        if (!commutative) continue;
        const SemExpr &s = op.semantics;
        if (s.args.size() != 2 || !detail::is_commutative_binop(s.op) || s.width == 0) continue;
        unsigned w = s.width;
        RewriteRule r;
        r.name = op.name + "_commute";
        r.pattern = e_bin(s.op, e_var("$a", w), e_var("$b", w));
        r.replacement = e_bin(s.op, e_var("$b", w), e_var("$a", w));
        r.guard = "true";
        r.preserve = "type,definedness,effects";
        r.strategy = "outermost";
        rules.push_back(std::move(r));
    }

    // (2) Algebraic identities declared as typed RewriteRules over SemExpr.
    //     Generated for the common integer widths; the sound canonicalizer
    //     knows exactly these identities, so they are adoptable.
    for (unsigned w : {8u, 16u, 32u, 64u}) {
        auto add = [&](std::string name, SemExpr pat, SemExpr rep,
                       std::string guard = "true") {
            RewriteRule r;
            r.name = name + "_" + std::to_string(w);
            r.pattern = std::move(pat);
            r.replacement = std::move(rep);
            r.guard = std::move(guard);
            r.preserve = "type,definedness,effects";
            r.strategy = "outermost";
            rules.push_back(std::move(r));
        };
        auto V = [&](const char *n) { return e_var(n, w); };
        auto C = [&](long long v) { return e_const(v, w); };

        add("add_zero", e_bin(Op::Add, V("$x"), C(0)), V("$x"));
        add("sub_zero", e_bin(Op::Sub, V("$x"), C(0)), V("$x"));
        add("mul_one",  e_bin(Op::Mul, V("$x"), C(1)), V("$x"));
        add("mul_zero", e_bin(Op::Mul, V("$x"), C(0)), C(0));
        add("or_zero",  e_bin(Op::Or,  V("$x"), C(0)), V("$x"));
        add("xor_zero", e_bin(Op::Xor, V("$x"), C(0)), V("$x"));

        // mul by a power of two -> shl by log2: guard + computed wildcard.
        // pattern (Mul w $x $k), guard is_power_of_two($k),
        // replacement (Shl w $x @log2:$k).
        SemExpr pat = e_bin(Op::Mul, V("$x"), V("$k"));
        SemExpr rep = e_bin(Op::Shl, V("$x"), [] {
            SemExpr cv; cv.op = Op::Var; cv.width = 0; cv.name = "@log2:$k"; return cv;
        }());
        // Ensure the computed wildcard node carries the result width `w`.
        rep.args[1].width = w;
        rep.width = w;
        add("mul_pow2_to_shl", pat, rep, "is_power_of_two($k)");
    }
    return rules;
}

// --------------------------------------------------------------------------
// apply — match + substitute + GATE adoption.
// --------------------------------------------------------------------------
inline RewriteOutcome apply(const SemanticModel &model, const SemExpr &program,
                            const RewriteRule &rule, const Budget &budget) {
    (void)model; // rules are self-contained SemExpr patterns; model reserved for
                 // future trait-aware strategy selection (glue, no reimpl).

    RewriteOutcome out;
    out.status = RewriteStatus::Rejected;
    out.before = program;
    out.after = program; // a non-adopted rewrite NEVER changes the program

    auto reject = [&](std::string_view reason, Verdict v) {
        out.status = (v == Verdict::Error) ? RewriteStatus::Error : RewriteStatus::Rejected;
        out.after = program;
        out.reason = std::string(reason);
        out.certificate = detail::mint_certificate(v, rule.name, "none",
                                                   {std::string(reason)}, program, program);
        return out;
    };

    // Budget: node ceiling.
    if (detail::count_nodes(program) > budget.max_nodes)
        return reject("budget exceeded: program exceeds max_nodes", Verdict::Unknown);

    detail::Ctx c{budget, 0, false};
    detail::RewriteOne r = detail::rewrite_one(program, rule, c, 0);
    if (c.exceeded)
        return reject("budget exceeded: matching exceeded max_steps", Verdict::Unknown);
    if (!r.found)
        return reject("no match for pattern", Verdict::Unknown);

    // Guards are evaluated against the bound operands BEFORE substitution
    // validity: a failing guard is a REJECTION (not an adoption), and takes
    // precedence over a computed-wildcard failure.
    std::string why;
    if (!detail::eval_guard(rule.guard, r.bindings, why))
        return reject("guard rejected: " + why, Verdict::Unknown);
    if (r.malformed)
        return reject("malformed rule: unbound/uncomputed replacement wildcard", Verdict::Error);

    const SemExpr candidate = r.whole_after;
    if (!detail::check_preservation(rule.preserve, program, candidate, why))
        return reject("preservation rejected: " + why, Verdict::Unknown);

    // Sound, internal equivalence decision.
    detail::Decision d = detail::decide(program, candidate, budget);
    if (d.verdict == Verdict::Unknown && c.exceeded)
        return reject("budget exceeded: canonicalization exceeded max_steps", Verdict::Unknown);

    const SemExpr before = program;
    const SemExpr after = candidate;

    // ---- EXTERNAL / AUTHORITATIVE certificate path (b) ------------------
    if (rule.proof.has_value()) {
        const Certificate &ext = *rule.proof;
        // The supplied certificate is authoritative: no fallback to the
        // internal path when it fails (tampered/missing/wrong => REJECTED).
        bool ok = check_certificate(ext, before, after, budget);
        // Conservative stance (standalone module): an external discharge may
        // only corroborate a rewrite that our SOUND normalizer also proves.
        if (!ok || !is_proof_grade(d.verdict))
            return reject("external certificate not admissible (tampered/unverified)",
                          Verdict::Unknown);
        out.status = RewriteStatus::Applied;
        out.after = after;
        out.reason = "adopted via independently re-checked external certificate";
        out.certificate = ext;
        return out;
    }

    // ---- INTERNAL sound fast path (a) ----------------------------------
    if (is_proof_grade(d.verdict)) {
        out.status = RewriteStatus::Applied;
        out.after = after;
        out.reason = "adopted via " + d.solver;
        out.certificate = detail::mint_certificate(d.verdict, rule.name, d.solver,
                                                   d.rules, before, after);
        // Independently re-check our own minted certificate before adopting.
        if (!check_certificate(out.certificate, before, after, budget))
            return reject("internal certificate failed independent re-check", Verdict::Unknown);
        return out;
    }

    return reject("equivalence not established by sound canonicalization/reflexivity "
                  "(no proof-grade certificate); rewrite not adopted", Verdict::Unknown);
}

// --------------------------------------------------------------------------
// rewrite_fixpoint — bounded repeated application (Budget.max_steps).
// --------------------------------------------------------------------------
inline FixpointResult rewrite_fixpoint(const SemanticModel &model, const SemExpr &program,
                                       const std::vector<RewriteRule> &rules,
                                       const Budget &budget) {
    FixpointResult res{program, 0};
    // Total rewrites AND total passes are bounded by max_steps: unbounded rule
    // application is impossible.
    std::size_t passes = 0;
    while (passes++ < budget.max_steps) {
        if (res.rewrites >= budget.max_steps) break;
        bool changed = false;
        for (const auto &rule : rules) {
            if (res.rewrites >= budget.max_steps) break;
            RewriteOutcome o = apply(model, res.expr, rule, budget);
            if (o.status == RewriteStatus::Applied) {
                res.expr = o.after;
                ++res.rewrites;
                changed = true;
            }
        }
        if (!changed) break;
    }
    return res;
}

} // namespace a05
} // namespace sem
} // namespace dynamo

#endif // DYNAMO_REWRITE_ENGINE_HPP
