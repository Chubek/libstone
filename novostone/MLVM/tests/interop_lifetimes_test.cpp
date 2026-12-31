#include "../interop/lifetimes.h"
#include "../ir/compiler_detail.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <iostream>
#include <mutex>

namespace {

using namespace mlvm::ilkern::detail;
using Text = std::string_view;
using Node = const mlvm_k_value *;

void check(bool condition, Text message)
{
    if (!condition)
        throw std::runtime_error(std::string(message));
}

void fields(mlvm_k_value *) {}

template<typename... Fields>
void fields(mlvm_k_value *result, Text name, Value value, Fields... rest)
{
    put(result, name, std::move(value));
    fields(result, std::move(rest)...);
}

template<typename... Fields>
Value record(Fields... input)
{
    auto result = object();
    fields(result.get(), std::move(input)...);
    return result;
}

template<typename... Values>
Value list(Values... values)
{
    auto result = array();
    (push(result.get(), std::move(values)), ...);
    return result;
}

Value run(mlvm_interop_context *context, const char *kernel, Text op, Value payload,
          Text expected_code = {})
{
    auto options = record("operation", string(op));
    auto result = owned(mlvm_interop_run(context, kernel, payload.get(), options.get()));
    const auto envelope = get(result.get(), "result");
    const auto status = text(get(envelope, "status"));
    if (expected_code.empty() ? status != "ok" : status != "error") {
        std::string message = std::string(kernel) + "." + std::string(op) + ": unexpected status";
        for (auto item : items(get(envelope, "diagnostics")))
            message += ": " + std::string(text(get(item, "message")));
        throw std::runtime_error(message);
    }
    if (!expected_code.empty()) {
        const auto diagnostics = items(get(envelope, "diagnostics"));
        check(diagnostics.size() == 1 && text(get(diagnostics.front(), "code")) == expected_code,
              "incorrect interop diagnostic");
    }
    return clone(get(envelope, "value"));
}

Value native(Value value, Text expected = {})
{
    const auto status = text(get(value.get(), "status"));
    if (expected.empty() ? status != "ok" : status != "error") {
        std::string message = "unexpected native interop result";
        for (auto entry : items(get(value.get(), "diagnostics")))
            message += ": " + std::string(text(get(entry, "message")));
        throw std::runtime_error(message);
    }
    if (!expected.empty())
        check(text(get(items(get(value.get(), "diagnostics")).front(), "code")) == expected,
              "incorrect native diagnostic");
    return clone(get(value.get(), "value"));
}

constexpr auto async_name = "langsys.interop.async_bridge";
constexpr auto plugin_name = "langsys.interop.plugin_boundary";

Value schedule(mlvm_interop_context *context, Text task, Value input = clone(nullptr))
{
    auto result = run(context, async_name, "schedule_task",
                      record("task", string(task), "input", std::move(input)));
    return clone(get(result.get(), "future"));
}

Value adapt(mlvm_interop_context *context, Node future, long long wait = 5000)
{
    return run(context, async_name, "adapt_future",
               record("future", clone(future), "wait_ms", integer(wait)));
}

int twice(void *, Node input, const mlvm_interop_task_control *, mlvm_k_value **output)
{
    if (!input || input->kind != MLVM_K_INTEGER)
        return 1;
    *output = mlvm_k_integer(input->as.integer * 2);
    return *output ? 0 : 1;
}

int failed(void *, Node, const mlvm_interop_task_control *, mlvm_k_value **output)
{
    auto error = record("code", string("task-failed"), "message", string("expected failure"));
    *output = error.release();
    return 3;
}

int raised(void *, Node, const mlvm_interop_task_control *, mlvm_k_value **)
{
    throw std::runtime_error("host task exception");
}

struct BlockingTask {
    std::mutex mutex;
    std::condition_variable changed;
    bool entered = false, proceed = false;
    std::atomic<int> executions{0};
    std::atomic<bool> observed_cancel{false};
};

int block(void *userdata, Node, const mlvm_interop_task_control *control, mlvm_k_value **output)
{
    auto &task = *static_cast<BlockingTask *>(userdata);
    ++task.executions;
    std::unique_lock lock(task.mutex);
    task.entered = true;
    task.changed.notify_all();
    task.changed.wait(lock, [&] { return task.proceed; });
    task.observed_cancel = mlvm_interop_task_cancelled(control);
    *output = mlvm_k_integer(7);
    return 0;
}

struct Reentrant {
    mlvm_interop_context *context;
    Node future;
    mlvm_interop_lifetime_status destroy_status = MLVM_INTEROP_LIFETIME_OK;
    bool wait_rejected = false;
};

int reenter(void *userdata, Node, const mlvm_interop_task_control *, mlvm_k_value **output)
{
    auto &test = *static_cast<Reentrant *>(userdata);
    test.destroy_status = mlvm_interop_context_destroy(test.context);
    const auto rejected = run(test.context, async_name, "adapt_future",
                              record("future", clone(test.future), "wait_ms", integer(1)), "invalid-input");
    test.wait_rejected = rejected->kind == MLVM_K_OBJECT;
    *output = mlvm_k_integer(9);
    return 0;
}

void async_tests()
{
    check(!mlvm_interop_context_create(0) && !mlvm_interop_context_create(65537), "invalid capacity accepted");
    auto *context = mlvm_interop_context_create(16);
    auto *other = mlvm_interop_context_create(2);
    check(context && other, "interop contexts not created");
    check(mlvm_interop_register_task(context, "twice", twice, nullptr) == MLVM_INTEROP_LIFETIME_OK,
          "host callback registration failed");
    check(mlvm_interop_register_task(context, "twice", twice, nullptr) == MLVM_INTEROP_LIFETIME_DUPLICATE,
          "duplicate task registration accepted");
    check(mlvm_interop_register_task(context, "failed", failed, nullptr) == MLVM_INTEROP_LIFETIME_OK,
          "failing host task registration failed");
    check(mlvm_interop_register_task(context, "raised", raised, nullptr) == MLVM_INTEROP_LIFETIME_OK,
          "throwing host task registration failed");
    run(nullptr, async_name, "schedule_task", record("task", string("twice")), "invalid-input");
    run(context, async_name, "schedule_task", record("task", string("unregistered")), "invalid-input");

    auto promise = owned(mlvm_interop_make_promise(context));
    const auto pending = adapt(context, promise.get(), 0);
    check(!get(pending.get(), "ready")->as.boolean && text(get(pending.get(), "state")) == "pending",
          "fresh promise is not pending");
    run(other, async_name, "adapt_future", record("future", clone(promise.get())), "invalid-input");
    check(mlvm_interop_forget_future(context, promise.get()) == MLVM_INTEROP_LIFETIME_NOT_PENDING,
          "pending future was forgotten");
    const auto value = integer(41);
    check(mlvm_interop_resolve_promise(context, promise.get(), value.get()) == MLVM_INTEROP_LIFETIME_OK &&
          mlvm_interop_resolve_promise(context, promise.get(), value.get()) == MLVM_INTEROP_LIFETIME_NOT_PENDING,
          "promise did not resolve exactly once");
    check(get(adapt(context, promise.get()).get(), "value")->as.integer == 41, "promise result was not delivered");
    check(mlvm_interop_forget_future(context, promise.get()) == MLVM_INTEROP_LIFETIME_OK,
          "terminal promise could not be retired");
    run(context, async_name, "adapt_future", record("future", clone(promise.get())), "invalid-input");

    auto success = schedule(context, "twice", integer(21));
    check(get(adapt(context, success.get()).get(), "value")->as.integer == 42,
          "scheduled callback did not run");
    auto failure = schedule(context, "failed");
    auto rejected = adapt(context, failure.get());
    check(text(get(rejected.get(), "state")) == "rejected" &&
          text(get(get(rejected.get(), "error"), "code")) == "task-failed",
          "callback failure did not propagate");
    auto subsequent = schedule(context, "twice", integer(3));
    check(get(adapt(context, subsequent.get()).get(), "value")->as.integer == 6,
          "failed task incorrectly stopped the event loop");
    auto thrown = schedule(context, "raised");
    check(text(get(get(adapt(context, thrown.get()).get(), "error"), "code")) == "interop.task-failed",
          "thrown task exception was not rejected");

    auto error_promise = owned(mlvm_interop_make_promise(context));
    auto error = record("code", string("foreign"), "message", string("broken"));
    run(context, async_name, "propagate_error", record("future", clone(error_promise.get())), "invalid-input");
    auto first = run(context, async_name, "propagate_error",
                     record("future", clone(error_promise.get()), "error", clone(error.get())));
    auto repeat = run(context, async_name, "propagate_error",
                      record("future", clone(error_promise.get()), "error", clone(error.get())));
    check(get(first.get(), "changed")->as.boolean && !get(repeat.get(), "changed")->as.boolean,
          "repeat propagation is not idempotent");
    run(context, async_name, "propagate_cancel", record("future", clone(error_promise.get())), "invalid-input");
    check(text(get(get(adapt(context, error_promise.get()).get(), "error"), "message")) == "broken",
          "foreign error was not preserved");

    BlockingTask task;
    check(mlvm_interop_register_task(context, "block", block, &task) == MLVM_INTEROP_LIFETIME_OK,
          "blocking host task registration failed");
    auto running = schedule(context, "block");
    {
        std::unique_lock lock(task.mutex);
        check(task.changed.wait_for(lock, std::chrono::seconds(5), [&] { return task.entered; }),
              "scheduled host task did not start");
    }
    auto queued = schedule(context, "block");
    run(context, async_name, "propagate_cancel", record("future", clone(queued.get())));
    auto repeated_cancel = run(context, async_name, "propagate_cancel",
                               record("future", clone(queued.get())));
    check(!get(repeated_cancel.get(), "changed")->as.boolean, "repeat cancellation was not idempotent");
    run(context, async_name, "propagate_cancel", record("future", clone(running.get())));
    check(text(get(adapt(context, running.get(), 0).get(), "state")) == "cancelled",
          "running cancellation not observable");
    {
        std::lock_guard lock(task.mutex);
        task.proceed = true;
    }
    task.changed.notify_all();
    auto barrier = schedule(context, "twice", integer(10));
    check(get(adapt(context, barrier.get()).get(), "value")->as.integer == 20 &&
          task.executions == 1 && task.observed_cancel,
          "queued cancellation ran work or running task missed its cancellation flag");

    auto wait_target = owned(mlvm_interop_make_promise(context));
    Reentrant reentrant{context, wait_target.get()};
    check(mlvm_interop_register_task(context, "reenter", reenter, &reentrant) == MLVM_INTEROP_LIFETIME_OK,
          "reentrant task registration failed");
    auto reentry = schedule(context, "reenter");
    check(get(adapt(context, reentry.get()).get(), "value")->as.integer == 9 &&
          reentrant.destroy_status == MLVM_INTEROP_LIFETIME_INVALID && reentrant.wait_rejected,
          "event-loop reentrancy guard failed");
    check(mlvm_interop_context_destroy(context) == MLVM_INTEROP_LIFETIME_OK &&
          mlvm_interop_context_destroy(other) == MLVM_INTEROP_LIFETIME_OK,
          "event-loop teardown failed");

    auto *bounded = mlvm_interop_context_create(1);
    check(bounded, "bounded context not created");
    auto retained = owned(mlvm_interop_make_promise(bounded));
    check(!mlvm_interop_make_promise(bounded), "future capacity limit was not enforced");
    run(bounded, async_name, "propagate_cancel", record("future", clone(retained.get())));
    check(mlvm_interop_forget_future(bounded, retained.get()) == MLVM_INTEROP_LIFETIME_OK,
          "bounded terminal future could not be retired");
    auto reused = owned(mlvm_interop_make_promise(bounded));
    check(get(reused.get(), "id")->as.integer != get(retained.get(), "id")->as.integer,
          "retired future ID was reused");
    check(mlvm_interop_context_destroy(bounded) == MLVM_INTEROP_LIFETIME_OK, "bounded context did not close");
}

void plugin_tests(const char *fixture, const char *missing, const char *broken)
{
    auto *context = mlvm_interop_context_create(8);
    auto *other = mlvm_interop_context_create(8);
    check(context && other, "plugin contexts not created");
    const auto host = record("abi", string("sequentir-extension-v1"),
                             "versions", list(integer(1)), "features", list(string("rpc")));
    const auto manifest = record("name", string("fixture"), "abi", string("sequentir-extension-v1"),
                                 "versions", list(integer(1)), "requires", list(string("rpc")),
                                 "entrypoints", list(string("fixture.count")));
    auto incompatible = clone(host.get());
    put(incompatible.get(), "versions", list(integer(2)));
    native(owned(mlvm_interop_authorize_plugin(context, fixture, incompatible.get(), manifest.get())), "invalid-input");
    native(owned(mlvm_interop_authorize_plugin(context, "relative.so", host.get(), manifest.get())), "invalid-input");
    auto missing_feature = clone(host.get());
    put(missing_feature.get(), "features", array());
    native(owned(mlvm_interop_authorize_plugin(context, fixture, missing_feature.get(), manifest.get())), "invalid-input");
    auto reserved = clone(manifest.get());
    put(reserved.get(), "entrypoints", list(string("std.version.get")));
    native(owned(mlvm_interop_authorize_plugin(context, fixture, host.get(), reserved.get())), "invalid-input");
    run(context, plugin_name, "load_plugin", record("name", string("fixture")), "invalid-input");
    native(owned(mlvm_interop_authorize_plugin(context, fixture, host.get(), manifest.get())));
    native(owned(mlvm_interop_authorize_plugin(context, fixture, host.get(), manifest.get())), "invalid-input");
    run(context, plugin_name, "load_plugin", record("name", string("fixture"), "path", string(fixture)), "invalid-input");
    auto loaded = run(context, plugin_name, "load_plugin", record("name", string("fixture")));
    auto handle = clone(get(loaded.get(), "plugin"));
    run(context, plugin_name, "load_plugin", record("name", string("fixture")), "invalid-input");
    run(other, plugin_name, "bind_entrypoints",
        record("plugin", clone(handle.get()), "entrypoints", list(string("fixture.count"))), "invalid-input");
    run(context, plugin_name, "bind_entrypoints",
        record("plugin", clone(handle.get()), "entrypoints", list(string("std.version.get"))), "invalid-input");
    run(context, plugin_name, "bind_entrypoints",
        record("plugin", clone(handle.get()), "entrypoints", list(string("fixture.version"))), "invalid-input");
    auto bound = run(context, plugin_name, "bind_entrypoints", record("plugin", clone(handle.get())));
    auto binding = clone(get(get(bound.get(), "bindings"), "fixture.count"));
    native(owned(mlvm_interop_invoke_plugin(other, binding.get(), "")), "invalid-input");
    auto first = native(owned(mlvm_interop_invoke_plugin(context, binding.get(), "")));
    auto second = native(owned(mlvm_interop_invoke_plugin(context, binding.get(), "")));
    check(items(get(first.get(), "bytes"))[0]->as.integer == '1' &&
          items(get(second.get(), "bytes"))[0]->as.integer == '2', "fixture state did not persist across calls");
    auto forged = clone(binding.get());
    put(forged.get(), "entrypoint", string("std.version.get"));
    native(owned(mlvm_interop_invoke_plugin(context, forged.get(), "")), "invalid-input");
    run(context, plugin_name, "unload_plugin", record("plugin", clone(handle.get())));
    native(owned(mlvm_interop_invoke_plugin(context, binding.get(), "")), "invalid-input");
    run(context, plugin_name, "unload_plugin", record("plugin", clone(handle.get())), "invalid-input");
    auto reloaded = run(context, plugin_name, "load_plugin", record("name", string("fixture")));
    auto rebound = run(context, plugin_name, "bind_entrypoints",
                       record("plugin", clone(get(reloaded.get(), "plugin"))));
    auto reset = native(owned(mlvm_interop_invoke_plugin(context,
                             get(get(rebound.get(), "bindings"), "fixture.count"), "")));
    check(items(get(reset.get(), "bytes"))[0]->as.integer == '1', "reload did not reset plugin state");

    auto *bad = mlvm_interop_context_create(4);
    check(bad, "bad plugin context unavailable");
    native(owned(mlvm_interop_authorize_plugin(bad, missing, host.get(), manifest.get())));
    run(bad, plugin_name, "load_plugin", record("name", string("fixture")), "invalid-input");
    run(bad, plugin_name, "load_plugin", record("name", string("fixture")), "invalid-input");
    auto *failed_init = mlvm_interop_context_create(4);
    check(failed_init, "initializer failure context unavailable");
    native(owned(mlvm_interop_authorize_plugin(failed_init, broken, host.get(), manifest.get())));
    run(failed_init, plugin_name, "load_plugin", record("name", string("fixture")), "invalid-input");
    run(failed_init, plugin_name, "load_plugin", record("name", string("fixture")), "invalid-input");
    check(mlvm_interop_context_destroy(bad) == MLVM_INTEROP_LIFETIME_OK &&
          mlvm_interop_context_destroy(failed_init) == MLVM_INTEROP_LIFETIME_OK &&
          mlvm_interop_context_destroy(context) == MLVM_INTEROP_LIFETIME_OK &&
          mlvm_interop_context_destroy(other) == MLVM_INTEROP_LIFETIME_OK,
          "plugin context teardown failed");
}

} // namespace

int main(int argc, char **argv)
{
    try {
        check(argc == 1 || (argc == 4 && std::filesystem::path(argv[1]).is_absolute() &&
                            std::filesystem::path(argv[2]).is_absolute() &&
                            std::filesystem::path(argv[3]).is_absolute()), "expected absolute fixture paths");
        async_tests();
        if (argc == 4)
            plugin_tests(argv[1], argv[2], argv[3]);
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
