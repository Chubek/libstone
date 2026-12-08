#include "AttributeGrammar.hpp"
using namespace libstone::firestone::synth;
int main() {
    auto x = Expr::input(2, Sort::Int);
    auto t = Expr::apply(Op::Add, {x, x});
    AttributeGrammar<int, int> equations{
        [](const Expr&, const int& context, std::size_t slot, std::span<const int> left) {
            return slot == 0 ? context + 1 : left[0] + 10;
        },
        [](const Expr& e, const int& context, std::span<const int> children) {
            return e.op() == Op::Input ? context : 100 * children[0] + children[1];
        }};
    if (evaluate_attributes(equations, t, 3) != 414) return 1;
    auto a = structural_attributes(t);
    if (a.nodes != 3 || a.longest_path != 2 || a.max_input_extent != 3 ||
        a.max_absolute_depth != 1) return 2;
    AttributeGrammar<bool, bool> flags{
        [](const Expr&, const bool& parent, std::size_t slot, std::span<const bool> left) {
            return slot == 0 ? parent : !left[0];
        },
        [](const Expr&, const bool& inherited, std::span<const bool> children) {
            return children.empty() ? inherited : children[0] && !children[1];
        }};
    return evaluate_attributes(flags, t, true) && !evaluate_attributes(flags, t, false) ? 0 : 3;
}
