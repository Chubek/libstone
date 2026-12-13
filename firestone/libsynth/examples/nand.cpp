#include "HoleTypes.hpp"
#include <charconv>
#include <functional>
#include <iostream>
#include <string>
#include <string_view>

using namespace libstone::firestone::synth;

struct Expr
{
  unsigned table;
  std::string text;
  std::vector<Expr> children;
};

int main (int argc, char **argv)
{
  const std::string_view input = argc == 2 ? argv[1] : "";
  unsigned target = 0;
  auto parsed = std::from_chars (input.data (), input.data () + input.size (),
                                  target);
  if (parsed.ec != std::errc{} || parsed.ptr != input.data () + input.size ()
      || target > 15)
    {
      std::cerr << "usage: nand TABLE (decimal 0 through 15)\n";
      return 2;
    }
  enum class Sort { Boolean };
  auto type = [] (const Expr &) { return Sort::Boolean; };
  grammar::Grammar<Expr, Sort, decltype (type), std::equal_to<Sort>> g (
      type, {}, 1);
  const auto bit = g.add_hole (Sort::Boolean);
  using Children = std::optional<std::vector<Expr>>;
  auto variable = [&] (std::string name, unsigned table)
    {
      g.add_production (bit, {},
          [=] (const Expr &e) -> Children
            {
              if (e.text != name || e.table != table || !e.children.empty ())
                return std::nullopt;
              return e.children;
            },
          [=] (std::span<const Expr>) { return Expr{table, name, {}}; });
    };
  variable ("x", 12);
  variable ("y", 10);
  auto nand = [] (std::span<const Expr> args)
    {
      const auto &a = args[0];
      const auto &b = args[1];
      return Expr{15u ^ (a.table & b.table),
                  "nand(" + a.text + ", " + b.text + ")", {a, b}};
    };
  g.add_production (bit, {bit, bit},
      [nand] (const Expr &e) -> Children
        {
          if (e.children.size () != 2)
            return std::nullopt;
          const auto built = nand (e.children);
          if (built.table != e.table || built.text != e.text)
            return std::nullopt;
          return e.children;
        }, nand);

  const auto result = grammar::synthesize (
      g, bit, [target] (const Expr &e) { return e.table == target; },
      [] (const Expr &) { return 1u; }, Budget::bounded (258, 258, 1, 1024, 0),
      [] (const Expr &e) { return e.table; },
      [] (const Expr &a, const Expr &b) { return a.table == b.table; }, 16);
  if (!result.candidate)
    {
      std::cerr << result.diagnostic << '\n';
      return 1;
    }
  std::cout << result.candidate->text << '\n';
}
