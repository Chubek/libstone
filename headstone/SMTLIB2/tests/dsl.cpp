// Standalone tests for the SMTLIB2 DSL building block (smtlib2/dsl.hpp),
// which uses the reviewed C++17 LibDSL mixin extraction. Includes only
// dsl.hpp (-> generated_libdsl.hpp) and the C++17 stdlib. No Session wiring.
#include "smtlib2/dsl.hpp"

#include <cassert>
#include <cmath>
#include <string>

using namespace smtlib2::dsl;

static void constructors_and_rendering() {
    assert(boolean(true).dump() == "(bool true)");
    assert(symbol("x").dump() == "(sym x)");
    assert(numeral(42).dump() == "(num 42)");
    auto t = application("and", symbol("a"), boolean(false));
    assert(t.dump() == "(and (sym a) (bool false))");
    assert(to_smtlib_text(t) == "(and a false)");
    assert(to_smtlib_text(boolean(true)) == "true");
    assert(is_bool_constant(boolean(false)));
    assert(!bool_value(boolean(false)));
    assert(bool_value(boolean(true)));
    // Vector-form application (variadic node with many children).
    std::vector<Term> args{symbol("a"), symbol("b"), symbol("c")};
    auto many = application("or", std::move(args));
    assert(many.size() == 3);
    assert(to_smtlib_text(many) == "(or a b c)");
}

static void canonicalization() {
    // Double-negation elimination to a fixpoint.
    auto x = symbol("x");
    auto nn = application("not", application("not", x));
    assert(canonicalize(nn).dump() == "(sym x)");
    auto nnnn = application("not", application("not", application("not", application("not", x))));
    assert(canonicalize(nnnn).dump() == "(sym x)");

    // not of a Boolean constant.
    assert(canonicalize(application("not", boolean(true))).dump() == "(bool false)");
    assert(canonicalize(application("not", boolean(false))).dump() == "(bool true)");

    // Absorbing element: (and ... false ...) -> false ; (or ... true ...) -> true.
    assert(canonicalize(application("and", x, boolean(false), symbol("y"))).dump() == "(bool false)");
    assert(canonicalize(application("or", x, boolean(true))).dump() == "(bool true)");

    // Identity folding: drop true from `and`, false from `or`; collapse to
    // the single remaining child.
    assert(canonicalize(application("and", boolean(true), x)).dump() == "(sym x)");
    assert(canonicalize(application("or", boolean(false), x)).dump() == "(sym x)");
    assert(canonicalize(application("and", boolean(true), x, symbol("y"))).tag() == "and");
    assert(canonicalize(application("and", boolean(true), x, symbol("y"))).size() == 2);
    // All-identity folds to the identity constant.
    assert(canonicalize(application("and", boolean(true), boolean(true))).dump() == "(bool true)");
    assert(canonicalize(application("or", boolean(false), boolean(false))).dump() == "(bool false)");

    // A non-Boolean / unrelated application is left structurally intact.
    auto eq = application("=", x, symbol("y"));
    assert(canonicalize(eq).dump() == eq.dump());

    // Combined: (and true (not (not x)) (not false)) -> (and x true) -> x
    auto combo = application("and", boolean(true),
                             application("not", application("not", x)),
                             application("not", boolean(false)));
    // (not false) -> true, so both identity children drop, leaving x.
    assert(canonicalize(combo).dump() == "(sym x)");
}

static void operators_and_patterns() {
    auto cmp = is_compound_bool();
    auto leaf = is_bool_leaf();
    auto either = is_simplifiable();
    assert(cmp(application("and", symbol("a"), symbol("b"))));
    assert(!cmp(symbol("a")));
    assert(leaf(boolean(true)));
    assert(!leaf(numeral(3)));
    assert(either(boolean(true)));           // bool leaf
    assert(either(application("not", symbol("a")))); // compound
    assert(!either(symbol("a")));            // plain symbol: neither
    // & composition directly.
    auto both = cmp & leaf;
    assert(!both(boolean(true)));            // not compound
    assert(!both(application("not", symbol("a")))); // not a bool leaf

    assert(kind_of(boolean(true)) == TermKind::constant);
    assert(kind_of(symbol("x")) == TermKind::symbol);
    assert(kind_of(numeral(7)) == TermKind::number);
    assert(kind_of(application("and", symbol("a"))) == TermKind::application);
    assert(describe(boolean(false)) == "Boolean constant");
    assert(describe(symbol("x")) == "symbol");
    assert(describe(numeral(1)) == "numeral");
    assert(describe(application("not", symbol("x"))) == "application");
}

static void custom_literals_and_expr_templates() {
    // Width suffixes (CustomLiterals).
    assert(std::fabs(parse_width("32_b") - 32.0L) < 1e-9L);
    assert(std::fabs(parse_width("4_B") - 32.0L) < 1e-9L);
    bool threw = false;
    try { (void)parse_width("8_bogus"); } catch (const std::runtime_error &) { threw = true; }
    assert(threw);

    // Fused lazy expression (ExprTemplates): a + b*c.
    assert(weighted_cost(3.0L, 4.0L, 5.0L) == 23.0L);
    Cost a{3.0L}, b{4.0L}, c{5.0L};
    assert(std::fabs(((a + b) / c).eval() - 1.4L) < 1e-9L);
    assert((-a).eval() == -3.0L);
}

int main() {
    constructors_and_rendering();
    canonicalization();
    operators_and_patterns();
    custom_literals_and_expr_templates();
    return 0;
}
