"""Generate a reviewed C++17 extraction of LibDSL.hpp's CRTP feature mixins.

This is NOT a whole-LibDSL bundle.  LibDSL.hpp is C++20 (class-type NTTPs,
concepts, std::span, std::ranges, magic_enum, terminal/REPL/synth subsystems,
POSIX hooks, ...).  We extract a small, self-contained set of line ranges --
the composable DSL feature mixins (Pipeline, Operators, PatternMatch, AST,
Rewrite, ExprTemplates, CustomLiterals), their DSL<Derived, Features...> CRTP
base, and the FixedString / pattern helpers they rely on -- then apply
*reviewed* C++17 substitutions and a few injected C++17 front-ends.

The result lives in the distinct namespace smtlib2::detail::firestone_dsl so
it cannot collide with Firestone's `dsl`/`firestone` namespaces or with the
sibling `smtlib2::detail::firestone_frontend` extraction.

CLI (identical to extract_frontend.py):
    python3 extract_libdsl.py <libstone-root> <output-path>
"""
import argparse
import hashlib
from pathlib import Path


def reviewed(path, digest):
    """Read a pinned file, aborting if its SHA256 no longer matches."""
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != digest:
        raise SystemExit(f"{path}: changed; review source ranges and notices first")
    return data.decode("utf-8")


# --------------------------------------------------------------------------
# Reviewed C++17 front-ends.  These replace source ranges whose signatures
# use C++20 class-type NTTPs (`template <FixedString Tag>`) or trailing
# `requires`-clauses, which cannot be expressed with a textual substitution.
# Each block is a minimal, documented adaptation of the upstream code.
# --------------------------------------------------------------------------

# Traits standing in for C++20 concepts / traits used by the extracted ranges.
SHIM = r"""
// ---- C++17 compatibility shim -------------------------------------------
// The upstream ranges use C++20 std::remove_cvref_t, requires-expressions,
// std::convertible_to and std::equality_comparable_with.  These reviewed
// C++17 equivalents are injected here and referenced by the substitutions
// below.  All are class templates -> ODR-safe, no global mutable state.
template <class T>
using remove_cvref_t = std::remove_cv_t<std::remove_reference_t<T>>;

template <class T, class = void> struct has_matches : std::false_type {};
template <class T>
struct has_matches<T, std::void_t<decltype (T::matches (std::string_view{}))>>
    : std::true_type {};

template <class A, class B, class = void>
struct is_eq_comparable : std::false_type {};
template <class A, class B>
struct is_eq_comparable<
    A, B, std::void_t<decltype (std::declval<A> () == std::declval<B> ())>>
    : std::true_type {};

template <class T, class = void> struct has_eval : std::false_type {};
template <class T>
struct has_eval<T, std::void_t<decltype (std::declval<const T &> ().eval ())>>
    : std::true_type {};

template <class T, class = void> struct has_expr_value : std::false_type {};
template <class T>
struct has_expr_value<
    T, std::void_t<decltype (std::declval<const T &> ().expr_value ())>>
    : std::true_type {};
// --------------------------------------------------------------------------
"""

# leaf/node: upstream uses leaf<Tag>(value) / node<Tag>(children...) with a
# FixedString NTTP.  C++17 has no class-type NTTP, so the tag becomes an
# ordinary std::string_view argument: leaf("num", 1) / node("add", ...).
LEAF_NODE = r"""
// ---- AST leaf/node (replaces LibDSL.hpp 6741-6797) ----------------------
// Reviewed C++17 substitution: the upstream string tag is a class-type NTTP
// (template <FixedString Tag>), available only in C++20.  The tag is passed
// as a std::string_view function argument instead.  The two string_view /
// const char* `leaf` upstream overloads are folded into the single streaming
// template (same observable result, less ambiguity).
template <typename T>
inline ASTNode
leaf (std::string_view tag, T &&val)
{
  std::ostringstream os;
  os << std::forward<T> (val);
  return ASTNode{ tag, os.str () };
}

template <typename... Children>
inline ASTNode
node (std::string_view tag, Children &&...children)
{
  static_assert ((std::is_convertible_v<Children, ASTNode> && ...),
                 "node children must be ASTNode values");
  std::vector<ASTNode> v;
  v.reserve (sizeof...(children));
  (v.emplace_back (std::forward<Children> (children)), ...);
  return ASTNode{ tag, std::move (v) };
}
"""

AST_MIXIN = r"""
// ---- Feature: AST (replaces LibDSL.hpp 6799-6838) -----------------------
// C++17 adaptation: make_leaf/make_node take a std::string_view tag (NTTP
// tag and std::convertible_to requires-clause removed), and call the local
// leaf/node helpers unqualified.  Forward-declared above.
struct AST
{
  template <typename Derived> struct Mixin
  {
    template <typename T>
    static ASTNode
    make_leaf (std::string_view tag, T &&val)
    {
      return leaf (tag, std::forward<T> (val));
    }
    template <typename... Children>
    static ASTNode
    make_node (std::string_view tag, Children &&...children)
    {
      return node (tag, std::forward<Children> (children)...);
    }
  };
};
"""

REWRITE_RULE = r"""
// ---- Rewrite: RewriteRule / rule (replaces LibDSL.hpp 6840-6897) --------
// C++17 adaptation: the rule name was a FixedString NTTP stored as a
// `static constexpr std::string_view`.  Class-type NTTPs do not exist in
// C++17, and the name is never used by RewriteSet::apply, so it is dropped.
// The constexpr constructor/qualifier is dropped (instantiated with capturing
// lambdas, which are not C++17 literal types).
template <typename Pred, typename Trans> struct RewriteRule
{
  Pred pred;
  Trans trans;

  RewriteRule (Pred p, Trans t)
      : pred (std::move (p)), trans (std::move (t))
  {
  }

  std::optional<ASTNode>
  try_apply (const ASTNode &n) const
  {
    if (pred (n))
      return trans (n);
    return std::nullopt;
  }
};

template <typename Pred, typename Trans>
inline auto
rule (Pred &&p, Trans &&t)
{
  return RewriteRule<std::decay_t<Pred>, std::decay_t<Trans>>{
    std::forward<Pred> (p), std::forward<Trans> (t)
  };
}
"""

REWRITE_MIXIN = r"""
// ---- Feature: Rewrite (replaces LibDSL.hpp 6996-7031) -------------------
// C++17 adaptation: the trailing `requires requires { Derived::rules; }`
// clause is removed.  `Derived::rules` is only odr-used when rewrite() is
// called, which is exactly the upstream precondition.  Forward-declared above.
struct Rewrite
{
  template <typename Derived> struct Mixin
  {
    ASTNode
    rewrite (const ASTNode &tree) const
    {
      return Derived::rules.apply (tree);
    }
  };
};
"""

LITERAL_ENTRY = r"""
// ============================================================
//  CustomLiterals: literal suffix registration
// ============================================================
// ---- LiteralEntry / lit (replaces LibDSL.hpp 7263-7295) -----------------
// C++17 adaptation: the suffix was a FixedString NTTP exposed as a static
// constexpr std::string_view.  It becomes a std::string_view member set by
// lit("...", fn); constexpr is dropped for the same literal-type reason.
template <typename F> struct LiteralEntry
{
  F handler;
  std::string_view suffix;

  explicit LiteralEntry (std::string_view s, F f)
      : handler (std::move (f)), suffix (s)
  {
  }
};

template <typename F>
inline auto
lit (std::string_view suffix, F &&f)
{
  return LiteralEntry<std::decay_t<F>>{ suffix, std::forward<F> (f) };
}
"""

CUSTOM_LITERALS_MIXIN = r"""
// ============================================================
//  Feature: CustomLiterals
// ============================================================
// C++17 adaptation: trailing `requires requires { Derived::literals; }`
// removed (same rationale as Rewrite::Mixin).  Forward-declared above.
struct CustomLiterals
{
  template <typename Derived> struct Mixin
  {
    static long double
    parse_literal (std::string_view input)
    {
      return Derived::literals.parse (input);
    }
  };
};
"""

# --------------------------------------------------------------------------
# Reviewed C++17 textual substitutions applied to the assembled extraction.
# Each (old, new) is asserted present, then replaced globally, exactly like
# extract_frontend.py.  Comments name the C++20 feature being adapted.
# --------------------------------------------------------------------------
SUBSTITUTIONS = [
    # LibDSL.hpp is C++20; adapt the upstream `dsl::` self-qualifiers to the
    # distinct namespace.  `dsl::Predicate{lambda}` is a QUALIFIED name used
    # for CTAD (class template argument deduction); an unqualified
    # `Predicate{lambda}` inside Predicate<F> is the injected-class-name (the
    # current specialization) and would NOT deduce, so keep it qualified with
    # the fully-qualified namespace.  `dsl::predicate` (the free factory) is
    # simply unqualified.  Remaining `dsl::` in doc comments / string literals
    # document the upstream API and are harmless.
    ("dsl::Predicate{", "smtlib2::detail::firestone_dsl::Predicate{"),
    ("dsl::predicate", "predicate"),

    # FixedString: std::copy_n is not constexpr in C++17 -> manual loop.
    ("  constexpr FixedString (const char (&s)[N]) { std::copy_n (s, N, data); }",
     "  constexpr FixedString (const char (&s)[N]) { for (std::size_t i = 0; i < N; ++i) data[i] = s[i]; }"),
    # FixedString: defaulted operator== is C++20 -> manual constexpr body.
    ("  constexpr bool operator== (const FixedString &) const = default;",
     "  constexpr bool operator== (const FixedString &o) const { return view () == o.view (); }"),

    # pattern<S>: class-type NTTP (C++20) -> a static regex-match utility.
    ("template <FixedString S> struct pattern\n{\n  static constexpr std::string_view value = S.view ();",
     "struct pattern\n{"),
    ("  static constexpr bool\n  matches (std::string_view input)\n  {\n    return match_here (S.view (), input);\n  }",
     "  static constexpr bool\n  matches (std::string_view pat, std::string_view input)\n  {\n    return match_here (pat, input);\n  }"),

    # std::remove_cvref_t (C++20) -> local alias (shim).
    ("std::remove_cvref_t", "remove_cvref_t"),
    # requires-expression / std::convertible_to / std::equality_comparable_with
    # (C++20 concepts) -> C++17 detection traits (shim).
    ("requires { KeyT::matches (std::string_view{}); }", "has_matches<KeyT>::value"),
    ("std::convertible_to<K, std::string_view>", "std::is_convertible_v<K, std::string_view>"),
    ("std::equality_comparable_with<K, decltype (Key)>", "is_eq_comparable<K, decltype (Key)>::value"),
    # requires-expression in BinExpr/UnaryExpr eval (C++20) -> trait (shim),
    # using decay_t<decltype(operand)> so it works in both T and E contexts.
    ("requires { operand.eval (); }", "has_eval<std::decay_t<decltype (operand)>>::value"),
    ("requires { operand.expr_value (); }", "has_expr_value<std::decay_t<decltype (operand)>>::value"),

    # constexpr constructors of class templates instantiated with capturing
    # lambdas (non-literal in C++17) -> drop constexpr (constexpr-ness is not
    # needed for ODR safety or for any of these value types).
    ("explicit constexpr ", "explicit "),
    ("constexpr BinExpr (", "BinExpr ("),
]


# Preamble comment placed at the top of the namespace body.  Nothing here is
# a whole-bundle or conformance claim: it documents the bounded extraction.
PREAMBLE = r"""
// ==========================================================================
// Reviewed C++17 extraction of the Firestone LibDSL CRTP feature mixins.
//
// Included features: DSL<Derived, Features...> CRTP base; FixedString;
// Pipeline; Operators; PatternMatch (value-based match/when/otherwise plus the
// static `pattern` regex matcher); AST (ASTNode / leaf / node / dump); Rewrite
// (rule / rewrite_set / fixpoint apply); ExprTemplates (BinExpr / UnaryExpr /
// lazy fused eval); CustomLiterals (lit / literal_set / parse_literal).
//
// Public API change vs upstream C++20: string tags are std::string_view
// function arguments, not NTTPs.  E.g. upstream leaf<"num">(1) is here
// leaf("num", 1); node<"add">(...) -> node("add", ...); lit<"_km">(fn) ->
// lit("_km", fn).  `pattern::matches(pat, input)` replaces pattern<"...">.
// Value-based when<Key>(...) dispatch is unchanged; the type/string-based
// pattern when<> overload is omitted.
//
// OMITTED for C++20 incompatibility (documented, not shipped as broken code):
//   * EnumReflection / magic_enum, SExpressions, EqualitySaturation,
//     Serialization, Visitors, StaticRegularExpressions, Preprocessing,
//     ContextFreeGrammar, Graphs/Terms, TermRewriting, Terminfo, OptParser/
//     REPL, LanguageSynthesizer, Memoization, Lazy/Monadic/Result/Parser/
//     TaskPipeline helpers -- all outside the self-contained mixin ranges and
//     many require concepts, std::ranges, std::span, std::stop_token, POSIX or
//     Lua.  Only the enumerated feature ranges are extracted.
//   * String/pattern class-type NTTPs (leaf</node</rule</lit</pattern<> tags)
//     and the type-based when<pattern<...>> overload: class-type NTTPs and
//     trailing requires-clauses do not exist in C++17.  Reviewed front-ends
//     above substitute std::string_view tags; see the substitution comments.
//   * `value`/`name`/`suffix` static constexpr string members that were bound
//     to those NTTPs: dropped (unused by the retained algorithms).
//
// All free functions are function templates (inherently ODR-safe / inline),
// there is no global mutable state, and behavior is deterministic.
// ==========================================================================
"""


def generate(root):
    # Pinned digests are the *current* LibDSL.hpp / LICENSE SHA256 values and
    # are identical to those pinned by extract_frontend.py.  Abort on drift.
    source = reviewed(root / "firestone/libdsl/LibDSL.hpp",
                      "8b0bb81a67496a80c811e5306c97e04bbfdd72fbfdc5005f3f551b6673f963e8")
    license_text = reviewed(root / "LICENSE",
                            "b6b3e1c6797e1952a82ab917ed111bcb5f1e51e36bd1eeb1ca8f35780dcaf972")
    lines = source.split("\n")

    def take(first, last):
        return "\n".join(lines[first - 1:last]) + "\n"

    # Each take() names one reviewed, self-contained source range.  Ranges
    # replaced by injected C++17 front-ends are skipped and noted. Comments
    # inside the emitted snippets retain the original review's line numbers.
    profile = (
        PREAMBLE
        + SHIM
        + take(5967, 5977)   # FixedString helper
        + take(5983, 5995)   # feature forward declarations
        + take(6014, 6028)   # DSL<Derived, Features...> CRTP base
        + take(6049, 6085)   # Predicate (composable &, |, !)
        + take(6093, 6098)   # predicate() factory
        + take(6113, 6117)   # PipeStage
        + take(6126, 6131)   # pipe() factory
        + take(6134, 6139)   # operator| (value | stage)
        + take(6158, 6174)   # Feature: Pipeline
        + take(6192, 6207)   # Feature: Operators
        + take(6224, 6348)   # pattern static regex matcher (adapted)
        + take(6362, 6407)   # WhenClause (value-based dispatch, adapted)
        + take(6409, 6423)   # when<Key>() factory
        # 6425-6432 OMITTED: type-based when<pattern<...>> (C++20 NTTP/requires).
        + take(6434, 6457)   # OtherwiseClause
        + take(6459, 6467)   # otherwise() factory
        + take(6469, 6555)   # MatchTable (dispatch table)
        + take(6557, 6576)   # deduction guide + match() factory
        + take(6596, 6603)   # Feature: PatternMatch (presence marker)
        + take(6605, 6742)   # ASTNode value type (leaf/node/dump/child)
        # 6744-6800 REPLACED by LEAF_NODE (NTTP tags -> function args).
        # 6802-6841 REPLACED by AST_MIXIN.
        + LEAF_NODE
        + AST_MIXIN
        # 6843-6900 REPLACED by REWRITE_RULE.
        + REWRITE_RULE
        + take(6902, 6983)   # RewriteSet (bottom-up fixpoint apply)
        + take(6985, 6997)   # rewrite_set() factory
        # 6999-7034 REPLACED by REWRITE_MIXIN.
        + REWRITE_MIXIN
        + take(7036, 7045)   # ExprTemplates section + ExprTerminal tag
        + take(7047, 7095)   # BinExpr (lazy fused eval, adapted)
        + take(7097, 7125)   # UnaryExpr (adapted)
        + take(7127, 7192)   # Feature: ExprTemplates (friend operators)
        + take(7194, 7264)   # BinExpr/UnaryExpr left-side operators
        # 7266-7298 REPLACED by LITERAL_ENTRY (section header included).
        + LITERAL_ENTRY
        + take(7300, 7364)   # LiteralSet (runtime suffix parse)
        + take(7366, 7380)   # literal_set() factory
        # 7382-7416 REPLACED by CUSTOM_LITERALS_MIXIN.
        + CUSTOM_LITERALS_MIXIN
    )

    for old, new in SUBSTITUTIONS:
        assert old in profile, old
        profile = profile.replace(old, new)

    includes = ("algorithm cstddef functional optional sstream stdexcept string "
                "string_view tuple type_traits utility variant vector")
    header = (
        "// Generated by amalgam8/extract_libdsl.py from firestone/libdsl/LibDSL.hpp.\n"
        "/*\n" + license_text + "*/\n#pragma once\n"
        + "".join(f"#include <{h}>\n" for h in includes.split())
        + "\nnamespace smtlib2::detail::firestone_dsl {\n"
        + profile
        + "\n} // namespace smtlib2::detail::firestone_dsl\n"
    )
    return header


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    args.output.write_bytes(generate(args.root).encode("utf-8"))
