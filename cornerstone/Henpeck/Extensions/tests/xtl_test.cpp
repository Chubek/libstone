#include "Extensions/Xtl/LHenpeck.hpp"
#include "Extraction/ProofGen/Extensions.hpp"
#include <iostream>
#include <cstdlib>
using namespace Henpeck::sdk;
#define CHECK(x) do { if (!(x)) { std::cerr << __LINE__ << ": " << #x << "\n"; std::exit(1); } } while (0)
int main() {
    fp::Theory t;
    auto p = fp::Term::free("p", fp::Type::boolean());
    fp::Judgment goal{{}, fp::implies(p, p)};
    auto registry = std::make_shared<Registry>();
    auto& r = *registry;
    xtl_adapter::add_trusted_script(r, "xtl.prover", HENPECK_PLUGIN_PROVER, R"(
        if {[henpeck_role] ne "prover"} {error wrong-role}
        set candidate [henpeck_prove auto]
        return $candidate
    )");
    auto checked = r.prove("xtl.prover", t, goal);
    if (!checked) std::cerr << checked.check.diagnostic.message << '\n';
    CHECK(checked && checked.check.theorem->judgment() == goal);
    CHECK(fp::run_tactic(Henpeck::proofgen::extension_verifier(registry, "xtl.prover"), t, goal));
    xtl_adapter::add_trusted_script(r, "xtl.failed", HENPECK_PLUGIN_PROVER,
                                   "return -code error [henpeck_prove auto]");
    CHECK(r.prove("xtl.failed", t, goal).check.diagnostic.status == fp::Status::Error);
    xtl_adapter::add_trusted_script(r, "xtl.filter", HENPECK_PLUGIN_FILTER, "string toupper [henpeck_presentation]");
    auto filtered = r.filter("xtl.filter", {*checked.check.theorem, "test"});
    CHECK(filtered && filtered.presentation->text == "TEST" && filtered.presentation->theorem.judgment() == goal);
    xtl_adapter::add_trusted_script(r, "xtl.bad", HENPECK_PLUGIN_PROVER, "return CHECKED");
    CHECK(!r.prove("xtl.bad", t, goal));
    xtl_adapter::add_trusted_script(r, "xtl.none", HENPECK_PLUGIN_PROVER, "return {}");
    CHECK(r.prove("xtl.none", t, goal).check.diagnostic.status == fp::Status::Unknown);
    xtl_adapter::add_trusted_script(r, "xtl.bad-filter", HENPECK_PLUGIN_FILTER, "henpeck_prove auto");
    CHECK(!r.filter("xtl.bad-filter", {*checked.check.theorem, "test"}));
    xtl_adapter::Options bounded; bounded.max_tactic_calls = 1;
    xtl_adapter::add_trusted_script(r, "xtl.calls", HENPECK_PLUGIN_PROVER, "henpeck_prove auto; henpeck_prove auto", bounded);
    CHECK(r.prove("xtl.calls", t, goal).check.diagnostic.status == fp::Status::ResourceLimit);
    xtl_adapter::add_trusted_script(r, "xtl.caught", HENPECK_PLUGIN_PROVER,
        "set candidate [henpeck_prove auto]; catch {henpeck_prove auto}; return $candidate", bounded);
    CHECK(r.prove("xtl.caught", t, goal).check.diagnostic.status == fp::Status::ResourceLimit);
    std::cout << "Xtl executable Henpeck command tests\n";
}
