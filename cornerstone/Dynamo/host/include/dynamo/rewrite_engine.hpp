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
// equality of canonical forms => semantic equivalence. The canonicalizer is the
// SHARED <dynamo/normalize.hpp> implementation whose rules are
// value/width/definedness/effect preserving and whose preconditions are
// explicit; it never reorders effectful operands and never narrows a node
// (mixed-width identities are restored with an explicit `Zext`). A bounded
// differential check is NEVER used to claim universal equivalence. `check_certificate` re-runs the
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

#include <dynamo/normalize.hpp>
#include <dynamo/semantic.hpp>

#include <algorithm>
#include <charconv>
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
    unsigned depth = 0;
    for (char c : s) {
        if (c == '(') ++depth;
        if (c == ')' && depth) --depth;
        if (depth == 0 && (c == ',' || c == '&' || c == ' ' || c == '\t' || c == '\n' || c == '\r')) {
            if (!cur.empty()) { out.push_back(cur); cur.clear(); }
        } else {
            cur += c;
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

// Effect classification is SHARED with every other engine: the single
// definition lives in <dynamo/normalize.hpp>. `dangerous_op` is the historical
// name for "effectful OR non-total" (memory/state/call/composition/trap plus
// undef/poison/freeze/div-rem) and is kept because the preservation checks
// below are defined in terms of it.
inline bool dangerous_op(Op o) { return normalize::is_unsafe_op(o); }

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

inline bool is_commutative_binop(Op o) { return normalize::is_commutative_op(o); }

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

// --------------------------------------------------------------------------
// Canonicalization is DELEGATED to the single shared, effect-safe
// implementation in <dynamo/normalize.hpp>. The old private `simplify_once` /
// `canon_node` pair is gone: it rewrote `Add_w(x_8, 0) -> x_8`, silently
// narrowing the node's declared width, which is UNSOUND in a signed-comparison
// context (see reports/W07.md). normalize.hpp restores the width with an
// explicit `Zext` or declines the rewrite.
// --------------------------------------------------------------------------
inline normalize::Options normalize_options(const Budget &budget) {
    normalize::Options o;
    o.algebraic = true;
    o.commutative_sort = true;
    o.width_coercion = true; // never narrow
    o.max_steps = budget.max_steps;
    o.max_depth = budget.max_depth;
    return o;
}

inline normalize::Result canonical_result(const SemExpr &e, const Budget &budget) {
    return normalize::canonical(e, normalize_options(budget));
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
        if (tok.back() != ')' || tok.find(')', lp) != tok.size() - 1 ||
            tok.find('(', lp + 1) != std::string::npos) {
            why = "malformed guard atom: '" + tok + "'"; return false;
        }
        std::string body = inner_arg(tok);
        auto comma = body.find(',');
        std::string var = comma == std::string::npos ? body : body.substr(0, comma);
        long long param = 0;
        const bool needs_param = fn == "eq" || fn == "fits_signed";
        if (needs_param != (comma != std::string::npos)) {
            why = "wrong guard arity: '" + tok + "'"; return false;
        }
        if (needs_param) {
            std::string_view arg(body.data() + comma + 1, body.size() - comma - 1);
            while (!arg.empty() && (arg.front() == ' ' || arg.front() == '\t')) arg.remove_prefix(1);
            while (!arg.empty() && (arg.back() == ' ' || arg.back() == '\t')) arg.remove_suffix(1);
            auto parsed = std::from_chars(arg.data(), arg.data() + arg.size(), param);
            if (parsed.ec != std::errc{} || parsed.ptr != arg.data() + arg.size()) {
                why = "invalid guard parameter: '" + tok + "'"; return false;
            }
        }
        while (!var.empty() && (var.back() == ' ' || var.back() == '\t')) var.pop_back();
        auto first = var.find_first_not_of(" \t");
        var = first == std::string::npos ? "" : var.substr(first);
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
    // (b) Canonical-form equality under the shared, sound, effect-safe
    //     normalization (normalize.hpp). Every rule it applies is width- and
    //     effect-preserving, so equal normal forms imply equivalence. A budget
    //     truncation means "no decision" (Unknown), never a proof.
    normalize::Result rb = canonical_result(before, budget);
    normalize::Result ra = canonical_result(after, budget);
    if (!rb.budget_exceeded && !ra.budget_exceeded && rb.sexp() == ra.sexp()) {
        d.verdict = Verdict::Certified;
        d.solver = "canonicalization";
        std::set<std::string> fired;
        for (normalize::Rule r : rb.applied) fired.insert(std::string(normalize::rule_name(r)));
        for (normalize::Rule r : ra.applied) fired.insert(std::string(normalize::rule_name(r)));
        d.rules.assign(fired.begin(), fired.end());
        if (d.rules.empty()) d.rules.push_back("canonical-form-equality");
    } else {
        d.verdict = Verdict::Unknown;
        d.solver = "none";
        d.rules = {"equivalence not established by sound canonicalization"};
    }
    return d;
}

inline std::string canonical_sexp_impl(const SemExpr &e, const Budget &budget) {
    return canonical_result(e, budget).sexp();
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
    return detail::canonical_result(e, budget).expr;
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
            if (o.status == RewriteStatus::Applied &&
                expr_to_sexp(o.after) != expr_to_sexp(res.expr)) {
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
