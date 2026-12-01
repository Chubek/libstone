#pragma once
/// @file stdlib_csp.hpp
/// @implstring Hoare CSP for CCAMR: bounded buffered/unbuffered channels,
/// cooperative fibers, Go-like `poll`/select, and a scheduler that drives
/// fibers to completion. Fibers are the VM's existing coroutines (same heap,
/// no OS threads); a blocking channel operation yields a private descriptor and
/// the scheduler parks the fiber until another fiber or a close makes it ready.
/// Every Lua-visible function validates its arguments, uses the per-state
/// coroutine/table seams, and raises `ErrorKind::unsupported` when no VM is
/// attached. No global mutable state: the scheduler arena, runnable queue and
/// blocked set live on the stack of one `csp.run`/`run_calls` call and are
/// rooted through the attached collector. Queue sizes, fiber counts and
/// scheduler steps are bounded by the state's `Limits`.
///
/// Lua surface (all values are ordinary tables/threads):
///   csp.channel([capacity])            -> channel
///   csp.send(channel, value)           -> true | false, "closed"
///   csp.recv(channel)                  -> value, ok
///   csp.try_send(channel, value)       -> true | false
///   csp.try_recv(channel)              -> value, ok
///   csp.close(channel)                 -> true | false (already closed)
///   csp.is_closed(channel)             -> boolean
///   csp.poll(ops[, {default=true}])    -> index, ... | 0
///   csp.run(fn_or_thread, ...)         -> table of per-fiber result records
///   csp.spawn(fn, ...)                 -> thread (inside a fiber)
///   csp.join(thread)                   -> joined fiber's results
///   csp.yield()                        -> cooperative reschedule
///   csp.status(thread)                 -> "suspended" | "running" | "dead" | ...
/// A poll op is `{channel=ch, op="recv"}` or `{channel=ch, op="send", value=v}`;
/// `op` defaults to "recv". A result record is packed with `ok` and `n` fields
/// so nil entries in a result list are preserved and a failed fiber is
/// distinguishable from one whose first result is `false`.
///
/// C++ seam for `functools.pmap`/`pmap_unordered`:
///   `__ccamr.csp.parallel_map(fn, list, workers, ordered)` -> packed list
/// It is registered as a multi-result function by `register_library`. Lua
/// callbacks always run as cooperative fibers (single-threaded interleaving);
/// this header never uses `std::thread` or `csp_workers.hpp::parallel_for`
/// on a path that touches the shared State, VM, GC or heap.
#include "diagnostic.hpp"
#include "gc.hpp"
#include "object.hpp"
#include "state.hpp"
#include "stdlib.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ccamr::stdlib::csp {

using ResultList = std::vector<Value>;

namespace detail {

/// First value of every blocking yield. A user `csp.yield` never produces it,
/// so the scheduler can tell an internal park request from a plain yield.
inline constexpr std::string_view kBlockMarker = "__ccamr.csp.block";

inline constexpr const char* kCreateSeam = "__ccamr.coroutine.create";
inline constexpr const char* kResumeSeam = "__ccamr.coroutine.resume";
inline constexpr const char* kStatusSeam = "__ccamr.coroutine.status";
inline constexpr const char* kYieldableSeam = "__ccamr.coroutine.isyieldable";

inline constexpr std::string_view kTagField = "__ccamr_csp_channel";
inline constexpr std::string_view kCapacityField = "__ccamr_csp_capacity";
inline constexpr std::string_view kClosedField = "__ccamr_csp_closed";
inline constexpr std::string_view kCountField = "__ccamr_csp_count";
inline constexpr std::string_view kHeadField = "__ccamr_csp_head";
inline constexpr std::string_view kBufferField = "__ccamr_csp_buffer";

inline const Value& arg(std::span<const Value> args, std::size_t i) noexcept {
    return i < args.size() ? args[i] : kNil;
}

inline const NativeFn& require_seam(const State& state, const char* name, Span where,
                                    std::string_view what) {
    const NativeFn* fn = state.find_function(name);
    if (fn == nullptr)
        native_seams::unsupported(where, what,
                                  std::string("seam '") + name +
                                      "' is not registered by the VM");
    return *fn;
}

inline const NativeMultiFn& require_multi_seam(const State& state, const char* name, Span where,
                                               std::string_view what) {
    const NativeMultiFn* fn = state.find_multi_function(name);
    if (fn == nullptr)
        native_seams::unsupported(where, what,
                                  std::string("seam '") + name +
                                      "' is not registered by the VM");
    return *fn;
}

inline Value call_seam(State& state, const NativeFn& fn, std::span<const Value> args,
                       Span where) {
    return fn(state, args, where);
}

inline Value call_seam1(State& state, const NativeFn& fn, const Value& a, Span where) {
    const std::array<Value, 1> args{{a}};
    return call_seam(state, fn, std::span<const Value>(args.data(), args.size()), where);
}

inline ValueList call_multi(State& state, const NativeMultiFn& fn, std::span<const Value> args,
                            Span where) {
    return fn(state, args, where);
}

inline Value new_table(State& state, Span where) {
    return stdlib::detail::table_new(state, where);
}

inline bool is_channel(const Value& value) noexcept {
    const Table* table = table_of(value);
    return table != nullptr && table->raw_get(kTagField).truthy();
}

inline void check_channel(const Value& value, Span where, std::string_view function,
                          std::size_t index) {
    if (!is_channel(value))
        stdlib::detail::type_error(where, function, index, "csp channel", value.type());
}

inline std::int64_t int_field(const Table& table, std::string_view key,
                              std::int64_t fallback = 0) noexcept {
    const Value value = table.raw_get(key);
    const std::int64_t* integer = value.as_integer();
    return integer == nullptr ? fallback : *integer;
}

inline bool bool_field(const Table& table, std::string_view key) noexcept {
    return table.raw_get(key).truthy();
}

struct ChannelInfo {
    Value table{};
    std::int64_t capacity = 0;
    std::int64_t count = 0;
    std::int64_t head = 1;
    bool closed = false;
    Value buffer{};
};

inline ChannelInfo read_channel(const Value& channel, Span where, std::string_view function,
                                std::size_t index) {
    check_channel(channel, where, function, index);
    Table* table = table_of(channel);
    ChannelInfo info;
    info.table = channel;
    info.capacity = int_field(*table, kCapacityField);
    info.count = int_field(*table, kCountField);
    info.head = int_field(*table, kHeadField, 1);
    info.closed = bool_field(*table, kClosedField);
    if (info.capacity < 0 || info.count < 0 || info.count > info.capacity || info.head < 1)
        raise(ErrorKind::runtime, where,
              std::string(function) + ": channel state is corrupt");
    if (info.capacity > 0) {
        info.buffer = table->raw_get(kBufferField);
        if (table_of(info.buffer) == nullptr)
            raise(ErrorKind::runtime, where,
                  std::string(function) + ": channel buffer is missing");
    }
    return info;
}

inline void write_channel(ChannelInfo& info, Span where) {
    Table* table = table_of(info.table);
    table->raw_set(Value(kCountField), Value(info.count), where);
    table->raw_set(Value(kHeadField), Value(info.head), where);
    table->raw_set(Value(kClosedField), Value(info.closed), where);
}

inline bool buffer_push(State& state, ChannelInfo& info, const Value& value, Span where) {
    (void)state;
    if (info.capacity <= 0 || info.count >= info.capacity) return false;
    Table* buffer = table_of(info.buffer);
    const std::int64_t tail = ((info.head - 1 + info.count) % info.capacity) + 1;
    buffer->raw_set_int(tail, value, where);
    ++info.count;
    write_channel(info, where);
    return true;
}

inline bool buffer_pop(ChannelInfo& info, Value& out, Span where) {
    if (info.count <= 0) return false;
    Table* buffer = table_of(info.buffer);
    out = buffer->raw_get_int(info.head);
    buffer->raw_set_int(info.head, Value(), where);
    info.head = (info.head % info.capacity) + 1;
    --info.count;
    write_channel(info, where);
    return true;
}

inline std::size_t max_capacity(const State& state) noexcept {
    return std::min<std::size_t>(std::max<std::size_t>(1, state.limits().instructions),
                                 1u << 20);
}

inline Value make_channel(State& state, std::int64_t capacity, Span where) {
    Value channel = new_table(state, where);
    Table* table = table_of(channel);
    table->raw_set(Value(kTagField), Value(true), where);
    table->raw_set(Value(kCapacityField), Value(capacity), where);
    table->raw_set(Value(kClosedField), Value(false), where);
    table->raw_set(Value(kCountField), Value(std::int64_t{0}), where);
    table->raw_set(Value(kHeadField), Value(std::int64_t{1}), where);
    if (capacity > 0)
        table->raw_set(Value(kBufferField), new_table(state, where), where);
    return channel;
}

inline bool same_channel(const Value& a, const Value& b) noexcept {
    return a.as_object() != nullptr && a.as_object() == b.as_object();
}

/// Pack values into a table with an explicit `n` field, so nil entries in a
/// result list survive (a Lua table cannot store a nil value).
inline Value pack(State& state, std::span<const Value> values, Span where) {
    Value table_value = new_table(state, where);
    Table* table = table_of(table_value);
    table->raw_set(Value("n"), Value(static_cast<std::int64_t>(values.size())), where);
    for (std::size_t i = 0; i < values.size(); ++i)
        if (!values[i].is_nil())
            table->raw_set_int(static_cast<std::int64_t>(i + 1), values[i], where);
    return table_value;
}

inline std::vector<Value> unpack(const Value& table_value, Span where) {
    (void)where;
    std::vector<Value> out;
    Table* table = table_of(table_value);
    if (table == nullptr) return out;
    const Value n_value = table->raw_get(Value("n"));
    const std::int64_t* n = n_value.as_integer();
    const std::int64_t count = n == nullptr ? 0 : *n;
    if (count <= 0) return out;
    out.reserve(static_cast<std::size_t>(count));
    for (std::int64_t i = 1; i <= count; ++i) out.push_back(table->raw_get_int(i));
    return out;
}

/// A fiber result record: `ok` distinguishes success from failure, `n` is the
/// exact result count, and entries 1..n hold the values (nil entries are
/// absent). A failed record carries the error value at index 1.
inline Value pack_result(State& state, bool ok, std::span<const Value> values, Span where) {
    Value result = pack(state, values, where);
    table_of(result)->raw_set(Value("ok"), Value(ok), where);
    return result;
}

inline Value pack_result(State& state, bool ok, const std::vector<Value>& values, Span where) {
    return pack_result(state, ok, std::span<const Value>(values.data(), values.size()), where);
}

inline bool in_fiber(State& state, Span where) {
    const NativeFn& fn = require_seam(state, kYieldableSeam, where, "csp");
    const Value value = fn(state, std::span<const Value>(), where);
    return value.truthy();
}

[[noreturn]] inline void would_block(Span where, std::string_view function,
                                     std::string_view operation) {
    raise(ErrorKind::runtime, where,
          std::string(function) + ": " + std::string(operation) +
              " would block outside a fiber; drive it with csp.run");
}

inline std::string status_of(State& state, const Value& thread, Span where) {
    const NativeFn& fn = require_seam(state, kStatusSeam, where, "csp");
    const Value value = call_seam1(state, fn, thread, where);
    const std::string* text = value.as_string();
    return text == nullptr ? std::string("dead") : *text;
}

struct OpSpec {
    bool recv = true;
    Value channel{};
    Value value{};
};

inline OpSpec parse_op(const Value& value, Span where, std::string_view function) {
    Table* table = table_of(value);
    if (table == nullptr)
        stdlib::detail::type_error(where, function, 1, "table", value.type());
    OpSpec spec;
    spec.channel = table->raw_get(Value("channel"));
    if (!is_channel(spec.channel))
        stdlib::detail::arg_error(where, function, 1,
                                  "poll operation needs a 'channel' field");
    const Value op = table->raw_get(Value("op"));
    if (op.is_nil()) {
        spec.recv = true;
    } else if (const std::string* name = op.as_string()) {
        if (*name == "recv")
            spec.recv = true;
        else if (*name == "send")
            spec.recv = false;
        else
            stdlib::detail::arg_error(where, function, 1,
                                      "poll operation 'op' must be 'recv' or 'send'");
    } else {
        stdlib::detail::arg_error(where, function, 1,
                                  "poll operation 'op' must be a string");
    }
    spec.value = table->raw_get(Value("value"));
    return spec;
}

inline std::vector<Value> read_ops(const Value& ops, Span where, std::string_view function) {
    Table* table = table_of(ops);
    if (table == nullptr)
        stdlib::detail::type_error(where, function, 1, "table", ops.type());
    const std::size_t count = table->raw_len(where);
    std::vector<Value> out;
    out.reserve(count);
    for (std::size_t i = 1; i <= count; ++i) out.push_back(table->raw_get_int(static_cast<std::int64_t>(i)));
    return out;
}

/// Rooted value arena. Every Value the scheduler keeps across a resume lives
/// here, so a collection inside a fiber cannot free it. The arena is a Lua
/// table rooted for the scheduler's lifetime; slot 0 means "nil/absent".
class Arena {
public:
    Arena(State& state, Span where) : state_(state), where_(where) {
        GcHeap* heap = state.gc_heap();
        if (heap == nullptr)
            native_seams::unsupported(where, "csp",
                                      "this State has no attached VM heap");
        table_ = new_table(state, where);
        root_.emplace(*heap, table_);
        limit_ = std::max<std::size_t>(1024, state.limits().instructions);
    }

    Arena(const Arena&) = delete;
    Arena& operator=(const Arena&) = delete;

    std::size_t push(const Value& value) {
        if (count_ >= limit_)
            raise(ErrorKind::limit, where_, "csp: scheduler value limit exceeded");
        ++count_;
        Table* table = table_of(table_);
        table->raw_set_int(static_cast<std::int64_t>(count_), value, where_);
        return count_;
    }

    Value get(std::size_t slot) const {
        if (slot == 0) return Value();
        const Table* table = table_of(table_);
        return table->raw_get_int(static_cast<std::int64_t>(slot));
    }

    std::size_t make_list(std::span<const Value> values) {
        return push(pack(state_, values, where_));
    }

    std::size_t make_list(const std::vector<Value>& values) {
        return make_list(std::span<const Value>(values.data(), values.size()));
    }

    std::vector<Value> read_list(std::size_t slot) const {
        return unpack(get(slot), where_);
    }

private:
    State& state_;
    Span where_;
    Value table_{};
    std::optional<GcRoot> root_{};
    std::size_t count_ = 0;
    std::size_t limit_ = 1024;
};

struct FiberRecord {
    enum class Status { runnable, blocked, done };
    enum class Op { none, send, recv, poll, join };

    std::size_t thread = 0;
    std::size_t args = 0;
    std::size_t resume = 0;
    std::size_t results = 0;
    std::size_t channel = 0;
    std::size_t value = 0;
    std::size_t ops = 0;
    std::size_t target = 0;
    Status status = Status::runnable;
    Op op = Op::none;
    bool started = false;
};

struct Wait {
    bool valid = false;
    std::size_t fiber = 0;
    std::size_t op_index = 0;  ///< 0 for a direct send/recv, 1-based for a poll op
    Value value{};
};

/// One cooperative scheduler run. Everything is local to `run()`; no state
/// survives the call, so nested runs are independent.
class Scheduler {
public:
    Scheduler(State& state, Span where) : state_(state), where_(where), arena_(state, where) {
        max_fibers_ = std::max<std::size_t>(1, state.limits().stack);
        max_steps_ = std::max<std::size_t>(1, state.limits().instructions);
    }

    Scheduler(const Scheduler&) = delete;
    Scheduler& operator=(const Scheduler&) = delete;

    std::size_t spawn(const Value& target, std::span<const Value> args) {
        Value thread;
        if (is_function(target)) {
            const NativeFn& create = require_seam(state_, kCreateSeam, where_, "csp.run");
            thread = call_seam1(state_, create, target, where_);
        } else if (is_thread(target)) {
            thread = target;
        } else {
            stdlib::detail::type_error(where_, "csp.run", 1, "function or thread",
                                       target.type());
        }
        if (!is_thread(thread))
            raise(ErrorKind::runtime, where_, "csp.run: coroutine.create did not return a thread");
        if (fibers_.size() >= max_fibers_)
            raise(ErrorKind::limit, where_, "csp.run: fiber limit exceeded");
        FiberRecord record;
        record.thread = arena_.push(thread);
        record.args = arena_.make_list(args);
        fibers_.push_back(record);
        runnable_.push_back(fibers_.size() - 1);
        return fibers_.size() - 1;
    }

    Value run() {
        std::size_t steps = 0;
        while (true) {
            if (runnable_.empty() && !advance()) break;
            if (runnable_.empty()) break;
            const std::size_t index = runnable_.front();
            runnable_.pop_front();
            FiberRecord& fiber = fibers_[index];
            if (fiber.status != FiberRecord::Status::runnable) continue;
            std::vector<Value> args =
                arena_.read_list(fiber.started ? fiber.resume : fiber.args);
            fiber.started = true;
            fiber.resume = 0;
            ValueList results = resume(fiber.thread, args);
            if (++steps > max_steps_)
                raise(ErrorKind::limit, where_, "csp.run: scheduler step limit exceeded");
            handle(index, results);
            (void)advance();
        }
        for (const FiberRecord& fiber : fibers_)
            if (fiber.status == FiberRecord::Status::blocked)
                raise(ErrorKind::runtime, where_,
                      "csp.run: all fibers are blocked (deadlock)");
        Value out = new_table(state_, where_);
        Table* table = table_of(out);
        for (std::size_t i = 0; i < fibers_.size(); ++i)
            table->raw_set_int(static_cast<std::int64_t>(i + 1),
                               arena_.get(fibers_[i].results), where_);
        return out;
    }

private:
    ValueList resume(std::size_t thread_slot, const std::vector<Value>& args) {
        const NativeMultiFn& fn =
            require_multi_seam(state_, kResumeSeam, where_, "csp.run");
        std::vector<Value> call;
        call.reserve(args.size() + 1);
        call.push_back(arena_.get(thread_slot));
        for (const Value& value : args) call.push_back(value);
        return call_multi(state_, fn, std::span<const Value>(call.data(), call.size()), where_);
    }

    void handle(std::size_t index, const ValueList& results) {
        FiberRecord& fiber = fibers_[index];
        std::vector<Value> values = results.to_vector();
        GcRootScope roots(*state_.gc_heap(), values);
        if (values.empty() || !values[0].truthy()) {
            std::array<Value, 1> failed{{values.size() > 1 ? values[1] : Value()}};
            fiber.status = FiberRecord::Status::done;
            fiber.results = arena_.push(pack_result(state_, false, failed, where_));
            return;
        }
        const Value thread = arena_.get(fiber.thread);
        if (status_of(state_, thread, where_) == "dead") {
            std::vector<Value> returned;
            for (std::size_t i = 1; i < values.size(); ++i) returned.push_back(values[i]);
            fiber.status = FiberRecord::Status::done;
            fiber.results = arena_.push(pack_result(state_, true, returned, where_));
            return;
        }
        std::vector<Value> yielded;
        for (std::size_t i = 1; i < values.size(); ++i) yielded.push_back(values[i]);
        if (!yielded.empty() && yielded[0].is_string() &&
            *yielded[0].as_string() == kBlockMarker) {
            handle_block(index, yielded);
            return;
        }
        fiber.status = FiberRecord::Status::runnable;
        fiber.resume = 0;
        runnable_.push_back(index);
    }

    void handle_block(std::size_t index, const std::vector<Value>& values) {
        FiberRecord& fiber = fibers_[index];
        const std::string* op = values.size() > 1 ? values[1].as_string() : nullptr;
        if (op == nullptr)
            raise(ErrorKind::runtime, where_, "csp: malformed block descriptor");
        if (*op == "send") {
            if (values.size() < 4)
                raise(ErrorKind::runtime, where_, "csp.send: malformed block descriptor");
            fiber.channel = arena_.push(values[2]);
            fiber.value = arena_.push(values[3]);
            fiber.op = FiberRecord::Op::send;
            fiber.status = FiberRecord::Status::blocked;
        } else if (*op == "recv") {
            if (values.size() < 3)
                raise(ErrorKind::runtime, where_, "csp.recv: malformed block descriptor");
            fiber.channel = arena_.push(values[2]);
            fiber.op = FiberRecord::Op::recv;
            fiber.status = FiberRecord::Status::blocked;
        } else if (*op == "poll") {
            if (values.size() < 3)
                raise(ErrorKind::runtime, where_, "csp.poll: malformed block descriptor");
            fiber.ops = arena_.push(values[2]);
            fiber.op = FiberRecord::Op::poll;
            fiber.status = FiberRecord::Status::blocked;
        } else if (*op == "spawn") {
            if (values.size() < 4)
                raise(ErrorKind::runtime, where_, "csp.spawn: malformed block descriptor");
            const std::size_t args_slot = arena_.push(values[3]);
            const std::vector<Value> args = arena_.read_list(args_slot);
            const std::size_t child = spawn(values[2], std::span<const Value>(args.data(), args.size()));
            std::array<Value, 1> thread{{arena_.get(fibers_[child].thread)}};
            wake(index, thread);
        } else if (*op == "join") {
            if (values.size() < 3)
                raise(ErrorKind::runtime, where_, "csp.join: malformed block descriptor");
            fiber.target = arena_.push(values[2]);
            fiber.op = FiberRecord::Op::join;
            fiber.status = FiberRecord::Status::blocked;
        } else {
            raise(ErrorKind::runtime, where_, "csp: unknown block descriptor '" + *op + "'");
        }
    }

    void wake(std::size_t index, std::span<const Value> values) {
        FiberRecord& fiber = fibers_[index];
        fiber.resume = arena_.make_list(values);
        fiber.status = FiberRecord::Status::runnable;
        fiber.op = FiberRecord::Op::none;
        fiber.channel = 0;
        fiber.value = 0;
        fiber.ops = 0;
        fiber.target = 0;
        runnable_.push_back(index);
    }

    void wake(std::size_t index, std::initializer_list<Value> values) {
        wake(index, std::span<const Value>(values.begin(), values.size()));
    }

    bool advance() {
        bool progress = false;
        std::vector<bool> woken(fibers_.size(), false);
        for (std::size_t i = 0; i < fibers_.size(); ++i) {
            if (fibers_[i].status != FiberRecord::Status::blocked || woken[i]) continue;
            if (try_advance(i, woken)) progress = true;
        }
        return progress;
    }

    bool try_advance(std::size_t index, std::vector<bool>& woken) {
        FiberRecord& fiber = fibers_[index];
        switch (fiber.op) {
        case FiberRecord::Op::send: {
            ChannelInfo info = read_channel(arena_.get(fiber.channel), where_, "csp.run", 1);
            if (info.closed) {
                wake(index, {Value(false), Value("closed")});
                woken[index] = true;
                return true;
            }
            if (info.capacity > 0 && info.count < info.capacity) {
                buffer_push(state_, info, arena_.get(fiber.value), where_);
                wake(index, {Value(true)});
                woken[index] = true;
                return true;
            }
            if (info.capacity == 0) {
                const Wait receiver =
                    find_recv_wait(arena_.get(fiber.channel), index, woken);
                if (receiver.valid) {
                    complete_recv(receiver, arena_.get(fiber.value), woken);
                    wake(index, {Value(true)});
                    woken[index] = true;
                    return true;
                }
            }
            return false;
        }
        case FiberRecord::Op::recv: {
            ChannelInfo info = read_channel(arena_.get(fiber.channel), where_, "csp.run", 1);
            if (info.count > 0) {
                Value value;
                buffer_pop(info, value, where_);
                wake(index, {value, Value(true)});
                woken[index] = true;
                return true;
            }
            if (info.closed) {
                wake(index, {Value(), Value(false)});
                woken[index] = true;
                return true;
            }
            if (info.capacity == 0) {
                const Wait sender = find_send_wait(arena_.get(fiber.channel), index, woken);
                if (sender.valid) {
                    complete_send(sender, woken);
                    wake(index, {sender.value, Value(true)});
                    woken[index] = true;
                    return true;
                }
            }
            return false;
        }
        case FiberRecord::Op::poll:
            return advance_poll(index, woken);
        case FiberRecord::Op::join: {
            const Value target = arena_.get(fiber.target);
            const std::size_t joined = find_fiber(target);
            if (joined != kNotFound) {
                if (fibers_[joined].status != FiberRecord::Status::done) return false;
                const Value record = arena_.get(fibers_[joined].results);
                std::vector<Value> results = unpack(record, where_);
                const bool ok = table_of(record) != nullptr &&
                                table_of(record)->raw_get(Value("ok")).truthy();
                if (!ok) results.insert(results.begin(), Value(false));
                wake(index, std::span<const Value>(results.data(), results.size()));
                woken[index] = true;
                return true;
            }
            if (status_of(state_, target, where_) == "dead") {
                wake(index, {});
                woken[index] = true;
                return true;
            }
            wake(index, {Value(false), Value("join: fiber is not scheduled in this run")});
            woken[index] = true;
            return true;
        }
        case FiberRecord::Op::none:
            return false;
        }
        return false;
    }

    bool advance_poll(std::size_t index, std::vector<bool>& woken) {
        FiberRecord& fiber = fibers_[index];
        const std::vector<Value> ops = read_ops(arena_.get(fiber.ops), where_, "csp.poll");
        for (std::size_t i = 0; i < ops.size(); ++i) {
            const OpSpec spec = parse_op(ops[i], where_, "csp.poll");
            const std::int64_t op_index = static_cast<std::int64_t>(i + 1);
            ChannelInfo info = read_channel(spec.channel, where_, "csp.poll", 1);
            if (spec.recv) {
                if (info.count > 0) {
                    Value value;
                    buffer_pop(info, value, where_);
                    wake(index, {Value(op_index), value, Value(true)});
                    woken[index] = true;
                    return true;
                }
                if (info.closed) {
                    wake(index, {Value(op_index), Value(), Value(false)});
                    woken[index] = true;
                    return true;
                }
                if (info.capacity == 0) {
                    const Wait sender = find_send_wait(spec.channel, index, woken);
                    if (sender.valid) {
                        complete_send(sender, woken);
                        wake(index, {Value(op_index), sender.value, Value(true)});
                        woken[index] = true;
                        return true;
                    }
                }
            } else {
                if (info.closed) {
                    wake(index, {Value(op_index), Value(false), Value("closed")});
                    woken[index] = true;
                    return true;
                }
                if (info.capacity > 0 && info.count < info.capacity) {
                    buffer_push(state_, info, spec.value, where_);
                    wake(index, {Value(op_index), Value(true)});
                    woken[index] = true;
                    return true;
                }
                if (info.capacity == 0) {
                    const Wait receiver = find_recv_wait(spec.channel, index, woken);
                    if (receiver.valid) {
                        complete_recv(receiver, spec.value, woken);
                        wake(index, {Value(op_index), Value(true)});
                        woken[index] = true;
                        return true;
                    }
                }
            }
        }
        return false;
    }

    Wait find_send_wait(const Value& channel, std::size_t exclude,
                        const std::vector<bool>& woken) {
        for (std::size_t i = 0; i < fibers_.size(); ++i) {
            if (i == exclude || woken[i] || fibers_[i].status != FiberRecord::Status::blocked)
                continue;
            if (fibers_[i].op == FiberRecord::Op::send &&
                same_channel(arena_.get(fibers_[i].channel), channel)) {
                Wait wait;
                wait.valid = true;
                wait.fiber = i;
                wait.op_index = 0;
                wait.value = arena_.get(fibers_[i].value);
                return wait;
            }
            if (fibers_[i].op == FiberRecord::Op::poll) {
                const std::vector<Value> ops =
                    read_ops(arena_.get(fibers_[i].ops), where_, "csp.poll");
                for (std::size_t k = 0; k < ops.size(); ++k) {
                    const OpSpec spec = parse_op(ops[k], where_, "csp.poll");
                    if (!spec.recv && same_channel(spec.channel, channel)) {
                        Wait wait;
                        wait.valid = true;
                        wait.fiber = i;
                        wait.op_index = k + 1;
                        wait.value = spec.value;
                        return wait;
                    }
                }
            }
        }
        return Wait{};
    }

    Wait find_recv_wait(const Value& channel, std::size_t exclude,
                        const std::vector<bool>& woken) {
        for (std::size_t i = 0; i < fibers_.size(); ++i) {
            if (i == exclude || woken[i] || fibers_[i].status != FiberRecord::Status::blocked)
                continue;
            if (fibers_[i].op == FiberRecord::Op::recv &&
                same_channel(arena_.get(fibers_[i].channel), channel)) {
                Wait wait;
                wait.valid = true;
                wait.fiber = i;
                wait.op_index = 0;
                return wait;
            }
            if (fibers_[i].op == FiberRecord::Op::poll) {
                const std::vector<Value> ops =
                    read_ops(arena_.get(fibers_[i].ops), where_, "csp.poll");
                for (std::size_t k = 0; k < ops.size(); ++k) {
                    const OpSpec spec = parse_op(ops[k], where_, "csp.poll");
                    if (spec.recv && same_channel(spec.channel, channel)) {
                        Wait wait;
                        wait.valid = true;
                        wait.fiber = i;
                        wait.op_index = k + 1;
                        return wait;
                    }
                }
            }
        }
        return Wait{};
    }

    void complete_send(const Wait& wait, std::vector<bool>& woken) {
        woken[wait.fiber] = true;
        if (wait.op_index == 0) {
            wake(wait.fiber, {Value(true)});
        } else {
            wake(wait.fiber, {Value(static_cast<std::int64_t>(wait.op_index)), Value(true)});
        }
    }

    void complete_recv(const Wait& wait, const Value& value, std::vector<bool>& woken) {
        woken[wait.fiber] = true;
        if (wait.op_index == 0) {
            wake(wait.fiber, {value, Value(true)});
        } else {
            wake(wait.fiber, {Value(static_cast<std::int64_t>(wait.op_index)), value,
                              Value(true)});
        }
    }

    static constexpr std::size_t kNotFound = static_cast<std::size_t>(-1);

    std::size_t find_fiber(const Value& thread) const {
        for (std::size_t i = 0; i < fibers_.size(); ++i)
            if (same_channel(arena_.get(fibers_[i].thread), thread)) return i;
        return kNotFound;
    }

    State& state_;
    Span where_;
    Arena arena_;
    std::deque<FiberRecord> fibers_{};
    std::deque<std::size_t> runnable_{};
    std::size_t max_fibers_ = 1;
    std::size_t max_steps_ = 1;
};

}  // namespace detail

// ---------------------------------------------------------------------------
// Reusable C++ API (functools and other cooperative callers)
// ---------------------------------------------------------------------------

/// One cooperative call: a Lua function value and its arguments.
struct Call {
    Value function{};
    std::vector<Value> args{};
};

/// Runs every call as a cooperative fiber on the attached VM and returns a Lua
/// table whose entry `i` is a result record for call `i`: `ok` is true on
/// success and `n` is the exact result count (entries 1..n hold the values); a
/// failed call has `ok=false` and its error value at index 1. Requires an
/// attached VM (coroutine and table seams); raises `ErrorKind::unsupported`
/// otherwise. The returned table is an ordinary heap value, so the caller must
/// root it before triggering a collection.
inline Value run_calls(State& state, std::span<const Call> calls, Span where) {
    detail::Scheduler scheduler(state, where);
    for (const Call& call : calls) {
        if (!is_function(call.function))
            stdlib::detail::type_error(where, "csp.run_calls", 1, "function",
                                       call.function.type());
        scheduler.spawn(call.function, std::span<const Value>(call.args.data(), call.args.size()));
    }
    return scheduler.run();
}

/// Convenience for `functools.map`-style parallel work: calls `function(item)`
/// once per item as cooperative fibers and returns a packed table of the first
/// result of each call (nil when a call returns nothing). As with `run_calls`,
/// root the returned table before triggering GC.
inline Value parallel_map(State& state, const Value& function, std::span<const Value> items,
                          Span where) {
    std::vector<Call> calls;
    calls.reserve(items.size());
    for (const Value& item : items) calls.push_back(Call{function, {item}});
    return run_calls(state, calls, where);
}

namespace detail {

/// `functools.pmap`/`pmap_unordered` seam. The frozen contract is
/// `(fn, list, workers, ordered) -> exactly one packed list of first results`.
/// Lua callbacks are invoked as cooperative fibers on the one attached VM;
/// `workers` is accepted for contract compatibility and is not an OS-thread
/// count, and `ordered` cannot be observed because the scheduler runs fibers
/// in deterministic input order. The first failed call propagates its exact
/// Lua error value.
inline ValueList parallel_map_seam(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "csp.parallel_map";
    const Value& function = arg(args, 0);
    if (!is_function(function))
        stdlib::detail::type_error(where, name, 1, "function", function.type());
    const Value& list = arg(args, 1);
    Table* table = table_of(list);
    if (table == nullptr)
        stdlib::detail::type_error(where, name, 2, "table", list.type());
    if (args.size() > 2 && !args[2].is_nil()) {
        const Number workers = value_tonumber(args[2]);
        if (workers.is_none())
            stdlib::detail::type_error(where, name, 3, "number", args[2].type());
        if (workers.is_integer() && workers.integer < 0)
            stdlib::detail::arg_error(where, name, 3,
                                      "worker count must be non-negative");
    }
    std::int64_t count = int_field(*table, "n", -1);
    if (count < 0) count = static_cast<std::int64_t>(table->raw_len(where));
    if (count < 0 || static_cast<std::uint64_t>(count) > state.limits().instructions ||
        static_cast<std::uint64_t>(count) > ValueList::max_results)
        raise(ErrorKind::limit, where, "csp.parallel_map: list length exceeds limit");
    std::vector<Call> calls;
    calls.reserve(static_cast<std::size_t>(count));
    for (std::int64_t i = 1; i <= count; ++i)
        calls.push_back(Call{function, {table->raw_get_int(i)}});
    const Value per_call =
        run_calls(state, std::span<const Call>(calls.data(), calls.size()), where);
    Table* records = table_of(per_call);
    Value out = new_table(state, where);
    Table* packed = table_of(out);
    packed->raw_set(Value("n"), Value(count), where);
    for (std::int64_t i = 1; i <= count; ++i) {
        const Value record = records->raw_get_int(i);
        Table* entry = table_of(record);
        if (entry == nullptr) continue;
        const bool ok = entry->raw_get(Value("ok")).truthy();
        if (!ok) throw LuaError(where, entry->raw_get_int(1));
        const Value n_value = entry->raw_get(Value("n"));
        const std::int64_t* n = n_value.as_integer();
        if (n != nullptr && *n > 0) {
            const Value first = entry->raw_get_int(1);
            if (!first.is_nil()) packed->raw_set_int(i, first, where);
        }
    }
    return ValueList{out};
}

}  // namespace detail

// ---------------------------------------------------------------------------
// Lua-facing functions
// ---------------------------------------------------------------------------

inline ResultList channel(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "csp.channel";
    std::int64_t capacity = 0;
    if (args.size() > 0 && !args[0].is_nil()) {
        const Number number = value_tonumber(args[0]);
        if (number.is_none())
            stdlib::detail::type_error(where, name, 1, "number", args[0].type());
        if (number.is_integer()) {
            capacity = number.integer;
        } else {
            std::int64_t converted = 0;
            if (!float_to_integer(number.real, converted))
                stdlib::detail::arg_error(where, name, 1,
                                          "capacity has no integer representation");
            capacity = converted;
        }
    }
    if (capacity < 0)
        stdlib::detail::arg_error(where, name, 1, "capacity must be non-negative");
    if (static_cast<std::uint64_t>(capacity) > detail::max_capacity(state))
        raise(ErrorKind::limit, where, "csp.channel: capacity exceeds the state limit");
    return {detail::make_channel(state, capacity, where)};
}

inline ResultList send(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "csp.send";
    detail::ChannelInfo info = detail::read_channel(detail::arg(args, 0), where, name, 1);
    const Value& value = detail::arg(args, 1);
    if (info.closed) return {Value(false), Value("closed")};
    if (info.capacity > 0 && info.count < info.capacity) {
        detail::buffer_push(state, info, value, where);
        return {Value(true)};
    }
    if (!detail::in_fiber(state, where))
        detail::would_block(where, name, "send");
    const std::array<Value, 4> block{{Value(detail::kBlockMarker), Value("send"),
                                      detail::arg(args, 0), value}};
    (void)coroutine_yield(state, block.data(), block.size());
    return {};
}

inline ResultList recv(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "csp.recv";
    detail::ChannelInfo info = detail::read_channel(detail::arg(args, 0), where, name, 1);
    if (info.count > 0) {
        Value value;
        detail::buffer_pop(info, value, where);
        return {value, Value(true)};
    }
    if (info.closed) return {Value(), Value(false)};
    if (!detail::in_fiber(state, where))
        detail::would_block(where, name, "recv");
    const std::array<Value, 3> block{{Value(detail::kBlockMarker), Value("recv"),
                                      detail::arg(args, 0)}};
    (void)coroutine_yield(state, block.data(), block.size());
    return {};
}

inline ResultList try_send(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "csp.try_send";
    detail::ChannelInfo info = detail::read_channel(detail::arg(args, 0), where, name, 1);
    if (info.closed) return {Value(false), Value("closed")};
    if (info.capacity > 0 && info.count < info.capacity) {
        detail::buffer_push(state, info, detail::arg(args, 1), where);
        return {Value(true)};
    }
    return {Value(false)};
}

inline ResultList try_recv(State& state, std::span<const Value> args, Span where) {
    (void)state;
    constexpr std::string_view name = "csp.try_recv";
    detail::ChannelInfo info = detail::read_channel(detail::arg(args, 0), where, name, 1);
    if (info.count > 0) {
        Value value;
        detail::buffer_pop(info, value, where);
        return {value, Value(true)};
    }
    return {Value(), Value(false)};
}

inline ResultList close(State& state, std::span<const Value> args, Span where) {
    (void)state;
    constexpr std::string_view name = "csp.close";
    detail::ChannelInfo info = detail::read_channel(detail::arg(args, 0), where, name, 1);
    if (info.closed) return {Value(false)};
    info.closed = true;
    detail::write_channel(info, where);
    return {Value(true)};
}

inline ResultList is_closed(State& state, std::span<const Value> args, Span where) {
    (void)state;
    constexpr std::string_view name = "csp.is_closed";
    const detail::ChannelInfo info =
        detail::read_channel(detail::arg(args, 0), where, name, 1);
    return {Value(info.closed)};
}

inline ResultList poll(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "csp.poll";
    const Value& ops_value = detail::arg(args, 0);
    const std::vector<Value> ops = detail::read_ops(ops_value, where, name);
    bool use_default = false;
    if (args.size() > 1 && !args[1].is_nil()) {
        if (const bool* flag = args[1].as_boolean()) {
            use_default = *flag;
        } else if (Table* options = table_of(args[1])) {
            use_default = options->raw_get(Value("default")).truthy();
        } else {
            stdlib::detail::type_error(where, name, 2, "table or boolean", args[1].type());
        }
    }
    if (ops.empty() && !use_default)
        stdlib::detail::arg_error(where, name, 1,
                                  "poll needs at least one operation or a default");
    // Inside a fiber a blocking poll always defers to the scheduler, even when a
    // buffered channel already has a value. The scheduler sees blocked senders
    // and receivers as ready cases too, so a poll cannot starve a fiber that is
    // already waiting on an earlier operation. A poll with a default never
    // yields, and a poll outside a fiber must answer immediately or fail.
    const bool defer = !use_default && detail::in_fiber(state, where);
    if (!defer) {
        for (std::size_t i = 0; i < ops.size(); ++i) {
            const detail::OpSpec spec = detail::parse_op(ops[i], where, name);
            detail::ChannelInfo info = detail::read_channel(spec.channel, where, name, 1);
            const std::int64_t index = static_cast<std::int64_t>(i + 1);
            if (spec.recv) {
                if (info.count > 0) {
                    Value value;
                    detail::buffer_pop(info, value, where);
                    return {Value(index), value, Value(true)};
                }
                if (info.closed) return {Value(index), Value(), Value(false)};
            } else {
                if (info.closed) return {Value(index), Value(false), Value("closed")};
                if (info.capacity > 0 && info.count < info.capacity) {
                    detail::buffer_push(state, info, spec.value, where);
                    return {Value(index), Value(true)};
                }
            }
        }
    }
    if (use_default) return {Value(std::int64_t{0})};
    if (!detail::in_fiber(state, where))
        detail::would_block(where, name, "poll");
    const std::array<Value, 3> block{{Value(detail::kBlockMarker), Value("poll"), ops_value}};
    (void)coroutine_yield(state, block.data(), block.size());
    return {};
}

inline ResultList run(State& state, std::span<const Value> args, Span where) {
    detail::Scheduler scheduler(state, where);
    for (const Value& value : args) scheduler.spawn(value, std::span<const Value>());
    return {scheduler.run()};
}

inline ResultList spawn(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "csp.spawn";
    const Value& function = detail::arg(args, 0);
    if (!is_function(function))
        stdlib::detail::type_error(where, name, 1, "function", function.type());
    if (!detail::in_fiber(state, where))
        raise(ErrorKind::runtime, where,
              "csp.spawn: spawn requires a running fiber; use csp.run");
    std::span<const Value> rest;
    if (args.size() > 1)
        rest = std::span<const Value>(args.data() + 1, args.size() - 1);
    const Value packed = detail::pack(state, rest, where);
    const std::array<Value, 4> block{{Value(detail::kBlockMarker), Value("spawn"), function,
                                      packed}};
    (void)coroutine_yield(state, block.data(), block.size());
    return {};
}

inline ResultList join(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "csp.join";
    const Value& thread = detail::arg(args, 0);
    if (!is_thread(thread))
        stdlib::detail::type_error(where, name, 1, "thread", thread.type());
    if (!detail::in_fiber(state, where)) {
        if (detail::status_of(state, thread, where) == "dead") return {};
        raise(ErrorKind::runtime, where,
              "csp.join: join requires a running fiber; use csp.run");
    }
    const std::array<Value, 3> block{{Value(detail::kBlockMarker), Value("join"), thread}};
    (void)coroutine_yield(state, block.data(), block.size());
    return {};
}

inline ResultList yield(State& state, std::span<const Value> args, Span where) {
    if (!detail::in_fiber(state, where))
        raise(ErrorKind::runtime, where,
              "csp.yield: yield requires a running fiber; use csp.run");
    (void)coroutine_yield(state, args.data(), args.size());
    return {};
}

inline ResultList status(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "csp.status";
    const Value& thread = detail::arg(args, 0);
    if (!is_thread(thread))
        stdlib::detail::type_error(where, name, 1, "thread", thread.type());
    return {Value(detail::status_of(state, thread, where))};
}

inline constexpr std::string_view kNames[] = {
    "csp.channel", "csp.close", "csp.is_closed", "csp.join", "csp.poll",
    "csp.recv",    "csp.run",   "csp.send",      "csp.spawn", "csp.status",
    "csp.try_recv", "csp.try_send", "csp.yield",
};

inline bool dispatch(std::string_view name, State& state, std::span<const Value> args,
                     Span where, ResultList& out) {
    if (name == "csp.channel") out = channel(state, args, where);
    else if (name == "csp.close") out = close(state, args, where);
    else if (name == "csp.is_closed") out = is_closed(state, args, where);
    else if (name == "csp.join") out = join(state, args, where);
    else if (name == "csp.poll") out = poll(state, args, where);
    else if (name == "csp.recv") out = recv(state, args, where);
    else if (name == "csp.run") out = run(state, args, where);
    else if (name == "csp.send") out = send(state, args, where);
    else if (name == "csp.spawn") out = spawn(state, args, where);
    else if (name == "csp.status") out = status(state, args, where);
    else if (name == "csp.try_recv") out = try_recv(state, args, where);
    else if (name == "csp.try_send") out = try_send(state, args, where);
    else if (name == "csp.yield") out = yield(state, args, where);
    else return false;
    return true;
}

namespace detail {

template <std::size_t Index>
Value adapter(State& state, std::span<const Value> args, Span where) {
    ResultList out;
    if (!dispatch(kNames[Index], state, args, where, out))
        throw Error(where, "unknown csp function");
    return out.empty() ? Value() : out[0];
}

template <std::size_t Index>
ValueList multi_adapter(State& state, std::span<const Value> args, Span where) {
    ResultList out;
    if (!dispatch(kNames[Index], state, args, where, out))
        throw Error(where, "unknown csp function");
    return ValueList(std::move(out));
}

template <std::size_t... Index>
constexpr std::array<NativeFn, sizeof...(Index)> make_adapters(std::index_sequence<Index...>) {
    return {{&adapter<Index>...}};
}

template <std::size_t... Index>
constexpr std::array<NativeMultiFn, sizeof...(Index)> make_multi_adapters(
    std::index_sequence<Index...>) {
    return {{&multi_adapter<Index>...}};
}

inline constexpr auto kAdapters =
    make_adapters(std::make_index_sequence<sizeof(kNames) / sizeof(kNames[0])>{});
inline constexpr auto kMultiAdapters =
    make_multi_adapters(std::make_index_sequence<sizeof(kNames) / sizeof(kNames[0])>{});

}  // namespace detail

inline std::size_t register_library(State& state) {
    std::size_t added = 0;
    for (std::size_t i = 0; i < sizeof(kNames) / sizeof(kNames[0]); ++i) {
        if (state.register_function(kNames[i], detail::kAdapters[i])) ++added;
        state.register_multi_function(kNames[i], detail::kMultiAdapters[i]);
    }
    state.register_multi_function("__ccamr.csp.parallel_map", &detail::parallel_map_seam);
    return added;
}

}  // namespace ccamr::stdlib::csp
