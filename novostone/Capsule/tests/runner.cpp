#include <capsule/capsule.hpp>

#include <cstdlib>
#include <iostream>
#include <latch>
#include <thread>

namespace {
using namespace capsule;

#define CHECK(condition) do { \
    if (!(condition)) throw Error("check failed: " #condition " at line " + std::to_string(__LINE__)); \
} while (false)

struct TestDirectory {
    std::filesystem::path path;
    TestDirectory() {
        char name[] = "/tmp/capsule-runner-test-XXXXXX";
        const auto created = ::mkdtemp(name);
        if (!created) throw Error("cannot create runner test directory");
        path = created;
    }
    ~TestDirectory() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};

Recipe make_recipe(Store& store) {
    Recipe recipe;
    recipe.revision = 1;
    recipe.reproducibility = Reproducibility::Semantic;
    recipe.source = store.put("source");
    recipe.ir = store.put("prior");
    recipe.target = store.put("target");
    recipe.toolchain = store.put("toolchain");
    recipe.semantics = store.put("semantics");
    recipe.inputs["assumption"] = {Category::Assumption, store.put("assumption"), 0, {}};
    Stage stage;
    stage.pass = {"pass", "1", store.put("pass")};
    stage.validator = {"validator", "1", store.put("validator")};
    stage.guard_checker = Component{"guard", "1", store.put("guard")};
    stage.guard = "assumption";
    stage.reads = {"assumption"};
    recipe.stages.push_back(std::move(stage));
    return recipe;
}

void check_replay(Store& store, Recipe recipe) {
    enum class Mode { Valid, BrokenGuard, OversizedScope, FailedBudget, Bounded };
    auto mode = Mode::Valid;
    int validator_calls = 0;
    Registry registry(recipe.toolchain);
    const auto& stage = recipe.stages.front();
    registry.add_guard(*stage.guard_checker, [&](Context& context, std::string_view assumption) {
        CHECK(assumption == "assumption");
        if (mode == Mode::BrokenGuard) {
            try {
                (void)context.input("undeclared");
            } catch (const Error&) {
                CHECK(!context.healthy());
            }
        }
        return true;
    });
    registry.add_pass(stage.pass, [](Context&, std::string_view) { return "local"; });
    registry.add_validator(stage.validator, [&](Context& context, std::string_view before,
                                               std::string_view candidate) -> Validation {
        ++validator_calls;
        if (before == "prior" && candidate == "local")
            return {Verdict::Proven, "capture scope", 1, "capture evidence"};
        if (before != "local" || candidate != "imported")
            return {Verdict::Refuted, "unexpected comparison direction", 1, "wrong operands"};

        if (mode == Mode::OversizedScope)
            return {Verdict::Proven, std::string(65537, 'x'), 2, "oversized scope"};
        if (mode == Mode::FailedBudget) {
            try {
                context.account(max_blob);
            } catch (const Error&) {
                CHECK(!context.healthy());
            }
        }
        const auto verdict = mode == Mode::Bounded ? Verdict::Bounded : Verdict::Proven;
        return {verdict, "comparison scope", 2, "comparison evidence"};
    });

    auto original = run(store, registry, recipe).manifest;
    CHECK(original.steps.front().decision == Decision::Accepted);
    const auto exact = replay(store, registry, save(store, original));
    CHECK(exact.matched && exact.exact);

    original.output = store.put("imported");
    auto& step = original.steps.front();
    step.candidate = step.selected = original.output;
    step.evidence.artifact = store.put("claimed evidence");
    const auto imported = save(store, original);
    const auto compared = replay(store, registry, imported);
    CHECK(compared.matched && !compared.exact);
    CHECK(compared.reason.find("comparison scope") != std::string::npos);
    CHECK(compared.reason.find("verdict: proven; checked: 2; evidence: " + hash("comparison evidence"))
          != std::string::npos);
    CHECK(store.get(hash("comparison evidence")) == "comparison evidence");

    mode = Mode::OversizedScope;
    CHECK(!replay(store, registry, imported).matched);
    mode = Mode::FailedBudget;
    CHECK(!replay(store, registry, imported).matched);
    mode = Mode::Bounded;
    const auto bounded = replay(store, registry, imported);
    CHECK(!bounded.matched && bounded.reason.find("verdict: bounded") != std::string::npos);
    original.recipe.allow_bounded = true;
    const auto opted_in = replay(store, registry, save(store, original));
    CHECK(opted_in.matched && !opted_in.exact);
    CHECK(opted_in.reason.find("verdict: bounded") != std::string::npos);

    mode = Mode::BrokenGuard;
    validator_calls = 0;
    const auto failed = replay(store, registry, imported);
    CHECK(!failed.matched);
    CHECK(validator_calls == 0);
    const auto local = load(store, failed.replayed);
    CHECK(local.output == recipe.ir);
    CHECK(local.steps.front().decision == Decision::Error);
    CHECK(local.steps.front().candidate.empty());
}

void check_publication(Store& store, const Recipe& recipe) {
    Registry registry(recipe.toolchain);
    const auto& stage = recipe.stages.front();
    registry.add_guard(*stage.guard_checker, [](Context&, std::string_view) { return false; });
    registry.add_pass(stage.pass, [](Context&, std::string_view) { return "unused"; });
    registry.add_validator(stage.validator, [](Context&, std::string_view, std::string_view) {
        return Validation{};
    });
    const auto first = run(store, registry, recipe).manifest;
    auto other_recipe = recipe;
    ++other_recipe.seed;
    const auto second = run(store, registry, other_recipe).manifest;
    const auto first_id = save(store, first);
    const auto second_id = save(store, second);

    RevisionGate strict(recipe);
    auto malformed = second;
    malformed.steps.clear();
    CHECK(!strict.publish(malformed));
    CHECK(!strict.current());
    CHECK(strict.publish(first));
    CHECK(!strict.publish(second));
    CHECK(strict.current() == first_id);
    strict.advance(2);
    malformed.recipe.source.clear();
    CHECK(!strict.publish(malformed));
    CHECK(!strict.current());

    RevisionGate by_revision(recipe.revision);
    std::latch start(3);
    bool first_won = false, second_won = false;
    std::thread a([&] { start.arrive_and_wait(); first_won = by_revision.publish(first); });
    std::thread b([&] { start.arrive_and_wait(); second_won = by_revision.publish(second); });
    start.arrive_and_wait();
    a.join();
    b.join();
    CHECK(first_won != second_won);
    CHECK(by_revision.current() == (first_won ? first_id : second_id));
    CHECK(by_revision.publish(first_won ? first : second));
    CHECK(!by_revision.publish(first_won ? second : first));
}
}

int main() {
    try {
        const TestDirectory directory;
        Store store(directory.path / "store");
        const auto recipe = make_recipe(store);
        check_replay(store, recipe);
        check_publication(store, recipe);
        std::cout << "Capsule replay and revision regressions passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
