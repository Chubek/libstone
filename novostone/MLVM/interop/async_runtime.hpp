#pragma once

#include "../concurrency/plaid.h"
#include "lifetime_handle.hpp"
#include "lifetimes.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>

struct mlvm_interop_task_control {
    std::atomic<bool> stop_requested{false};
};

namespace mlvm::ilkern::detail::interop_lifetimes {

class EventLoop {
public:
    EventLoop(long long owner, size_t limit) : owner_(owner), limit_(limit) {}
    ~EventLoop()
    {
        {
            std::lock_guard lock(mutex_);
            closing_ = true;
            for (const auto &[id, future] : futures_)
                if (!ready(future->state)) {
                    future->state = State::cancelled;
                    future->control.stop_requested.store(true);
                }
            jobs_.clear();
        }
        changed_.notify_all();
        if (actor_)
            mlvm_actor_destroy(actor_);
    }

    bool inside_callback() const { return current_ == this; }

    bool register_task(const char *name, mlvm_interop_task call, void *user)
    {
        if (!name || !*name || !call)
            throw std::invalid_argument("host task requires a nonempty name and callback");
        std::lock_guard lock(mutex_);
        if (closing_)
            throw std::invalid_argument("interop event loop is closing");
        return tasks_.emplace(name, Handler{call, user}).second;
    }

    Value make_promise()
    {
        auto promise = std::make_shared<Future>();
        std::lock_guard lock(mutex_);
        return publish(std::move(promise)).second;
    }

    bool resolve(Node future_handle, Node outcome)
    {
        std::lock_guard lock(mutex_);
        auto future = find(future_handle);
        if (future->state != State::pending)
            return false;
        future->outcome = clone(outcome);
        future->state = State::fulfilled;
        changed_.notify_all();
        return true;
    }

    bool forget(Node future_handle)
    {
        std::lock_guard lock(mutex_);
        const auto id = handle_id(future_handle, "future", owner_);
        const auto found = futures_.find(id);
        if (found == futures_.end())
            throw std::invalid_argument("unknown or expired future");
        if (!ready(found->second->state))
            return false;
        futures_.erase(found);
        return true;
    }

    Value execute(Text op, Node source)
    {
        if (op == "schedule_task")
            return schedule(source);
        if (op == "adapt_future")
            return adapt(source);
        return propagate(source, op == "propagate_cancel");
    }

    static int invoke(int64_t id, void *userdata) noexcept
    {
        try {
            return invoke_job(id, userdata);
        } catch (...) {
            // Do not let an allocation or host exception terminate the actor.
            return 0;
        }
    }

private:
    enum class State { pending, queued, running, fulfilled, rejected, cancelled };
    struct Future {
        mlvm_interop_task_control control;
        State state = State::pending;
        Value outcome;
    };
    struct Handler {
        mlvm_interop_task call;
        void *user;
    };
    struct Job {
        Handler handler;
        Value input;
        std::shared_ptr<Future> future;
    };

    const long long owner_;
    const size_t limit_;
    long long last_ = 0;
    bool closing_ = false;
    mlvm_actor *actor_ = nullptr;
    std::mutex mutex_;
    std::condition_variable changed_;
    std::map<std::string, Handler, std::less<>> tasks_;
    std::map<long long, std::shared_ptr<Future>> futures_;
    std::map<long long, Job> jobs_;
    inline static thread_local const EventLoop *current_ = nullptr;

    static bool ready(State state)
    {
        return state == State::fulfilled || state == State::rejected || state == State::cancelled;
    }

    static Text state_name(State state)
    {
        constexpr Text names[]{"pending", "queued", "running", "fulfilled", "rejected", "cancelled"};
        return names[static_cast<unsigned>(state)];
    }

    std::pair<long long, Value> publish(std::shared_ptr<Future> future)
    {
        if (closing_)
            throw std::invalid_argument("interop event loop is closing");
        if (futures_.size() == limit_)
            throw std::invalid_argument("interop context future limit reached");
        const auto id = allocate_id(last_);
        auto token = handle("future", owner_, id);
        futures_.emplace(id, std::move(future));
        return {id, std::move(token)};
    }

    std::shared_ptr<Future> find(Node token)
    {
        const auto id = handle_id(token, "future", owner_);
        const auto found = futures_.find(id);
        if (found == futures_.end())
            throw std::invalid_argument("unknown or expired future");
        return found->second;
    }

    static bool valid_error(Node value)
    {
        return !text(get(value, "code")).empty() && !text(get(value, "message")).empty();
    }

    static int invoke_job(int64_t id, void *userdata)
    {
        auto &loop = *static_cast<EventLoop *>(userdata);
        auto job = [&]() -> std::optional<Job> {
            std::lock_guard lock(loop.mutex_);
            auto node = loop.jobs_.extract(id);
            if (node.empty())
                return std::nullopt;
            auto work = std::move(node.mapped());
            work.future->state = State::running;
            return work;
        }();
        if (!job)
            return 0;
        const auto previous = current_;
        current_ = &loop;
        mlvm_k_value *output = nullptr;
        int status = 1;
        try {
            status = job->handler.call(job->handler.user, job->input.get(), &job->future->control, &output);
        } catch (...) {
            // A failed job rejects only this future. The mailbox remains usable.
        }
        current_ = previous;
        Value owned_output(output);
        {
            std::lock_guard lock(loop.mutex_);
            if (job->future->state == State::running) {
                if (!status || valid_error(owned_output.get()))
                    job->future->outcome = std::move(owned_output);
                job->future->state = status ? State::rejected : State::fulfilled;
            }
        }
        loop.changed_.notify_all();
        return 0;
    }

    Value schedule(Node source)
    {
        const auto name = interop_kernels::name(source, "task");
        auto input = clone(get(source, "input"));
        auto future = std::make_shared<Future>();
        future->state = State::queued;
        auto result = object();
        put(result.get(), "state", string("queued"));
        std::lock_guard lock(mutex_);
        const auto task = tasks_.find(name);
        if (task == tasks_.end())
            throw std::invalid_argument("task is not registered in this host interop context");
        if (closing_)
            throw std::invalid_argument("interop event loop is closing");
        if (!actor_ && mlvm_actor_create(limit_, invoke, this, &actor_) != MLVM_CONC_OK)
            throw std::runtime_error("could not create interop event loop");
        auto [id, token] = publish(future);
        try {
            put(result.get(), "future", std::move(token));
            jobs_.emplace(id, Job{task->second, std::move(input), std::move(future)});
            if (mlvm_actor_send(actor_, id) != MLVM_CONC_OK)
                throw std::invalid_argument("interop event-loop mailbox is full or closed");
        } catch (...) {
            jobs_.erase(id);
            futures_.erase(id);
            throw;
        }
        return result;
    }

    Value adapt(Node source)
    {
        const auto token = get(source, "future");
        const auto wait = get(source, "wait_ms") ? interop_kernels::nonnegative(source, "wait_ms") : 0;
        if (wait > 60000)
            throw std::invalid_argument("wait_ms exceeds 60000");
        std::unique_lock lock(mutex_);
        auto future = find(token);
        if (wait && !ready(future->state)) {
            if (inside_callback())
                throw std::invalid_argument("an interop mailbox callback cannot wait on its own event loop");
            changed_.wait_for(lock, std::chrono::milliseconds(wait), [&] { return ready(future->state); });
        }
        auto result = object();
        put(result.get(), "future", clone(token));
        put(result.get(), "state", string(state_name(future->state)));
        put(result.get(), "ready", boolean(ready(future->state)));
        if (future->state == State::fulfilled)
            put(result.get(), "value", clone(future->outcome.get()));
        if (future->state == State::rejected)
            put(result.get(), "error", future->outcome ? clone(future->outcome.get()) :
                interop_error("interop.task-failed", "host task failed without a structured error"));
        return result;
    }

    Value propagate(Node source, bool cancel)
    {
        const auto error = get(source, "error");
        if (!cancel && !valid_error(error))
            throw std::invalid_argument("propagate_error requires nonempty error code and message");
        auto new_error = cancel ? Value{} : clone(error);
        const auto desired = cancel ? State::cancelled : State::rejected;
        const auto token = get(source, "future");
        std::lock_guard lock(mutex_);
        auto future = find(token);
        const bool changed = future->state != desired;
        if (changed && ready(future->state))
            throw std::invalid_argument("cannot overwrite a terminal future");
        auto result = object();
        put(result.get(), "future", clone(token));
        put(result.get(), "state", string(state_name(desired)));
        put(result.get(), "changed", boolean(changed));
            if (changed) {
            if (!cancel)
                future->outcome = std::move(new_error);
            future->state = desired;
            future->control.stop_requested.store(true);
            jobs_.erase(handle_id(token, "future", owner_));
            changed_.notify_all();
        }
        return result;
    }
};

} // namespace mlvm::ilkern::detail::interop_lifetimes
