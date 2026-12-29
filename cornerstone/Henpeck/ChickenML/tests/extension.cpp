#include "../Extension.hpp"
#include <cassert>
#include <filesystem>
int main(int argc,char** argv){
    assert(argc==5);
    namespace chicken=Henpeck::ChickenML;
    namespace proof=Firestone::proof;
    namespace sdk=Henpeck::sdk;
    chicken::Module m;m.runtime=argv[1];m.parser=argv[2];m.source=argv[3];
    sdk::Registry registry;
    chicken::register_script(registry,"ml",m);
    auto p=proof::Term::free("p",proof::Type::boolean());
    proof::Theory theory;proof::Judgment goal{{},proof::implies(p,p)};
    auto result=registry.prove("ml",theory,goal);assert(result);
    m.source=argv[4];chicken::register_filter(registry,"decorate",m);
    auto view=registry.filter("decorate",{*result.check.theorem,"Original proof"});
    assert(view&&view.presentation->theorem.judgment()==goal&&view.presentation->text=="ChickenML proof report:\nOriginal proof");

    const auto stdlib = std::filesystem::path(argv[4]).parent_path() / "../../Stdlib";
    m.source = (stdlib / "ChickenPresentation.sml").string();
    chicken::register_filter(registry, "markdown", m);
    auto report = registry.filter("markdown", {*result.check.theorem, "⊢ p\n```\n"});
    assert(report && report.presentation->text == "## Proof\n\n``````\n⊢ p\n```\n``````\n");
    assert(report.presentation->theorem.judgment() == goal);
    assert(report.presentation->theorem.theory_identity() == result.check.theorem->theory_identity());
    assert(report.presentation->theorem.dependencies() == result.check.theorem->dependencies());

    const std::string prefix = "CHICKENML-PLAN/1\n";
    chicken::register_plan_producer(registry, "external", [&](const chicken::GoalSnapshot& snap) {
        assert(snap.kind == "imp" && snap.assumptions == 0);
        return prefix + "thenAll\nintro\nassumption\n";
    });
    const auto external = registry.prove("external", theory, goal);
    assert(external && external.check.theorem->judgment() == goal);
    assert(!registry.prove("external", theory, {{},proof::implies(p,proof::Term::truth(false))}));
    chicken::register_plan_producer(registry, "proof-bytes", [&](const chicken::GoalSnapshot&) {
        return proof::serialize(*result.certificate);
    });
    assert(registry.prove("proof-bytes", theory, goal).check.diagnostic.status == proof::Status::Error);
    chicken::register_plan_producer(registry, "oversized", [&](const chicken::GoalSnapshot&) {
        return prefix + std::string(chicken::plan_bytes, 'x');
    });
    assert(registry.prove("oversized", theory, goal).check.diagnostic.status == proof::Status::ResourceLimit);
    chicken::register_plan_producer(registry, "limited", [&](const chicken::GoalSnapshot&) {
        return prefix + "finite\n";
    });
    assert(registry.prove("limited", theory, goal));
    proof::Limits limits;
    limits.assignments = 1;
    assert(registry.prove("limited", theory, goal, {}, limits).check.diagnostic.status == proof::Status::ResourceLimit);
    assert(!registry.prove("limited", theory, goal, {{},false}));
    assert(!registry.prove("decorate", theory, goal));
    assert(!registry.filter("ml", {*result.check.theorem, "Original proof"}));
}
