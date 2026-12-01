// Self-contained smoke/assert test for the reviewed C++17 LibDSL mixin
// extraction (smtlib2/generated_libdsl.hpp).  Build with -std=c++17.
#include <smtlib2/generated_libdsl.hpp>

#include <cassert>
#include <cmath>
#include <string>
#include <string_view>

namespace fd = smtlib2::detail::firestone_dsl;

// A CRTP DSL composed of several feature mixins.  It provides the static
// members required by Rewrite (rules) and CustomLiterals (literals).
struct MyDSL
    : fd::DSL<MyDSL, fd::Pipeline, fd::Operators, fd::PatternMatch, fd::AST,
              fd::Rewrite, fd::CustomLiterals>
{
  static const inline auto rules = fd::rewrite_set (fd::rule (
      // Eliminate double negation: (not (not x)) -> x
      [] (const fd::ASTNode &n) {
        return n.tag () == "not" && n.size () >= 1
               && n.child (0).tag () == "not";
      },
      [] (const fd::ASTNode &n) { return n.child (0).child (0); }));

  static const inline auto literals = fd::literal_set (
      fd::lit ("_km", [] (long double v) { return v * 1000.0L; }),
      fd::lit ("_m", [] (long double v) { return v; }),
      fd::lit ("_cm", [] (long double v) { return v / 100.0L; }));
};

// A separate DSL that exercises the ExprTemplates expression-template tree.
struct Scalar : fd::DSL<Scalar, fd::ExprTemplates>
{
  double val;
  explicit Scalar (double v) : val (v) {}
  double expr_value () const { return val; }
};

enum class Color { Red = 1, Green = 2, Blue = 3 };

int
main ()
{
  // ---- FixedString helper (C++17 value-type compile-time string) ----------
  constexpr fd::FixedString fs{ "num" };
  static_assert (fs.view () == std::string_view ("num"), "FixedString view");
  static_assert (fs.view ().size () == 3, "FixedString size");
  constexpr fd::FixedString fs2{ "num" };
  static_assert (fs == fs2, "FixedString operator==");

  // ---- Pipeline: operator| chaining --------------------------------------
  {
    auto r = MyDSL::wrap (10)
             | fd::pipe ([] (int x) { return x * 2; })
             | fd::pipe ([] (int x) { return x + 1; });
    static_assert (std::is_same_v<decltype (r), int>, "pipeline yields int");
    assert (r == 21);
    // Single stage and a non-int value.
    auto s = 5 | fd::pipe ([] (int x) { return x * 3; });
    assert (s == 15);
    auto t = std::string ("ab")
             | fd::pipe ([] (std::string x) { return x + "cd"; });
    assert (t == "abcd");
  }

  // ---- Operators: composable predicates (&, |, !) ------------------------
  {
    auto positive = fd::predicate ([] (int x) { return x > 0; });
    auto even = fd::predicate ([] (int x) { return x % 2 == 0; });
    auto both = positive & even;
    auto either = positive | even;
    auto neg = !positive;
    assert (both (4));
    assert (!both (3));
    assert (!both (-2));
    assert (either (-3) == false); // -3: not positive, not even
    assert (either (-4) == true);  // -4: even
    assert (neg (-1));
    assert (!neg (1));
    // Named factory exposed by the Operators mixin.
    auto lt100 = MyDSL::make_pred ([] (int x) { return x < 100; });
    auto in_range = MyDSL::make_pred ([] (int x) { return x > 0; }) & lt100;
    assert (in_range (42));
    assert (!in_range (200));
  }

  // ---- PatternMatch: value-based match/when/otherwise --------------------
  {
    auto table = fd::match (
        fd::when<1> ([] (auto) { return "one"; }),
        fd::when<2> ([] (auto) { return "two"; }),
        fd::otherwise ([] (auto) { return "other"; }));
    assert (std::string (table (1)) == "one");
    assert (std::string (table (2)) == "two");
    assert (std::string (table (99)) == "other");

    // Enum key dispatch (C++17 auto NTTP).
    auto color_name = fd::match (
        fd::when<Color::Red> ([] (auto) { return "red"; }),
        fd::when<Color::Green> ([] (auto) { return "green"; }),
        fd::otherwise ([] (auto) { return "unknown"; }));
    assert (std::string (color_name (Color::Red)) == "red");
    assert (std::string (color_name (Color::Green)) == "green");
    assert (std::string (color_name (Color::Blue)) == "unknown");

    // Dispatch with an extra argument and a non-void common result.
    auto add = fd::match (
        fd::when<10> ([] (auto, int y) { return y + 10; }),
        fd::otherwise ([] (auto, int y) { return y; }));
    assert (add (10, 5) == 15);
    assert (add (3, 5) == 5);

    // void-returning handlers.
    int sink = 0;
    auto void_table = fd::match (
        fd::when<7> ([&sink] (auto) { sink = 7; }),
        fd::otherwise ([&sink] (auto) { sink = -1; }));
    void_table (7);
    assert (sink == 7);
    void_table (8);
    assert (sink == -1);
  }

  // ---- pattern: static regex-style matcher -------------------------------
  {
    assert (fd::pattern::matches ("[0-9]+", "12345"));
    assert (!fd::pattern::matches ("[0-9]+", "12a"));
    assert (!fd::pattern::matches ("[0-9]+", ""));
    assert (fd::pattern::matches ("a.c", "abc"));
    assert (fd::pattern::matches ("ab*", "abbb"));
    assert (fd::pattern::matches ("ab*", "a"));
    assert (!fd::pattern::matches ("ab*", "b"));
    assert (fd::pattern::matches ("[a-c]+", "abcba"));
    assert (!fd::pattern::matches ("[a-c]+", "abcd"));
  }

  // ---- AST: leaf / node / dump / accessors -------------------------------
  {
    auto expr = fd::node ("add", fd::leaf ("num", 1), fd::leaf ("num", 2));
    assert (expr.dump () == "(add (num 1) (num 2))");
    assert (expr.tag () == "add");
    assert (!expr.is_leaf ());
    assert (expr.size () == 2);
    assert (expr.child (0).tag () == "num");
    assert (expr.child (0).value () == "1");
    assert (expr.child (0).is_leaf ());
    assert (expr.children ().size () == 2);

    // String leaf, streaming leaf (via FixedString tag), equality.
    auto l1 = fd::leaf ("var", "x");
    auto l2 = fd::leaf (fs.view (), 7);
    assert (l1.dump () == "(var x)");
    assert (l2.dump () == "(num 7)");
    assert (l1 == fd::leaf ("var", std::string_view ("x")));
    assert (!(l1 == l2));

    // make_leaf / make_node convenience methods (AST mixin).
    auto made = MyDSL::make_node (
        "root", MyDSL::make_leaf ("val", 42), MyDSL::make_leaf ("val", 7));
    assert (made.dump () == "(root (val 42) (val 7))");
  }

  // ---- Rewrite: a rule applied to a fixpoint -----------------------------
  {
    auto tree = fd::node ("not", fd::node ("not", fd::leaf ("var", "x")));
    assert (tree.dump () == "(not (not (var x)))");

    auto via_rules = MyDSL::rules.apply (tree);
    assert (via_rules.dump () == "(var x)");

    auto via_mixin = MyDSL{}.rewrite (tree);
    assert (via_mixin.dump () == "(var x)");

    // A tree that does not match the rule is unchanged.
    auto other = fd::node ("and", fd::leaf ("num", 1), fd::leaf ("num", 2));
    assert (MyDSL::rules.apply (other).dump () == other.dump ());
  }

  // ---- CustomLiterals: suffix registration / parse -----------------------
  {
    assert (std::fabs (MyDSL::parse_literal ("3.5_km") - 3500.0L) < 1e-9L);
    assert (std::fabs (MyDSL::parse_literal ("2_m") - 2.0L) < 1e-9L);
    assert (std::fabs (MyDSL::parse_literal ("50_cm") - 0.5L) < 1e-9L);
    bool threw = false;
    try
      {
        (void)MyDSL::parse_literal ("9_bogus");
      }
    catch (const std::runtime_error &)
      {
        threw = true;
      }
    assert (threw);
  }

  // ---- ExprTemplates: lazy expression tree with fused eval ---------------
  {
    Scalar a{ 3.0 }, b{ 4.0 }, c{ 5.0 };
    auto expr = a + b * c; // lazy; no computation yet
    double r = expr.eval ();
    assert (r == 23.0); // 3 + 4*5

    auto div = (a + b) / c;
    assert (std::fabs (div.eval () - 1.4) < 1e-9);

    auto neg = -a;
    assert (neg.eval () == -3.0);

    auto compound = -(a + b * c) + a;
    assert (compound.eval () == -20.0); // -(3+20)+3
  }

  return 0;
}
