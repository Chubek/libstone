#include <archcompute/compute.hpp>
#include <atomic>
#include <limits>
#include <set>
#include <stdexcept>

using namespace archcompute;

namespace {
void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template<class F> void rejects(F operation) {
    try { operation(); }
    catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("expected budget rejection");
}

void check_chain(Engine& engine, const Bindings& bindings) {
    const auto program = parse_program(R"(computeir 1
input a u32 8
let b add a a
let c add b b
let d add c c
output d
)");
    Options options;
    options.tile_words = 2;
    options.max_live_bytes = 16 * sizeof(Word);
    rejects([&] { engine.plan(program, options); });
    const auto plan = engine.plan_memory_v2(program, options);
    const auto usage = engine.verify_memory_v2(program, plan, options);
    check(usage.peak_value_bytes == 16 * sizeof(Word), "incorrect chain value peak");
    check(usage.peak_staging_bytes == 0, "elementwise tiles require no engine scratch");
    check(usage.peak_total_bytes == usage.peak_value_bytes, "incorrect chain total peak");
    const auto result = engine.run_memory_v2(program, plan, bindings, options);
    check(result.outputs.at("d").words == Words(8, 24), "incorrect chain result");
    --options.max_live_bytes;
    rejects([&] { engine.verify_memory_v2(program, plan, options); });
}

void check_fanout(Engine& engine, const Bindings& bindings) {
    const auto program = parse_program(R"(computeir 1
input a u32 8
let b add a a
let first sum b
let c mul b b
let last sum c
output a
output first
output last
)");
    Options options;
    options.tile_words = 2;
    options.max_live_bytes = 25 * sizeof(Word);
    const auto plan = engine.plan_memory_v2(program, options);
    const auto usage = engine.verify_memory_v2(program, plan, options);
    check(usage.peak_value_bytes == 25 * sizeof(Word), "fanout or output retention was miscounted");
    check(usage.peak_staging_bytes == 4 * sizeof(Word), "reduction partials outlive their node");
    check(usage.peak_total_bytes == usage.peak_value_bytes, "non-overlapping peaks were added");
    const auto parallel = engine.run_memory_v2(program, plan, bindings, options);
    options.parallel = false;
    const auto serial = engine.run_memory_v2(program, plan, bindings, options);
    for (const auto* result : {&parallel, &serial}) {
        check(result->outputs.at("a").words == bindings.at("a"), "input output was not retained");
        check(result->outputs.at("first").words == Words{48}, "incorrect first reduction");
        check(result->outputs.at("last").words == Words{288}, "incorrect second reduction");
    }
}

void check_unused_values(Engine& engine, Bindings bindings) {
    const auto program = parse_program(R"(computeir 1
input unused u32 8
input a u32 8
let dead add a a
let b add a a
output b
)");
    bindings.emplace("unused", Words(8));
    Options options;
    options.max_live_bytes = 16 * sizeof(Word);
    const auto plan = engine.plan_memory_v2(program, options);
    const auto result = engine.run_memory_v2(program, plan, bindings, options);
    check(result.samples.size() == 2, "an unused operation was skipped");
    check(result.outputs.at("b").words == Words(8, 6), "incorrect result after releasing unused values");
}

void check_staging(Engine& engine, const std::atomic<unsigned>& dispatches) {
    const auto program = parse_program(R"(computeir 1
input a u32 8
let b sum a
output b
)");
    const Bindings bindings{{"a", {std::numeric_limits<Word>::max(), 2, 0, 0, 0, 0, 0, 0}}};
    Options options;
    options.use_profiles = false;
    options.tile_words = 2;
    options.max_live_bytes = 13 * sizeof(Word);
    const auto plan = engine.plan_memory_v2(program, options);
    std::set<std::string> resources;
    for (const auto& tile : plan.tiles) resources.insert(tile.resource);
    check(resources.size() == 2, "expected tiles on both execution domains");
    const auto usage = engine.verify_memory_v2(program, plan, options);
    check(usage.peak_value_bytes == 9 * sizeof(Word), "incorrect reduction value peak");
    check(usage.peak_staging_bytes == 4 * sizeof(Word), "incorrect reduction staging peak");
    check(usage.peak_total_bytes == options.max_live_bytes, "incorrect reduction total peak");
    const auto result = engine.run_memory_v2(program, plan, bindings, options);
    check(result.outputs.at("b").words == Words{1}, "incorrect modular reduction");

    --options.max_live_bytes;
    const auto before = dispatches.load();
    rejects([&] { engine.plan_memory_v2(program, options); });
    rejects([&] { engine.run_memory_v2(program, plan, bindings, options); });
    check(dispatches.load() == before, "dispatched work after rejecting the budget");
    // v1 only budgets graph values and still accepts the same tiles.
    options.max_live_bytes = 9 * sizeof(Word);
    const auto legacy = engine.run(program, plan, bindings, options);
    check(legacy.outputs.at("b").words == Words{1}, "v1 reduction behavior changed");
}
} // namespace

int main() {
    std::atomic<unsigned> dispatches{};
    Engine engine;
    for (const auto* id : {"memory-a", "memory-b"}) {
        auto provider = scalar_cpu();
        provider.resource.id = id;
        provider.resource.domain = id;
        provider.execute = [execute = provider.execute, &dispatches](auto... args) {
            ++dispatches;
            execute(args...);
        };
        engine.add(std::move(provider));
    }
    const Bindings bindings{{"a", Words(8, 3)}};
    check_chain(engine, bindings);
    check_fanout(engine, bindings);
    check_unused_values(engine, bindings);
    check_staging(engine, dispatches);
}
