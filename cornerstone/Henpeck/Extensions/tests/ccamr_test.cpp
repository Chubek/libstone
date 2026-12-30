#include "Extensions/CCAMR/LHenpeck.hpp"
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
    ccamr_adapter::add_script(r, "lua.prover", HENPECK_PLUGIN_PROVER, R"(
        assert(lhenpeck.role() == 'prover')
        assert(lhenpeck.claim():sub(1,5) == 'HPG1;')
        assert(lhenpeck.theory():sub(1,9) == 'Firestone')
        return lhenpeck.prove('auto')
    )");
    auto result = r.prove("lua.prover", t, goal);
    if (!result) std::cerr << result.check.diagnostic.message << '\n';
    CHECK(result && result.check.theorem->judgment() == goal);
    CHECK(fp::run_tactic(Henpeck::proofgen::extension_verifier(registry, "lua.prover"), t, goal));
    ccamr_adapter::add_script(r, "lua.filter", HENPECK_PLUGIN_FILTER, "return lhenpeck.presentation():upper()");
    auto filtered = r.filter("lua.filter", {*result.check.theorem, "test"});
    CHECK(filtered && filtered.presentation->text == "TEST" && filtered.presentation->theorem.judgment() == goal);
    ccamr_adapter::add_script(r, "lua.forger", HENPECK_PLUGIN_PROVER, "return true");
    CHECK(!r.prove("lua.forger", t, goal));
    ccamr_adapter::add_script(r, "lua.none", HENPECK_PLUGIN_PROVER, "return nil");
    CHECK(r.prove("lua.none", t, goal).check.diagnostic.status == fp::Status::Unknown);
    ccamr_adapter::add_script(r, "lua.table", HENPECK_PLUGIN_PROVER, "return {}");
    CHECK(r.prove("lua.table", t, goal).check.diagnostic.status == fp::Status::Error);
    ccamr_adapter::add_script(r, "lua.bad-filter", HENPECK_PLUGIN_FILTER, "return lhenpeck.prove('auto')");
    CHECK(!r.filter("lua.bad-filter", {*result.check.theorem, "test"}));
    ccamr_adapter::Options bounded; bounded.max_tactic_calls = 1;
    ccamr_adapter::add_script(r, "lua.calls", HENPECK_PLUGIN_PROVER, "local p=lhenpeck.prove('auto'); return lhenpeck.prove('auto')", bounded);
    CHECK(r.prove("lua.calls", t, goal).check.diagnostic.status == fp::Status::ResourceLimit);
    ccamr_adapter::add_script(r, "lua.protected", HENPECK_PLUGIN_PROVER, R"(
        local candidate = lhenpeck.prove('auto')
        pcall(function() lhenpeck.prove('auto') end)
        return candidate
    )", bounded);
    CHECK(r.prove("lua.protected", t, goal).check.diagnostic.status == fp::Status::ResourceLimit);
    ccamr_adapter::Options few_tokens; few_tokens.vm_limits.tokens = 1;
    ccamr_adapter::add_script(r, "lua.tokens", HENPECK_PLUGIN_PROVER, "return nil", few_tokens);
    CHECK(r.prove("lua.tokens", t, goal).check.diagnostic.status == fp::Status::ResourceLimit);
    ccamr_adapter::add_script(r, "lua.denied", HENPECK_PLUGIN_PROVER, "return io.open('/etc/passwd','r')");
    CHECK(!r.prove("lua.denied", t, goal));
    std::cout << "CCAMR executable lhenpeck tests\n";
}
