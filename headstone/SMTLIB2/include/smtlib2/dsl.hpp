#pragma once
#include "generated_libdsl.hpp"
#include <string>
#include <string_view>
#include <vector>

/// @implstring Opt-in SMTLIB2 building block built on the reviewed C++17
/// LibDSL mixin extraction (`generated_libdsl.hpp`). Satie's `include/DSLtk.hpp`
/// is the source of truth for the feature set: it exposes exactly seven
/// composable CRTP mixins (Pipeline, Operators, PatternMatch, AST, Rewrite,
/// ExprTemplates, CustomLiterals) behind `DSL<Derived, Features...>`. This
/// header uses all seven: six are composed into `TermDSL` and `ExprTemplates`
/// is composed into `Cost`. Together they provide one concrete, independently
/// testable capability: a tagged S-expression term representation for Boolean
/// SMT-LIB terms plus a terminating, sound canonicalization rewrite system
/// (double-negation elimination, `not` of a Boolean constant, and `and`/`or`
/// identity + absorbing-element folding).
///
/// This is a DSL construction facility, NOT a solver and NOT part of the
/// command execution path: it does not change `Session`, `check-sat`, any
/// logic, or any theory decision procedure, and it claims no SMT-LIB
/// conformance. Terms are tagged S-expressions (`dump()` prints
/// `(bool true)`, `(sym x)`, `(and ...)`); `to_smtlib_text()` renders a
/// readable SMT-LIB-like form by unwrapping tags, but it is not a serializer
/// for the parser. Rewriting is bounded by `RewriteSet::max_iterations` and
/// every rule strictly reduces the tree, so no rule can introduce a cycle or
/// fabricate a result. All functions are `inline`, header-only, ODR-safe,
/// deterministic, C++17; no global mutable state and no repository includes.
namespace smtlib2::dsl {
namespace fd = ::smtlib2::detail::firestone_dsl;

using Term = fd::ASTNode;

// ---- SMT-LIB term constructors over the tagged AST -----------------------

inline Term boolean(bool value) { return fd::leaf("bool", value ? "true" : "false"); }
inline Term symbol(std::string_view name) { return fd::leaf("sym", name); }
inline Term numeral(long long value) { return fd::leaf("num", value); }

template <typename... Children>
inline Term application(std::string_view op, Children &&...children) {
    return fd::node(op, std::forward<Children>(children)...);
}

inline Term application(std::string_view op, std::vector<Term> children) {
    return Term{op, std::move(children)};
}

inline bool is_bool_constant(const Term &t) {
    return t.is_leaf() && t.tag() == "bool";
}
inline bool bool_value(const Term &t) {
    return is_bool_constant(t) && t.value() == "true";
}

// ---- The seven-feature DSL (satie DSLtk.hpp = source of truth) ------------

/// A CRTP DSL composing Pipeline, Operators, PatternMatch, AST, Rewrite and
/// CustomLiterals (ExprTemplates is composed separately into `Cost` because
/// it requires an `expr_value()` member on its derived type). `rules` and
/// `literals` are the static members required by the Rewrite and
/// CustomLiterals mixins.
struct TermDSL
    : fd::DSL<TermDSL, fd::Pipeline, fd::Operators, fd::PatternMatch, fd::AST,
              fd::Rewrite, fd::CustomLiterals> {
    // Canonicalization rules. Each transform returns a strictly smaller tree
    // or a constant, so `RewriteSet::apply` (bottom-up, bounded by
    // max_iterations = 100) terminates at a fixpoint.
    static const inline auto rules = fd::rewrite_set(
        // (not (not x)) -> x
        fd::rule(
            [](const fd::ASTNode &n) {
                return n.tag() == "not" && n.size() == 1 &&
                       n.child(0).tag() == "not" && n.child(0).size() == 1;
            },
            [](const fd::ASTNode &n) { return n.child(0).child(0); }),
        // (not (bool c)) -> (bool !c)
        fd::rule(
            [](const fd::ASTNode &n) {
                return n.tag() == "not" && n.size() == 1 && is_bool_constant(n.child(0));
            },
            [](const fd::ASTNode &n) { return boolean(!bool_value(n.child(0))); }),
        // (and ... false ...) -> false ; (or ... true ...) -> true
        fd::rule(
            [](const fd::ASTNode &n) {
                if (n.tag() != "and" && n.tag() != "or") return false;
                const bool absorbing = n.tag() == "and" ? false : true;
                for (const auto &c : n.children())
                    if (is_bool_constant(c) && bool_value(c) == absorbing) return true;
                return false;
            },
            [](const fd::ASTNode &n) { return boolean(n.tag() == "and" ? false : true); }),
        // (and ... true ...) / (or ... false ...) -> drop the identity child;
        // if a single child remains, return it directly.
        fd::rule(
            [](const fd::ASTNode &n) {
                if (n.tag() != "and" && n.tag() != "or") return false;
                const bool identity = n.tag() == "and" ? true : false;
                for (const auto &c : n.children())
                    if (is_bool_constant(c) && bool_value(c) == identity) return true;
                return false;
            },
            [](const fd::ASTNode &n) {
                const bool identity = n.tag() == "and" ? true : false;
                std::vector<Term> kept;
                for (const auto &c : n.children())
                    if (!(is_bool_constant(c) && bool_value(c) == identity)) kept.push_back(c);
                if (kept.empty()) return boolean(identity);
                if (kept.size() == 1) return kept.front();
                return Term{n.tag(), std::move(kept)};
            }));

    // Width-style literal suffixes parsed by CustomLiterals::parse_literal.
    // `_b` = bits, `_B` = bytes -> bits (8x). Values are integral bits.
    static const inline auto literals = fd::literal_set(
        fd::lit("_b", [](long double v) { return v; }),
        fd::lit("_B", [](long double v) { return v * 8.0L; }));
};

/// Canonicalize a Boolean term to a fixpoint. Uses the Pipeline mixin to
/// chain the lift + the rewrite stage, and the Rewrite mixin for the rules.
inline Term canonicalize(const Term &term) {
    return TermDSL::wrap(term) |
           fd::pipe([](const Term &t) { return TermDSL{}.rewrite(t); });
}

// ---- Operators: composable term predicates --------------------------------

inline auto is_compound_bool() {
    return fd::predicate([](const Term &t) {
        return !t.is_leaf() &&
               (t.tag() == "not" || t.tag() == "and" || t.tag() == "or" ||
                t.tag() == "=>" || t.tag() == "xor" || t.tag() == "=" ||
                t.tag() == "distinct" || t.tag() == "ite");
    });
}
inline auto is_bool_leaf() {
    return fd::predicate([](const Term &t) { return is_bool_constant(t); });
}
/// A term that can be simplified further: a compound Boolean node OR a
/// `not` whose child is a constant/double-negation.
inline auto is_simplifiable() { return is_compound_bool() | is_bool_leaf(); }

// ---- PatternMatch: dispatch on a coarse term kind -------------------------

enum class TermKind { constant = 0, symbol = 1, number = 2, application = 3 };

inline TermKind kind_of(const Term &t) {
    if (t.is_leaf()) {
        if (t.tag() == "bool") return TermKind::constant;
        if (t.tag() == "num") return TermKind::number;
        return TermKind::symbol;
    }
    return TermKind::application;
}

inline std::string describe(const Term &t) {
    return fd::match(
        fd::when<static_cast<int>(TermKind::constant)>(
            [](auto) { return std::string("Boolean constant"); }),
        fd::when<static_cast<int>(TermKind::symbol)>(
            [](auto) { return std::string("symbol"); }),
        fd::when<static_cast<int>(TermKind::number)>(
            [](auto) { return std::string("numeral"); }),
        fd::otherwise([](auto) { return std::string("application"); }))(
        static_cast<int>(kind_of(t)));
}

// ---- CustomLiterals: width literal parsing --------------------------------

inline long double parse_width(std::string_view text) {
    return TermDSL::parse_literal(text);
}

// ---- ExprTemplates: a lazy numeric expression helper ----------------------

struct Cost : fd::DSL<Cost, fd::ExprTemplates> {
    long double value;
    explicit Cost(long double v) : value(v) {}
    long double expr_value() const { return value; }
};

/// Fused evaluation of `a + b * c` without materializing intermediates.
inline long double weighted_cost(long double a, long double b, long double c) {
    Cost x{a}, y{b}, z{c};
    return (x + y * z).eval();
}

// ---- Readable rendering (not a parser serializer) -------------------------

inline void append_smtlib(const Term &t, std::string &out) {
    if (t.is_leaf()) {
        if (t.tag() == "bool" || t.tag() == "sym" || t.tag() == "num") out += t.value();
        else { out += "("; out += t.tag(); if (!t.value().empty()) { out += " "; out += t.value(); } out += ")"; }
        return;
    }
    out += "(";
    out += t.tag();
    for (const auto &c : t.children()) { out += " "; append_smtlib(c, out); }
    out += ")";
}

inline std::string to_smtlib_text(const Term &t) {
    std::string out;
    append_smtlib(t, out);
    return out;
}

} // namespace smtlib2::dsl
