#include <Plugins/ProofGen/Plugin.hpp>
#include <iostream>

namespace pg = Henpeck::proofgen;
namespace dt = Firestone::proof::dtt;

int main() {
    const auto type = dt::pi(dt::nat(), dt::nat());
    const auto source = dt::serialize(dt::lam(dt::nat(), dt::succ(dt::var(0))), type);
    const auto other = dt::serialize(dt::lam(dt::nat(), dt::var(0)), type);
    const pg::ProofGen sdk;
    const auto generated = sdk.extract(source, "prefix");
    const auto wire = pg::serialize_constructive_pipeline(generated);
    auto replayed = pg::load_constructive_pipeline(wire, source, sdk.targets());

    const auto answer = pg::evaluate(replayed.compilation.verified.output,
                                     {pg::numeric_value(pg::Integer(41))});
    if (answer.number != pg::Integer(42) ||
        pg::serialize_constructive_pipeline(replayed) != wire ||
        pg::replay_constructive_pipeline(other, replayed, sdk.targets())) {
        std::cerr << "Installed ProofGen changed the result or lost the pinned source\n";
        return 1;
    }

    replayed.compilation.target.files.at("program.hp").clear();
    if (pg::replay_constructive_pipeline(source, replayed, sdk.targets())) {
        std::cerr << "Installed ProofGen admitted a changed target artifact\n";
        return 1;
    }
}
