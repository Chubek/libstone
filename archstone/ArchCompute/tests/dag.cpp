#include <archcompute/dag.hpp>
#include <libevt/evt.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <iostream>
#include <mutex>
#include <thread>

using namespace archcompute;
using namespace std::chrono_literals;

namespace {
void check(bool okay, const char* message) {
    if (!okay) throw std::runtime_error(message);
}

template<class Error, class Fn> void rejects(Fn fn) {
    try { fn(); }
    catch (const Error&) { return; }
    throw std::runtime_error("expected DAG execution failure");
}

auto loop(unsigned workers = 2, std::size_t capacity = 32) {
    auto options = evt_default_options(EVT_NATIVE);
    options.worker_count = workers;
    options.max_pending = capacity;
    evt_loop* handle{};
    check(evt_loop_new_ex(&options, &handle) == EVT_OK, "could not create native loop");
    return std::unique_ptr<evt_loop, decltype(&evt_loop_free)>(handle, evt_loop_free);
}

Provider simulated(std::string id, Execute fn) {
    auto resource = scalar_cpu().resource;
    resource.id = resource.domain = std::move(id);
    resource.kind = AC_VIRTUAL;
    resource.access = AC_SIMULATED;
    return {std::move(resource), std::move(fn)};
}

void pump(evt_loop* owner, DagJobV3& job) {
    check(evt_run(owner, EVT_RUN_DEFAULT) == EVT_OK, "LibEvt did not drain");
    check(job.completion.wait_for(0s) == std::future_status::ready, "DAG completion was not delivered");
}

void overlap_and_reduction() {
    auto event_loop = loop();
    const auto scalar = scalar_cpu().execute;
    std::mutex mutex;
    std::condition_variable changed;
    bool fast_child_ran = false;
    const auto program = parse_program("computeir 1\ninput a u32 11\nlet slow sub a a\n"
                                       "let fast add a a\nlet child mul fast a\n"
                                       "let together add slow child\nlet total sum together\noutput total\n");
    auto options = Options{};
    options.tile_words = 4;
    options.choose = [](auto node, auto, auto, auto, auto candidates) {
        const auto id = node == 1 ? "slow" : "fast";
        for (std::size_t i = 0; i < candidates.size(); ++i)
            if (candidates[i].resource == id) return i;
        throw std::logic_error("missing test provider");
    };
    auto slow = [&](Type type, Op op, auto a, auto b, auto out) {
        std::unique_lock lock(mutex);
        check(changed.wait_for(lock, 3s, [&] { return fast_child_ran; }), "dependency overlap did not occur");
        scalar(type, op, a, b, out);
    };
    auto fast = [&](Type type, Op op, auto a, auto b, auto out) {
        scalar(type, op, a, b, out);
        if (op == AC_MUL) {
            std::lock_guard lock(mutex);
            fast_child_ran = true;
            changed.notify_all();
        }
    };
    auto job = [&] {
        Engine engine;
        engine.add(simulated("slow", slow));
        engine.add(simulated("fast", fast));
        return engine.submit_dag_v3(event_loop.get(), program, engine.plan(program, options),
                                    {{"a", Words(11, 3)}}, options);
    }(); // job owns its provider snapshot
    pump(event_loop.get(), job);
    auto result = job.completion.get();
    check(result.outputs.at("total").words == Words{198}, "incorrect asynchronous DAG result");
    check(result.samples.size() == 15 && result.samples.back().node == 5, "samples lost canonical tile order");
}

void cancellation_and_failure() {
    auto event_loop = loop();
    Engine engine;
    std::promise<void> started;
    std::promise<void> resume;
    auto start = started.get_future();
    auto gate = resume.get_future();
    std::atomic<int> calls{};
    engine.add(simulated("cancel", [&](Type type, Op op, auto a, auto b, auto out) {
        ++calls;
        started.set_value();
        check(gate.wait_for(3s) == std::future_status::ready, "missing cancellation");
        scalar_cpu().execute(type, op, a, b, out);
    }));
    auto program = parse_program("computeir 1\ninput a u32 5\nlet b add a a\nlet c mul b a\noutput c\n");
    auto plan = engine.plan(program);
    Bindings bindings{{"a", Words(5, 4)}};
    auto cancelled_before = engine.submit_dag_v3(event_loop.get(), program, plan, bindings);
    cancelled_before.cancel();
    pump(event_loop.get(), cancelled_before);
    rejects<DagCancelledV3>([&] { cancelled_before.completion.get(); });
    check(calls == 0, "pre-start cancellation ran a provider");

    auto cancelled_during = engine.submit_dag_v3(event_loop.get(), program, plan, bindings);
    std::jthread canceller([&] {
        if (start.wait_for(3s) == std::future_status::ready) cancelled_during.cancel();
        resume.set_value();
    });
    pump(event_loop.get(), cancelled_during);
    rejects<DagCancelledV3>([&] { cancelled_during.completion.get(); });
    check(calls == 1, "cancellation dispatched a dependent tile");

    Engine faulty;
    calls = 0;
    faulty.add(simulated("fault", [&](Type, Op, auto, auto, auto) {
        ++calls;
        throw std::domain_error("injected provider failure");
    }));
    auto error = faulty.submit_dag_v3(event_loop.get(), program, faulty.plan(program), bindings);
    pump(event_loop.get(), error);
    rejects<std::domain_error>([&] { error.completion.get(); });
    check(calls == 1 && faulty.profiles().empty(), "fault retried or updated profiles");
}

void bounds_and_loop_status() {
    Engine engine;
    engine.add(scalar_cpu());
    auto program = parse_program("computeir 1\ninput a u32 5\nlet b sum a\noutput a\noutput b\n");
    auto event_loop = loop(1);
    Options options;
    options.tile_words = 2;
    options.max_live_bytes = 8 * sizeof(Word);
    const auto plan = engine.plan(program, options);
    Bindings inputs{{"a", Words(5, 17)}};
    rejects<std::invalid_argument>([&] { engine.submit_dag_v3(event_loop.get(), program, plan, inputs, options); });
    options.max_live_bytes += sizeof(Word);
    rejects<std::invalid_argument>([&] { engine.submit_dag_v3(event_loop.get(), program, plan, {}, options); });
    auto job = engine.submit_dag_v3(event_loop.get(), program, plan, inputs, options);
    pump(event_loop.get(), job);
    auto result = job.completion.get();
    check(result.outputs.at("a").words == inputs.at("a") && result.outputs.at("b").words == Words{85},
          "input retention or tiled reduction failed");

    auto virtual_loop = std::unique_ptr<evt_loop, decltype(&evt_loop_free)>(evt_loop_new(EVT_VIRTUAL), evt_loop_free);
    rejects<std::invalid_argument>([&] { engine.submit_dag_v3(virtual_loop.get(), program, plan, inputs, options); });
    auto no_compute = parse_program("computeir 1\ninput a u32 5\noutput a\n");
    auto identity = engine.submit_dag_v3(event_loop.get(), no_compute, {}, inputs, options);
    pump(event_loop.get(), identity);
    check(identity.completion.get().outputs.at("a").words == inputs.at("a"), "input-only DAG failed");
}
}

int main() {
    check(dag_available_v3(), "DAG support unavailable");
    overlap_and_reduction();
    cancellation_and_failure();
    bounds_and_loop_status();
    std::cout << "LibEvt DAG overlap, reduction, failure, cancellation and bounds passed\n";
}
