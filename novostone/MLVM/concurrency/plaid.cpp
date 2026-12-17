#include "plaid.h"

#include "../../../moonstone/plaid/chorus/Actor.hpp"
#include "../../../moonstone/plaid/conduit/Select.hpp"
#include "../../../moonstone/plaid/loom/Coroutine.hpp"

#include <chrono>
#include <memory>
#include <new>
#include <vector>

namespace plaid = moonstone::plaid;
using IntegerChannel = plaid::conduit::Channel<int64_t>;
using IntegerActor = plaid::chorus::Actor<int64_t>;

struct mlvm_channel {
    IntegerChannel impl;
};

struct mlvm_actor {
    plaid::loom::WorkStealingPool pool{1};
    std::shared_ptr<IntegerActor> impl;
};

struct mlvm_fiber {
    plaid::loom::ManualCoroutine<mlvm_fiber_action> impl;
    bool running = false;
};

namespace {
struct ActorFailure {};
thread_local mlvm_actor *active_actor = nullptr;

template<class Fn> mlvm_conc_status guard(Fn fn) noexcept {
    try { return fn(); }
    catch (const std::bad_alloc &) { return MLVM_CONC_ALLOCATION_FAILED; }
    catch (const ActorFailure &) { return MLVM_CONC_CALLBACK_FAILED; }
    catch (...) { return MLVM_CONC_SYSTEM_ERROR; }
}

plaid::loom::ManualCoroutine<mlvm_fiber_action> run_fiber(mlvm_fiber_step step, void *data) {
    for (;;) {
        const auto action = step(data);
        if (action == MLVM_FIBER_DONE)
            co_return action;
        if (action != MLVM_FIBER_YIELD)
            co_return MLVM_FIBER_FAILED;
        co_await std::suspend_always{};
    }
}
} // namespace

mlvm_conc_status mlvm_channel_create(size_t capacity, mlvm_channel **out) {
    if (!out) return MLVM_CONC_INVALID;
    *out = nullptr;
    return guard([&] {
        *out = new mlvm_channel{IntegerChannel(capacity)};
        return MLVM_CONC_OK;
    });
}

void mlvm_channel_destroy(mlvm_channel *channel) {
    delete channel;
}

mlvm_conc_status mlvm_channel_send(mlvm_channel *channel, int64_t value) {
    if (!channel) return MLVM_CONC_INVALID;
    return guard([&] { return channel->impl.send(value) ? MLVM_CONC_OK : MLVM_CONC_CLOSED; });
}

mlvm_conc_status mlvm_channel_try_send(mlvm_channel *channel, int64_t value) {
    if (!channel) return MLVM_CONC_INVALID;
    return guard([&] {
        if (channel->impl.try_send(value)) return MLVM_CONC_OK;
        return channel->impl.closed() ? MLVM_CONC_CLOSED : MLVM_CONC_WOULD_BLOCK;
    });
}

mlvm_conc_status mlvm_channel_receive(mlvm_channel *channel, int64_t *value) {
    if (!channel || !value) return MLVM_CONC_INVALID;
    return guard([&] {
        const auto item = channel->impl.receive();
        if (!item) return MLVM_CONC_CLOSED;
        *value = *item;
        return MLVM_CONC_OK;
    });
}

mlvm_conc_status mlvm_channel_try_receive(mlvm_channel *channel, int64_t *value) {
    if (!channel || !value) return MLVM_CONC_INVALID;
    return guard([&] {
        const auto item = channel->impl.poll_receive();
        if (!item.value) return item.closed ? MLVM_CONC_CLOSED : MLVM_CONC_WOULD_BLOCK;
        *value = *item.value;
        return MLVM_CONC_OK;
    });
}

mlvm_conc_status mlvm_channel_close(mlvm_channel *channel) {
    if (!channel) return MLVM_CONC_INVALID;
    return guard([&] { channel->impl.close(); return MLVM_CONC_OK; });
}

mlvm_conc_status mlvm_csp_select_receive(mlvm_channel *const *channels, size_t count,
    size_t rotation, uint64_t timeout_ms, size_t *index, int64_t *value) {
    if (!channels || !count || !index || !value) return MLVM_CONC_INVALID;
    return guard([&] {
        using Clock = std::chrono::steady_clock;
        using Milliseconds = std::chrono::milliseconds;
        const auto maximum_ms = std::chrono::duration_cast<Milliseconds>(Clock::duration::max());
        const auto timeout = timeout_ms >= static_cast<uint64_t>(maximum_ms.count()) ?
            Clock::duration::max() :
            std::chrono::duration_cast<Clock::duration>(Milliseconds(timeout_ms));
        std::vector<IntegerChannel *> cases;
        cases.reserve(count);
        for (size_t i = 0; i < count; ++i) {
            if (!channels[i] || !channels[i]->impl.capacity()) return MLVM_CONC_INVALID;
            cases.push_back(&channels[i]->impl);
        }
        const auto choice = plaid::conduit::select_receive(cases, timeout, rotation);
        if (!choice) return MLVM_CONC_WOULD_BLOCK;
        *index = choice->index;
        if (choice->closed) return MLVM_CONC_CLOSED;
        *value = *choice->value;
        return MLVM_CONC_OK;
    });
}

mlvm_conc_status mlvm_actor_create(size_t mailbox_limit, mlvm_actor_handler handler,
    void *user_data, mlvm_actor **out) {
    if (!out) return MLVM_CONC_INVALID;
    *out = nullptr;
    if (!handler) return MLVM_CONC_INVALID;
    return guard([&] {
        auto actor = std::make_unique<mlvm_actor>();
        actor->impl = IntegerActor::create(actor->pool, [owner = actor.get(), handler, user_data](int64_t value) {
            struct RestoreActiveActor {
                mlvm_actor *previous;
                ~RestoreActiveActor() { active_actor = previous; }
            } restore{active_actor};
            active_actor = owner;
            int failed;
            try { failed = handler(value, user_data); }
            catch (...) { throw ActorFailure{}; }
            if (failed) throw ActorFailure{};
        }, mailbox_limit);
        *out = actor.release();
        return MLVM_CONC_OK;
    });
}

mlvm_conc_status mlvm_actor_send(mlvm_actor *actor, int64_t value) {
    if (!actor) return MLVM_CONC_INVALID;
    return guard([&] { return actor->impl->send(value) ? MLVM_CONC_OK : MLVM_CONC_REJECTED; });
}

mlvm_conc_status mlvm_actor_close(mlvm_actor *actor) {
    if (!actor) return MLVM_CONC_INVALID;
    return guard([&] { actor->impl->close(); return MLVM_CONC_OK; });
}

mlvm_conc_status mlvm_actor_join(mlvm_actor *actor) {
    if (!actor || active_actor == actor) return MLVM_CONC_INVALID;
    return guard([&] { actor->impl->close_and_wait(); return MLVM_CONC_OK; });
}

mlvm_conc_status mlvm_actor_destroy(mlvm_actor *actor) {
    if (!actor || active_actor == actor) return MLVM_CONC_INVALID;
    const auto status = mlvm_actor_join(actor);
    delete actor;
    return status;
}

mlvm_conc_status mlvm_fiber_create(mlvm_fiber_step step, void *user_data, mlvm_fiber **out) {
    if (!out) return MLVM_CONC_INVALID;
    *out = nullptr;
    if (!step) return MLVM_CONC_INVALID;
    return guard([&] { *out = new mlvm_fiber{run_fiber(step, user_data)}; return MLVM_CONC_OK; });
}

mlvm_conc_status mlvm_fiber_resume(mlvm_fiber *fiber, int *done) {
    if (!fiber || !done || fiber->running) return MLVM_CONC_INVALID;
    fiber->running = true;
    auto status = MLVM_CONC_OK;
    try {
        *done = !fiber->impl.resume();
        if (*done && fiber->impl.result() == MLVM_FIBER_FAILED)
            status = MLVM_CONC_CALLBACK_FAILED;
    } catch (...) {
        *done = 1;
        status = MLVM_CONC_CALLBACK_FAILED;
    }
    fiber->running = false;
    return status;
}

mlvm_conc_status mlvm_fiber_destroy(mlvm_fiber *fiber) {
    if (!fiber || fiber->running) return MLVM_CONC_INVALID;
    delete fiber;
    return MLVM_CONC_OK;
}
