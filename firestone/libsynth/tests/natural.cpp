#include "LibSynth.hpp"
using namespace libstone::firestone::synth;
int main() {
    constexpr std::string_view spec =
        "# implement successor\r\n"
        "Given Int x.\nReturn Int.\nUse constants 1.\nAllow add.\n"
        "For -4, expect -3.\nFor 2, expect 3.\nFor 5, expect 6.\n";
    auto task = parse_natural_problem(spec);
    if (task.input_names != std::vector<std::string>{"x"} || task.examples.size() != 3) return 1;
    auto result = synthesize_natural(spec, {3,1000,100}, Strategy::TypeDirected);
    if (result.status != SearchStatus::Found || !agrees_all(result.term,task.examples) ||
        !check_derivation(task.grammar,task.root,result.term,
                          extract_derivation(task.grammar,task.root,result.term))) return 2;
    constexpr std::string_view boolean =
        "Given no inputs.\nReturn Bool.\nAllow no operators.\nUse constants true.\nFor no inputs, expect true.";
    if (synthesize_natural(boolean).status != SearchStatus::Found) return 3;
    constexpr std::string_view identity =
        "Given   Int x, Bool y .\nReturn Bool.\nUse no constants.\nAllow no operators.\n"
        "For  3 , true ,\texpect\ttrue .\nFor -1, false,expect false.";
    auto projection = synthesize_natural(identity);
    if (projection.status != SearchStatus::Found || term_text(projection.term) != "b1") return 6;
    try {
        (void)parse_natural_problem("Given Int x.\nReturn Bool.\nFor true, expect true.\n");
    } catch (const NaturalSyntaxError& e) { return e.line() == 3 ? 0 : 4; }
    return 5;
}
