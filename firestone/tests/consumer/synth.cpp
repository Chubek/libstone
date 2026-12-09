#include <LibSynth.hpp>

int main() {
    using namespace libstone::firestone::synth;
    const auto x = Expr::input(0, Sort::Int);
    const Contract identity{{Sort::Int}, Sort::Int, {}, {}};
    return verify_symbolic_refinement(identity, x) == Verification::Valid ? 0 : 1;
}
