#include "SDK/Plugin.hpp"
#include "SDK/NativeLoader.hpp"
#include <iostream>
#include <cstdlib>
using namespace Henpeck::sdk;
#define CHECK(x) do { if (!(x)) { std::cerr << __LINE__ << ": " << #x << "\n"; std::exit(1); } } while (0)

static int copy_candidate(void* data, const henpeck_plugin_request_v1* r, henpeck_plugin_emit_v1 emit, void* sink) {
    if (r->abi_version != HENPECK_PLUGIN_ABI || r->role != HENPECK_PLUGIN_PROVER) return HENPECK_PLUGIN_ERROR;
    const auto& text = *static_cast<const std::string*>(data);
    return emit(sink, text.data(), text.size());
}
static int double_emit(void*, const henpeck_plugin_request_v1*, henpeck_plugin_emit_v1 emit, void* sink) {
    emit(sink, "x", 1); emit(sink, "y", 1); return HENPECK_PLUGIN_OK;
}
static int over_emit(void*, const henpeck_plugin_request_v1* r, henpeck_plugin_emit_v1 emit, void* sink) {
    return emit(sink, "x", r->max_output_bytes + 1);
}
int main(int argc, char** argv) {
    fp::Theory theory;
    auto p = fp::Term::free("p", fp::Type::boolean());
    fp::Judgment goal{{}, fp::implies(p, p)}, other{{}, fp::Term::truth(true)}, false_goal{{}, fp::Term::truth(false)};
    CHECK(read_goal(goal_key(goal)) == goal);
    Registry r;
    r.add("native.auto", HENPECK_PLUGIN_PROVER, [](const Request& req) { return tactic_candidate(req, "auto"); });
    auto checked = r.prove("native.auto", theory, goal);
    CHECK(checked && checked.certificate);
    CHECK(checked.check.theorem->judgment() == goal);
    CHECK(!r.prove("native.auto", theory, false_goal));
    auto artifact = fp::serialize(*checked.certificate);
    r.add_native({HENPECK_PLUGIN_ABI, sizeof(henpeck_plugin_v1), HENPECK_PLUGIN_PROVER, "native.copy", &artifact, copy_candidate});
    CHECK(r.prove("native.copy", theory, goal));
    CHECK(!r.prove("native.copy", theory, other)); // valid proof of wrong goal
    CHECK(!r.prove("native.copy", theory.with_constant("other", fp::Type::boolean()), goal)); // wrong theory
    r.add_native({HENPECK_PLUGIN_ABI, sizeof(henpeck_plugin_v1), HENPECK_PLUGIN_PROVER, "native.double", nullptr, double_emit});
    CHECK(!r.prove("native.double", theory, goal));
    r.add_native({HENPECK_PLUGIN_ABI, sizeof(henpeck_plugin_v1), HENPECK_PLUGIN_PROVER, "native.over", nullptr, over_emit});
    CHECK(r.prove("native.over", theory, goal).check.diagnostic.status == fp::Status::ResourceLimit);
    r.add("native.forged", HENPECK_PLUGIN_PROVER, [](const Request&) -> std::optional<std::string> { return "CHECKED"; });
    CHECK(!r.prove("native.forged", theory, goal));
    CHECK(!r.prove("unknown", theory, goal));
    r.add("filter", HENPECK_PLUGIN_FILTER, [](const Request& req) -> std::optional<std::string> {
        CHECK(req.role == Role::Filter && !req.theory && !req.policy.allow_classical);
        return "arbitrary text";
    });
    Presentation presentation{*checked.check.theorem, "initial"};
    auto filtered = r.filter("filter", presentation);
    CHECK(filtered && filtered.presentation->text == "arbitrary text");
    CHECK(filtered.presentation->theorem.judgment() == goal);
    CHECK(!r.prove("filter", theory, goal));
    CHECK(!r.filter("native.auto", presentation));
    auto axiomatic = theory.with_axiom("bad", fp::Term::truth(false));
    r.add("axiom", HENPECK_PLUGIN_PROVER, [](const Request& req) -> std::optional<std::string> {
        auto c = fp::certificate(*req.theory, {{fp::Rule::Axiom, {}, {}, "bad"}}, 0, req.goal);
        return fp::serialize(c);
    });
    CHECK(!r.prove("axiom", axiomatic, false_goal));
    fp::Policy policy; policy.allowed_axioms.insert("bad");
    auto proved = r.prove("axiom", axiomatic, false_goal, policy);
    CHECK(proved && proved.check.theorem->status() == fp::Status::AxiomDependent);
    auto filtered_axiom = r.filter("filter", {*proved.check.theorem, "axiom"});
    CHECK(filtered_axiom && filtered_axiom.presentation->theorem.dependencies().count("bad") == 1);
    CHECK(filtered_axiom.diagnostic.status == fp::Status::AxiomDependent);
    bool threw = false;
    try { r.add_native({0, sizeof(henpeck_plugin_v1), HENPECK_PLUGIN_FILTER, "abi", nullptr, double_emit}); }
    catch (const fp::Error&) { threw = true; }
    CHECK(threw);
#if defined(__unix__) || defined(__APPLE__)
    if (argc == 2) {
        load_native(r, argv[1]);
        auto result = r.filter("native.echo", {*checked.check.theorem, std::string("a\0b", 3)});
        CHECK(result && result.presentation->text == std::string("a\0b", 3));
        CHECK(result.presentation->theorem.judgment() == goal);
        CHECK(r.remove("native.echo"));
        CHECK(!r.filter("native.echo", presentation));
    }
#else
    (void)argc; (void)argv;
#endif
    std::cout << "extension SDK checked native candidate, policy, filter and C ABI tests\n";
}
