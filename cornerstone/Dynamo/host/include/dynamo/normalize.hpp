#ifndef DYNAMO_NORMALIZE_HPP
#define DYNAMO_NORMALIZE_HPP

// ===========================================================================
// Shared, effect-safe semantic normalization (W07, corrective round).
//
// ONE canonicalizer for every engine that used to carry its own copy
// (a05 rewrite_engine, a07 synthesis_engine, a09 lowering; a06 proof_engine
// still has a private copy — see reports/W07.md, it is NOT owned by W07).
//
// Every rule carries
//   * an explicit PRECONDITION predicate  (precondition_holds / check()),
//   * a documented DOMAIN                (rule_domain()),
//   * a documented OBLIGATION            (rule_obligation()).
// A rule is applied only when its precondition holds; the rewrite is
// value-, width-, definedness- and effect-preserving, so it is sound in ANY
// context (the frozen eval() masks operands to the parent node's width, so a
// rule whose result has the SAME declared width and the SAME bit value is
// substitutable everywhere, including inside comparisons and signed ops).
//
// WIDTH COERCION IS EXPLICIT. The pre-W07 duplicated canonicalizers rewrote
// `Add_32(x_8, 0_32) -> x_8`, silently NARROWING the node's declared width.
// That is unsound: a parent signed comparison uses `ow = max(operand widths)`,
// so `slt_32(Add_32(x_8,0), y_8)` and `slt_32(x_8, y_8)` differ for x = 0x80
// (0 vs 1). This library never narrows: when the kept operand is narrower than
// the node it emits an explicit `Zext` to the node width, which preserves both
// value and type. When `Options::width_coercion == false` the rule is simply
// not applied (conservative), never narrowed.
//
// EFFECT SAFETY. `is_effectful_op`, `is_nontotal_op`, `is_reorder_safe`,
// `is_always_defined` are the single definitions used by every consumer.
//   * Commutative sorting (the only rule that REORDERS) is applied only when
//     BOTH operands are reorder-safe (no memory/state/call/seq/parallel/trap,
//     no undef/poison/freeze/div-rem). Effectful commutative operands are left
//     in their original order.
//   * Rules that DROP an operand (MulZero, AndZero) require that operand to be
//     effect-free AND always-defined (a `Var` may be unbound => undefined, so
//     `mul(x,0) -> 0` is NOT applied to it).
//   * All other rules rewrite only pure (effect-free) nodes and keep the
//     inspected operand, so no effect, trap or undefinedness is reordered,
//     duplicated or dropped.
//
// This header is additive: no existing public signature changes. Consumers
// delegate here (see rewrite_engine.hpp / synthesis_engine.hpp / lowering.hpp).
// ===========================================================================

#include <dynamo/semantic.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace dynamo {
namespace sem {
namespace normalize {

// --------------------------------------------------------------------------
// 1. The rule catalogue: name + documented domain + documented obligation.
// --------------------------------------------------------------------------
enum class Rule {
    NegToSub,       // Neg(x)        -> Sub(0, x)
    AddZero,        // Add(x, 0)     -> x | Zext(x)
    SubZero,        // Sub(x, 0)     -> x | Zext(x)
    MulOne,         // Mul(x, 1)     -> x | Zext(x)
    OrZero,         // Or(x, 0)      -> x | Zext(x)
    XorZero,        // Xor(x, 0)     -> x | Zext(x)
    MulZero,        // Mul(x, 0)     -> Const(0, w)   [x always-defined]
    AndZero,        // And(x, 0)     -> Const(0, w)   [x always-defined]
    SelectConst,    // Select(k!=0,t,f) -> t ; Select(0,t,f) -> f
    MulPow2ToShl,   // Mul(x, 2^j)   -> Shl(x, j), 1 <= j < w
    CommutativeSort // op(a,b)       -> op(b,a) when sexp(b) < sexp(a)
};

inline std::string_view rule_name(Rule r) {
    switch (r) {
    case Rule::NegToSub: return "NegToSub";
    case Rule::AddZero: return "AddZero";
    case Rule::SubZero: return "SubZero";
    case Rule::MulOne: return "MulOne";
    case Rule::OrZero: return "OrZero";
    case Rule::XorZero: return "XorZero";
    case Rule::MulZero: return "MulZero";
    case Rule::AndZero: return "AndZero";
    case Rule::SelectConst: return "SelectConst";
    case Rule::MulPow2ToShl: return "MulPow2ToShl";
    case Rule::CommutativeSort: return "CommutativeSort";
    }
    return "?";
}

inline std::string_view rule_domain(Rule r) {
    switch (r) {
    case Rule::NegToSub:
        return "effect-free Neg_w(x) with 1<=w<=64 and x.width<=w";
    case Rule::AddZero:
        return "effect-free Add_w(x, 0) with 1<=w<=64 and 1<=x.width<=w";
    case Rule::SubZero:
        return "effect-free Sub_w(x, 0) with 1<=w<=64 and 1<=x.width<=w";
    case Rule::MulOne:
        return "effect-free Mul_w(x, 1) with 1<=w<=64 and 1<=x.width<=w";
    case Rule::OrZero:
        return "effect-free Or_w(x, 0) with 1<=w<=64 and 1<=x.width<=w";
    case Rule::XorZero:
        return "effect-free Xor_w(x, 0) with 1<=w<=64 and 1<=x.width<=w";
    case Rule::MulZero:
        return "effect-free Mul_w(x, 0) with 1<=w<=64, 1<=x.width<=w and x "
               "ALWAYS DEFINED (no unbound Var/StateRead/undef/div)";
    case Rule::AndZero:
        return "effect-free And_w(x, 0) with 1<=w<=64, 1<=x.width<=w and x "
               "ALWAYS DEFINED (no unbound Var/StateRead/undef/div)";
    case Rule::SelectConst:
        return "effect-free Select_w(Const c, t, f) with 1<=w<=64, c != 0 "
               "(-> t) or c == 0 (-> f), and 1<=branch.width<=w";
    case Rule::MulPow2ToShl:
        return "effect-free Mul_w(x, 2^j) with 1<=w<=64, 1<=j<w, "
               "1<=x.width<=w";
    case Rule::CommutativeSort:
        return "op(a,b) for op in {Add,Mul,And,Or,Xor,Eq,Ne} where BOTH a and b "
               "are reorder-safe (effect-free and total)";
    }
    return "?";
}

inline std::string_view rule_obligation(Rule r) {
    switch (r) {
    case Rule::NegToSub:
        return "eval(Neg_w(x)) == eval(Sub_w(0,x)) bit-for-bit at width w; "
               "two's-complement modular negation";
    case Rule::AddZero:
        return "eval(Add_w(x,0)) == eval(zext_w(x)) at width w (identity when "
               "x.width==w); same definedness and effects";
    case Rule::SubZero:
        return "eval(Sub_w(x,0)) == eval(zext_w(x)) at width w";
    case Rule::MulOne:
        return "eval(Mul_w(x,1)) == eval(zext_w(x)) at width w";
    case Rule::OrZero:
        return "eval(Or_w(x,0)) == eval(zext_w(x)) at width w";
    case Rule::XorZero:
        return "eval(Xor_w(x,0)) == eval(zext_w(x)) at width w";
    case Rule::MulZero:
        return "eval(Mul_w(x,0)) == 0 at width w AND definedness matches, which "
               "requires x to be always defined (x is DROPPED)";
    case Rule::AndZero:
        return "eval(And_w(x,0)) == 0 at width w AND definedness matches, which "
               "requires x to be always defined (x is DROPPED)";
    case Rule::SelectConst:
        return "eval(Select_w(c,t,f)) == eval(zext_w(branch)) for a constant "
               "condition c; the unselected arm is never evaluated";
    case Rule::MulPow2ToShl:
        return "eval(Mul_w(x,2^j)) == eval(Shl_w(x,j)) for 1<=j<w (modular "
               "multiplication by a power of two is a left shift)";
    case Rule::CommutativeSort:
        return "eval(op(a,b)) == eval(op(b,a)) for the listed operators; "
               "requires both operands reorder-safe so no effect/trap order "
               "changes";
    }
    return "?";
}

inline const std::array<Rule, 11> &all_rules() {
    static const std::array<Rule, 11> kRules = {
        Rule::NegToSub,     Rule::AddZero,   Rule::SubZero, Rule::MulOne,
        Rule::OrZero,       Rule::XorZero,   Rule::MulZero, Rule::AndZero,
        Rule::SelectConst,  Rule::MulPow2ToShl, Rule::CommutativeSort};
    return kRules;
}

// --------------------------------------------------------------------------
// 2. Effect / purity / definedness classification (single definition).
// --------------------------------------------------------------------------
// Observable effects and control composition: never reordered, and any node
// containing one is outside the algebraic-rule domain.
inline bool is_effectful_op(Op o) {
    switch (o) {
    case Op::Load: case Op::Store: case Op::StateRead: case Op::StateWrite:
    case Op::Call: case Op::Seq: case Op::Parallel: case Op::Trap:
        return true;
    default:
        return false;
    }
}

// May be undefined / trap / is a nondeterminism marker: never reordered.
inline bool is_nontotal_op(Op o) {
    switch (o) {
    case Op::UDiv: case Op::URem: case Op::SDiv: case Op::SRem:
    case Op::Undef: case Op::Poison: case Op::Freeze:
        return true;
    default:
        return false;
    }
}

// Union used by consumers that need the historical "dangerous" set.
inline bool is_unsafe_op(Op o) { return is_effectful_op(o) || is_nontotal_op(o); }

inline bool is_commutative_op(Op o) {
    switch (o) {
    case Op::Add: case Op::Mul: case Op::And: case Op::Or: case Op::Xor:
    case Op::Eq: case Op::Ne:
        return true;
    default:
        return false;
    }
}

inline bool has_effect(const SemExpr &e) {
    if (is_effectful_op(e.op)) return true;
    for (const auto &a : e.args)
        if (has_effect(a)) return true;
    return false;
}

inline bool may_be_nontotal(const SemExpr &e) {
    if (is_nontotal_op(e.op)) return true;
    for (const auto &a : e.args)
        if (may_be_nontotal(a)) return true;
    return false;
}

inline bool is_effect_free(const SemExpr &e) { return !has_effect(e); }

// Safe to REORDER or to eliminate around: no observable effect, no trap/undef.
inline bool is_reorder_safe(const SemExpr &e) {
    return !has_effect(e) && !may_be_nontotal(e);
}

// Yields a defined value for EVERY environment/state (no unbound Var, no
// StateRead, no undef/poison, no trap). Required by rules that DROP an operand.
inline bool is_always_defined(const SemExpr &e) {
    if (has_effect(e)) return false;
    switch (e.op) {
    case Op::Const:
        return e.width >= 1 && e.width <= 64;
    case Op::Var: case Op::StateRead:
    case Op::Undef: case Op::Poison:
    case Op::UDiv: case Op::URem: case Op::SDiv: case Op::SRem:
        return false;
    case Op::Freeze:
        return true; // freeze yields 0 when its operand is undefined
    default:
        break;
    }
    if (e.width < 1 || e.width > 64) return false;
    for (const auto &a : e.args)
        if (!is_always_defined(a)) return false;
    return true;
}

// Constant value masked to the constant's own width (frozen modular model).
inline std::optional<std::uint64_t> const_bits(const SemExpr &e) {
    if (e.op != Op::Const || e.width < 1 || e.width > 64) return std::nullopt;
    return static_cast<std::uint64_t>(e.imm) & mask_of(e.width);
}
inline bool is_const_bits(const SemExpr &e, std::uint64_t v) {
    auto b = const_bits(e);
    return b.has_value() && *b == v;
}

// --------------------------------------------------------------------------
// 3. Explicit preconditions.
// --------------------------------------------------------------------------
struct Precondition {
    bool holds = false;
    std::string why; // diagnostic; empty when holds
};

namespace detail {
inline Precondition yes() { return {true, {}}; }
inline Precondition no(std::string w) { return {false, std::move(w)}; }
inline bool good_width(unsigned w) { return w >= 1 && w <= 64; }
} // namespace detail

// `check(rule, node)` is the authoritative precondition for applying `rule` at
// `node` (children are assumed already canonical). It never inspects or
// rewrites subterms other than the node's own operands.
inline Precondition check(Rule r, const SemExpr &e) {
    using detail::no;
    using detail::yes;
    const bool shape_ok = detail::good_width(e.width);

    auto effect_gate = [&](const char *what) -> Precondition {
        if (has_effect(e))
            return no(std::string(what) +
                      ": subtree has an observable effect/trap "
                      "(Load/Store/StateRead/StateWrite/Call/Seq/Parallel/Trap)");
        return yes();
    };

    switch (r) {
    case Rule::NegToSub: {
        if (e.op != Op::Neg) return no("not a Neg node");
        if (!shape_ok) return no("node width outside 1..64");
        if (e.args.size() != 1) return no("Neg must have exactly 1 operand");
        if (e.args[0].width > e.width)
            return no("operand width exceeds node width");
        return effect_gate("NegToSub");
    }
    case Rule::AddZero:
    case Rule::OrZero:
    case Rule::XorZero: {
        const Op want = (r == Rule::AddZero) ? Op::Add
                      : (r == Rule::OrZero)  ? Op::Or
                                             : Op::Xor;
        if (e.op != want) return no("wrong operator for rule");
        if (!shape_ok) return no("node width outside 1..64");
        if (e.args.size() != 2) return no("expected a binary node");
        bool zero1 = is_const_bits(e.args[1], 0);
        bool zero0 = is_const_bits(e.args[0], 0);
        if (!zero1 && !zero0) return no("neither operand is a constant zero");
        const SemExpr &kept = zero1 ? e.args[0] : e.args[1];
        if (!detail::good_width(kept.width))
            return no("kept operand width outside 1..64");
        if (kept.width > e.width)
            return no("kept operand is wider than the node (cannot coerce)");
        return effect_gate(std::string(rule_name(r)).c_str());
    }
    case Rule::SubZero: {
        if (e.op != Op::Sub) return no("not a Sub node");
        if (!shape_ok) return no("node width outside 1..64");
        if (e.args.size() != 2) return no("expected a binary node");
        if (!is_const_bits(e.args[1], 0))
            return no("right operand is not a constant zero");
        const SemExpr &kept = e.args[0];
        if (!detail::good_width(kept.width))
            return no("kept operand width outside 1..64");
        if (kept.width > e.width)
            return no("kept operand is wider than the node");
        return effect_gate("SubZero");
    }
    case Rule::MulOne: {
        if (e.op != Op::Mul) return no("not a Mul node");
        if (!shape_ok) return no("node width outside 1..64");
        if (e.args.size() != 2) return no("expected a binary node");
        bool one1 = is_const_bits(e.args[1], 1);
        bool one0 = is_const_bits(e.args[0], 1);
        if (!one1 && !one0) return no("neither operand is a constant one");
        const SemExpr &kept = one1 ? e.args[0] : e.args[1];
        if (!detail::good_width(kept.width))
            return no("kept operand width outside 1..64");
        if (kept.width > e.width)
            return no("kept operand is wider than the node");
        return effect_gate("MulOne");
    }
    case Rule::MulZero:
    case Rule::AndZero: {
        const Op want = (r == Rule::MulZero) ? Op::Mul : Op::And;
        if (e.op != want) return no("wrong operator for rule");
        if (!shape_ok) return no("node width outside 1..64");
        if (e.args.size() != 2) return no("expected a binary node");
        bool zero1 = is_const_bits(e.args[1], 0);
        bool zero0 = is_const_bits(e.args[0], 0);
        if (!zero1 && !zero0) return no("neither operand is a constant zero");
        const SemExpr &dropped = zero1 ? e.args[0] : e.args[1];
        if (!detail::good_width(dropped.width))
            return no("dropped operand width outside 1..64");
        if (dropped.width > e.width)
            return no("dropped operand is wider than the node");
        auto pc = effect_gate(std::string(rule_name(r)).c_str());
        if (!pc.holds) return pc;
        if (!is_always_defined(dropped))
            return no("dropped operand is not always defined (unbound Var/"
                      "StateRead/undef/div could make the node undefined)");
        return yes();
    }
    case Rule::SelectConst: {
        if (e.op != Op::Select) return no("not a Select node");
        if (!shape_ok) return no("node width outside 1..64");
        if (e.args.size() != 3) return no("Select must have 3 operands");
        auto c = const_bits(e.args[0]);
        if (!c) return no("condition is not a constant");
        const SemExpr &chosen = (*c != 0) ? e.args[1] : e.args[2];
        if (!detail::good_width(chosen.width))
            return no("selected branch width outside 1..64");
        if (chosen.width > e.width)
            return no("selected branch is wider than the node");
        return effect_gate("SelectConst");
    }
    case Rule::MulPow2ToShl: {
        if (e.op != Op::Mul) return no("not a Mul node");
        if (!shape_ok) return no("node width outside 1..64");
        if (e.args.size() != 2) return no("expected a binary node");
        auto pow2_index = [&](const SemExpr &c) -> std::optional<unsigned> {
            auto v = const_bits(c);
            if (!v || *v == 0) return std::nullopt;
            if ((*v & (*v - 1)) != 0) return std::nullopt; // not a power of two
            unsigned j = 0;
            std::uint64_t x = *v;
            while (x > 1) { x >>= 1; ++j; }
            return j;
        };
        std::optional<unsigned> j1 = pow2_index(e.args[1]);
        std::optional<unsigned> j0 = pow2_index(e.args[0]);
        std::optional<unsigned> j = j1 ? j1 : j0;
        if (!j) return no("neither operand is a power-of-two constant");
        const SemExpr &kept = j1 ? e.args[0] : e.args[1];
        if (!detail::good_width(kept.width))
            return no("kept operand width outside 1..64");
        if (kept.width > e.width)
            return no("kept operand is wider than the node");
        if (*j < 1 || *j >= e.width)
            return no("exponent outside 1..w-1");
        return effect_gate("MulPow2ToShl");
    }
    case Rule::CommutativeSort: {
        if (!is_commutative_op(e.op)) return no("operator is not commutative");
        if (e.args.size() != 2) return no("expected a binary node");
        if (!is_reorder_safe(e.args[0]))
            return no("left operand is not reorder-safe "
                      "(effect/trap/undef could be reordered)");
        if (!is_reorder_safe(e.args[1]))
            return no("right operand is not reorder-safe "
                      "(effect/trap/undef could be reordered)");
        return yes();
    }
    }
    return no("unknown rule");
}

inline bool precondition_holds(Rule r, const SemExpr &e) { return check(r, e).holds; }

// --------------------------------------------------------------------------
// 4. Single-step application (re-checks the precondition; never narrows).
// --------------------------------------------------------------------------
namespace detail {
// Preserve the node's declared width: identity when already equal, otherwise an
// EXPLICIT zero-extension (the frozen eval masks operands to the parent width,
// so an identity rule with x.width < w means the width must be restored).
inline std::optional<SemExpr> keep_width(const SemExpr &kept, unsigned w,
                                        bool allow_coercion) {
    if (kept.width == w) return kept;
    if (!allow_coercion) return std::nullopt; // declined: never narrow
    return e_conv(Op::Zext, w, kept);
}
} // namespace detail

// Returns the normalized node, or nullopt when no licensed change applies
// (including "precondition holds but the node is already in normal form").
inline std::optional<SemExpr> apply_rule(Rule r, const SemExpr &e,
                                       bool allow_coercion = true) {
    if (!precondition_holds(r, e)) return std::nullopt;
    std::optional<SemExpr> out;
    switch (r) {
    case Rule::NegToSub: {
        SemExpr zero = e_const(0, e.width);
        out = e_bin(Op::Sub, zero, e.args[0]);
        out->width = e.width; // e_bin keeps max(), make identity explicit
        break;
    }
    case Rule::AddZero:
    case Rule::OrZero:
    case Rule::XorZero:
    case Rule::SubZero: {
        const bool right_is_zero =
            (r == Rule::SubZero) || is_const_bits(e.args[1], 0);
        const SemExpr &kept = right_is_zero ? e.args[0] : e.args[1];
        auto kw = detail::keep_width(kept, e.width, allow_coercion);
        if (!kw) return std::nullopt; // declined: no coercion allowed
        out = std::move(*kw);
        break;
    }
    case Rule::MulOne: {
        const SemExpr &kept = is_const_bits(e.args[1], 1) ? e.args[0] : e.args[1];
        auto kw = detail::keep_width(kept, e.width, allow_coercion);
        if (!kw) return std::nullopt; // declined: no coercion allowed
        out = std::move(*kw);
        break;
    }
    case Rule::MulZero:
    case Rule::AndZero:
        out = e_const(0, e.width);
        break;
    case Rule::SelectConst: {
        auto c = const_bits(e.args[0]);
        const SemExpr &chosen = (*c != 0) ? e.args[1] : e.args[2];
        auto kw = detail::keep_width(chosen, e.width, allow_coercion);
        if (!kw) return std::nullopt; // declined: no coercion allowed
        out = std::move(*kw);
        break;
    }
    case Rule::MulPow2ToShl: {
        auto v1 = const_bits(e.args[1]);
        auto v0 = const_bits(e.args[0]);
        auto is_pow = [](const std::optional<std::uint64_t> &v) {
            return v && *v != 0 && ((*v & (*v - 1)) == 0);
        };
        const bool use_right = is_pow(v1);
        const std::uint64_t k = use_right ? *v1 : *v0;
        const SemExpr &kept = use_right ? e.args[0] : e.args[1];
        unsigned j = 0;
        for (std::uint64_t x = k; x > 1; x >>= 1) ++j;
        // The shift amount is built at the operation width through the shared
        // width rule (docs/17 §15). `check()` already guarantees 1 <= j <= w-1,
        // so the conversion is value-preserving here.
        const std::uint64_t amount = sem::shift_amount(j, e.width);
        SemExpr sh = e_bin(Op::Shl, kept,
                           e_const(static_cast<long long>(amount), e.width));
        sh.width = e.width;
        out = std::move(sh);
        break;
    }
    case Rule::CommutativeSort: {
        // Normalizing application: swap only when the canonical order is
        // violated, so a sorted node is a fixpoint (no oscillation).
        if (!(expr_to_sexp(e.args[1]) < expr_to_sexp(e.args[0])))
            return std::nullopt;
        out = e;
        std::swap(out->args[0], out->args[1]);
        break;
    }
    }
    if (!out) return std::nullopt;
    // A rule that produces the identical node is not an application.
    if (expr_to_sexp(*out) == expr_to_sexp(e)) return std::nullopt;
    return out;
}

// --------------------------------------------------------------------------
// 5. Canonicalization options + replayable result.
// --------------------------------------------------------------------------
struct Options {
    bool algebraic = true;          // enable elimination/identity rules
    bool commutative_sort = true;   // enable the reordering rule
    bool width_coercion = true;     // explicit Zext instead of narrowing
    // When set, CommutativeSort is restricted to these operators (used by a09
    // lowering, which derives them from declared Trait::Commutative).
    std::optional<std::set<Op>> commutative_ops = std::nullopt;
    std::size_t max_steps = 1000000;
    std::size_t max_depth = 512;

    // Minimal structural policy: commutation sort only, no eliminations. This
    // is what a07's semantic hash used before consolidation (its hash is part
    // of existing certificates, so the policy is kept for hash stability).
    static Options structural_hash() {
        Options o;
        o.algebraic = false;
        o.commutative_sort = true;
        return o;
    }
    static Options lowering(const std::set<Op> &comm) {
        Options o;
        o.commutative_ops = comm;
        return o;
    }
    std::string policy() const;
    static std::optional<Options> parse_policy(std::string_view text);
};

struct Step {
    Rule rule;
    std::string from; // sexp of the rewritten node BEFORE the step
    std::string to;   // sexp of the rewritten node AFTER the step
};

struct Result {
    SemExpr expr;
    std::vector<Step> steps;      // ordered, replayable applications
    std::vector<Rule> applied;    // distinct, sorted, deterministic
    bool budget_exceeded = false; // normalization truncated (conservative)

    std::string sexp() const { return expr_to_sexp(expr); }
};

namespace detail {

inline bool rule_enabled(Rule r, const Options &o) {
    if (r == Rule::CommutativeSort) {
        if (!o.commutative_sort) return false;
        return true;
    }
    return o.algebraic;
}

inline bool rule_allowed_by_policy(Rule r, const Options &o, Op op) {
    if (r != Rule::CommutativeSort) return true;
    if (!o.commutative_ops.has_value()) return true;
    return o.commutative_ops->count(op) != 0;
}

struct Ctx {
    Options opt;
    std::size_t steps = 0;
    bool exceeded = false;
    std::vector<Step> logs;

    bool tick() {
        if (exceeded) return false;
        if (++steps > opt.max_steps) { exceeded = true; return false; }
        return true;
    }
    bool tick(std::size_t n) {
        for (std::size_t i = 0; i < n; ++i)
            if (!tick()) return false;
        return true;
    }
};

inline SemExpr go(const SemExpr &e, Ctx &c, unsigned depth) {
    if (c.exceeded) return e;
    if (depth > c.opt.max_depth) { c.exceeded = true; return e; }
    if (!c.tick()) return e;

    // WIDTH BARRIER (docs/17 §15.3): a node outside the 1..64 value domain has
    // no semantics, so no rewrite is applied to it or inside it. The normalizer
    // therefore reports the same "no value" as every other backend instead of
    // normalizing a tree that no engine can give a defined answer for.
    if (sem::produces_declared_value(e.op) && !sem::is_value_width(e.width))
        return e;

    SemExpr cur = e;
    for (auto &a : cur.args) a = go(a, c, depth + 1);
    if (c.exceeded) return cur;

    // Node-level rules to a fixpoint (each application strictly normalizes and
    // no rule can introduce a node matched by any rule, so this terminates;
    // the loop guard and the global step budget are belt-and-braces).
    for (int guard = 0; guard < 8; ++guard) {
        bool changed = false;
        for (Rule r : all_rules()) {
            if (!rule_enabled(r, c.opt)) continue;
            if (!rule_allowed_by_policy(r, c.opt, cur.op)) continue;
            if (!c.tick()) return cur;
            auto pc = check(r, cur);
            if (!pc.holds) continue;
            auto ap = apply_rule(r, cur, c.opt.width_coercion);
            if (!ap) continue;
            c.logs.push_back(Step{r, expr_to_sexp(cur), expr_to_sexp(*ap)});
            cur = std::move(*ap);
            changed = true;
            break;
        }
        if (!changed) break;
    }
    return cur;
}

} // namespace detail

inline Result canonical(const SemExpr &e, const Options &opt = Options{}) {
    detail::Ctx c;
    c.opt = opt;
    Result r;
    r.expr = detail::go(e, c, 0);
    r.steps = std::move(c.logs);
    r.budget_exceeded = c.exceeded;
    std::set<int> seen;
    for (const auto &s : r.steps) seen.insert(static_cast<int>(s.rule));
    for (int v : seen) r.applied.push_back(static_cast<Rule>(v));
    return r;
}

inline SemExpr canonical_expr(const SemExpr &e, const Options &opt = Options{}) {
    return canonical(e, opt).expr;
}
inline std::string canonical_sexp(const SemExpr &e, const Options &opt = Options{}) {
    return canonical(e, opt).sexp();
}

// --------------------------------------------------------------------------
// 6. Policy encoding (a certificate records the exact policy it was made with).
// --------------------------------------------------------------------------
inline std::string Options::policy() const {
    std::string r = "normalize/v1;alg=";
    r += algebraic ? "1" : "0";
    r += ";sort=";
    r += commutative_sort ? "1" : "0";
    r += ";coerce=";
    r += width_coercion ? "1" : "0";
    r += ";steps=" + std::to_string(max_steps);
    r += ";depth=" + std::to_string(max_depth);
    r += ";comm=";
    if (!commutative_ops.has_value()) {
        r += "*";
    } else {
        bool first = true;
        for (Op o : *commutative_ops) {
            if (!first) r += ",";
            first = false;
            r += std::string(op_name(o));
        }
        if (commutative_ops->empty()) r += "-";
    }
    return r;
}

inline std::optional<Options> Options::parse_policy(std::string_view text) {
    constexpr std::string_view kPrefix = "normalize/v1;";
    if (text.substr(0, kPrefix.size()) != kPrefix) return std::nullopt;
    Options o;
    std::size_t pos = kPrefix.size();
    bool saw_comm = false;
    while (pos < text.size()) {
        std::size_t eq = text.find('=', pos);
        if (eq == std::string_view::npos) return std::nullopt;
        std::size_t end = text.find(';', eq);
        if (end == std::string_view::npos) end = text.size();
        std::string key(text.substr(pos, eq - pos));
        std::string val(text.substr(eq + 1, end - eq - 1));
        auto num = [](const std::string &s) -> std::optional<std::size_t> {
            if (s.empty()) return std::nullopt;
            std::size_t v = 0;
            for (char ch : s) {
                if (ch < '0' || ch > '9') return std::nullopt;
                v = v * 10 + static_cast<std::size_t>(ch - '0');
            }
            return v;
        };
        if (key == "alg") {
            if (val != "0" && val != "1") return std::nullopt;
            o.algebraic = (val == "1");
        } else if (key == "sort") {
            if (val != "0" && val != "1") return std::nullopt;
            o.commutative_sort = (val == "1");
        } else if (key == "coerce") {
            if (val != "0" && val != "1") return std::nullopt;
            o.width_coercion = (val == "1");
        } else if (key == "steps") {
            auto n = num(val);
            if (!n) return std::nullopt;
            o.max_steps = *n;
        } else if (key == "depth") {
            auto n = num(val);
            if (!n) return std::nullopt;
            o.max_depth = *n;
        } else if (key == "comm") {
            saw_comm = true;
            if (val == "*") {
                o.commutative_ops = std::nullopt;
            } else {
                std::set<Op> s;
                if (val != "-") {
                    std::size_t st = 0;
                    while (st <= val.size()) {
                        std::size_t cpos = val.find(',', st);
                        std::string tok = val.substr(
                            st, cpos == std::string::npos ? std::string::npos
                                                          : cpos - st);
                        if (!tok.empty()) {
                            auto op = op_from_name(tok);
                            if (!op || !is_commutative_op(*op)) return std::nullopt;
                            s.insert(*op);
                        }
                        if (cpos == std::string::npos) break;
                        st = cpos + 1;
                    }
                }
                o.commutative_ops = std::move(s);
            }
        } else {
            return std::nullopt; // unknown policy key => reject
        }
        pos = end + 1;
    }
    if (!saw_comm) return std::nullopt;
    return o;
}

// --------------------------------------------------------------------------
// 7. Replayable normalization certificate.
//
// It certifies only SYNTACTIC normalization under a recorded policy, plus the
// fact that every recorded step is a licensed application of a rule whose
// precondition held. It is NOT an equivalence proof by itself: a consumer that
// wants equivalence must combine it with the per-rule obligations above (all of
// which are value/width/definedness/effect preserving — see rule_obligation).
// --------------------------------------------------------------------------
struct Certificate {
    std::string protocol = "dynamo.normalization/v1";
    std::string policy;
    std::string input;
    std::string output;
    EntityId input_hash = 0;
    EntityId output_hash = 0;
    std::vector<Step> steps;
    bool budget_exceeded = false;

    std::string digest() const;
    std::string to_json() const;
};

inline std::string Certificate::digest() const {
    std::string s = protocol + "|" + policy + "|" + input + "|" + output + "|" +
                    std::to_string(budget_exceeded);
    for (const auto &st : steps)
        s += "|" + std::string(rule_name(st.rule)) + ":" + st.from + "=>" + st.to;
    return std::to_string(stable_id(s));
}

inline std::string Certificate::to_json() const {
    auto esc = [](const std::string &v) {
        std::string r;
        for (char c : v) {
            if (c == '"' || c == '\\') r += '\\';
            r += c;
        }
        return r;
    };
    std::string r = "{\"protocol\":\"" + esc(protocol) + "\",\"policy\":\"" +
                    esc(policy) + "\",\"input\":\"" + esc(input) +
                    "\",\"output\":\"" + esc(output) + "\",\"input_hash\":" +
                    std::to_string(input_hash) + ",\"output_hash\":" +
                    std::to_string(output_hash) + ",\"budget_exceeded\":" +
                    (budget_exceeded ? "true" : "false") + ",\"digest\":\"" +
                    esc(digest()) + "\",\"steps\":[";
    bool first = true;
    for (const auto &st : steps) {
        if (!first) r += ",";
        first = false;
        r += "{\"rule\":\"" + esc(std::string(rule_name(st.rule))) +
             "\",\"from\":\"" + esc(st.from) + "\",\"to\":\"" + esc(st.to) + "\"}";
    }
    return r + "]}";
}

inline Certificate normalization_certificate(const SemExpr &e,
                                             const Options &opt = Options{}) {
    Result res = canonical(e, opt);
    Certificate c;
    c.policy = opt.policy();
    c.input = expr_to_sexp(e);
    c.output = res.sexp();
    c.input_hash = stable_id(c.input);
    c.output_hash = stable_id(c.output);
    c.steps = std::move(res.steps);
    c.budget_exceeded = res.budget_exceeded;
    return c;
}

// Independently REPLAY a certificate: re-parse, re-run normalization under the
// recorded policy, require the exact same output and step sequence, and verify
// that every step is a licensed application (precondition + rule instance).
inline bool replay(const Certificate &c, std::string *why = nullptr) {
    auto fail = [&](const std::string &w) {
        if (why) *why = w;
        return false;
    };
    if (c.protocol != "dynamo.normalization/v1") return fail("bad protocol");
    if (c.input_hash != stable_id(c.input)) return fail("input hash mismatch");
    if (c.output_hash != stable_id(c.output)) return fail("output hash mismatch");
    auto opt = Options::parse_policy(c.policy);
    if (!opt) return fail("unparseable policy");

    SemExpr in, out;
    try {
        in = sexp_to_expr(c.input);
        out = sexp_to_expr(c.output);
    } catch (...) {
        return fail("malformed sexp");
    }
    if (expr_to_sexp(in) != c.input) return fail("input not canonical sexp");

    // (1) Every recorded step must be a licensed rule instance.
    for (std::size_t i = 0; i < c.steps.size(); ++i) {
        const Step &st = c.steps[i];
        SemExpr from, to;
        try {
            from = sexp_to_expr(st.from);
            to = sexp_to_expr(st.to);
        } catch (...) {
            return fail("malformed step sexp");
        }
        auto pc = check(st.rule, from);
        if (!pc.holds) return fail("step " + std::to_string(i) +
                                   " precondition failed: " + pc.why);
        if (!detail::rule_enabled(st.rule, *opt))
            return fail("step uses a rule disabled by the policy");
        if (!detail::rule_allowed_by_policy(st.rule, *opt, from.op))
            return fail("step uses a rule outside the policy's op set");
        auto ap = apply_rule(st.rule, from, opt->width_coercion);
        if (!ap) return fail("step " + std::to_string(i) +
                             " is not an applicable rule instance");
        if (expr_to_sexp(*ap) != expr_to_sexp(to))
            return fail("step " + std::to_string(i) + " does not match the rule");
        if (opt->width_coercion && to.width != from.width)
            return fail("step changes the declared width (not type-preserving)");
    }

    // (2) Re-running the normalizer must reproduce output + steps exactly.
    Result re = canonical(in, *opt);
    if (re.budget_exceeded != c.budget_exceeded)
        return fail("budget flag not reproducible");
    if (re.sexp() != expr_to_sexp(out)) return fail("output not reproducible");
    if (re.steps.size() != c.steps.size())
        return fail("step count not reproducible");
    for (std::size_t i = 0; i < re.steps.size(); ++i) {
        if (re.steps[i].rule != c.steps[i].rule ||
            re.steps[i].from != c.steps[i].from ||
            re.steps[i].to != c.steps[i].to)
            return fail("step " + std::to_string(i) + " not reproducible");
    }

    // (3) The recorded output must be a normal-form fixpoint.
    if (!re.budget_exceeded && canonical_sexp(out, *opt) != expr_to_sexp(out))
        return fail("output is not a normal form");
    return true;
}

} // namespace normalize
} // namespace sem
} // namespace dynamo

#endif // DYNAMO_NORMALIZE_HPP
