#pragma once
#include "bytecode.hpp"
#include "state.hpp"
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace ccamr {
/// Embedding status. `ok` is the only success value; every other value means
/// the requested operation did not complete and `EmbedResult::message` is set.
enum class Status { ok, compile_error, runtime_error, limit_exceeded, unsupported, invalid_argument, out_of_memory };

inline const char* status_name(Status status) noexcept {
    switch (status) {
    case Status::ok: return "ok";
    case Status::compile_error: return "compile_error";
    case Status::runtime_error: return "runtime_error";
    case Status::limit_exceeded: return "limit_exceeded";
    case Status::unsupported: return "unsupported";
    case Status::invalid_argument: return "invalid_argument";
    case Status::out_of_memory: return "out_of_memory";
    }
    return "runtime_error";
}

inline Status status_from_kind(ErrorKind kind) noexcept {
    switch (kind) {
    case ErrorKind::compile: return Status::compile_error;
    case ErrorKind::runtime: return Status::runtime_error;
    case ErrorKind::limit: return Status::limit_exceeded;
    case ErrorKind::unsupported: return Status::unsupported;
    case ErrorKind::out_of_memory: return Status::out_of_memory;
    case ErrorKind::invalid_argument: return Status::invalid_argument;
    }
    return Status::runtime_error;
}

inline Status status_from_protected(const ProtectedResult& result) noexcept {
    return result.ok ? Status::ok : status_from_kind(result.kind);
}

/// Result of an embedding operation: no exceptions escape, and both a message
/// and a source span are always available for failures.
struct EmbedResult {
    Status status = Status::ok;
    Value value{};
    std::string message{};
    Span span{};

    bool ok() const noexcept { return status == Status::ok; }
    explicit operator bool() const noexcept { return ok(); }
    const char* status_text() const noexcept { return status_name(status); }
};

namespace embed_detail {
/// Frontend/compiler errors are plain `Error`s, so a resource-limit failure is
/// recognised by its documented suffix. Frontends that raise tagged
/// `StateError`s bypass this heuristic.
inline Status classify_plain_error(const Error& error) {
    const std::string_view message = error.what();
    constexpr std::string_view suffix = "limit exceeded";
    if (message.size() >= suffix.size() &&
        message.compare(message.size() - suffix.size(), suffix.size(), suffix) == 0) {
        return Status::limit_exceeded;
    }
    // Frontends report resource bounds as "... exceeds Limits::<field>".
    if (message.find("exceeds Limits") != std::string_view::npos ||
        message.find("limit") != std::string_view::npos) {
        return Status::limit_exceeded;
    }
    return Status::compile_error;
}

/// Rejects programs whose static footprint exceeds the state's `Limits`
/// before any execution starts.
inline Status check_program(const Program& program, const Limits& limits, EmbedResult& out) {
    std::size_t instructions = 0;
    std::size_t locals = 0;
    std::size_t constants = 0;
    for (const Prototype& function : program.functions) {
        instructions += function.code.size();
        locals += function.slots.size();
        constants += function.constants.size();
    }
    if (instructions > limits.instructions) {
        out.status = Status::limit_exceeded;
        out.message = "program exceeds instruction limit";
        return out.status;
    }
    if (locals > limits.locals) {
        out.status = Status::limit_exceeded;
        out.message = "program exceeds local limit";
        return out.status;
    }
    if (constants > limits.tokens) {
        out.status = Status::limit_exceeded;
        out.message = "program exceeds constant limit";
        return out.status;
    }
    return Status::ok;
}
inline EmbedResult from_protected(ProtectedResult&& result) {
    EmbedResult out;
    out.status = status_from_protected(result);
    out.message = std::move(result.message);
    out.span = result.where;
    if (result.ok) out.value = std::move(result.value);
    return out;
}
/// Object identities only live as long as the executing machine's heap.
/// `state_execute` destroys that heap before returning, so a retained object
/// would be a dangling pointer: object results decay to nil instead. Handles
/// are therefore only valid *during* a native call. (The C++ VM facade has an
/// owning alternative, `run_retained`/`ExecResult` in `vm.hpp`; `EmbedResult`
/// deliberately keeps its own frozen `Value` transport and does not expose it.)
inline Value retain_result(const Value& value) {
    return std::holds_alternative<Object*>(value.storage()) || value.as_light_userdata()
               ? Value{} : value;
}

inline EmbedResult from_error(const Error& error, Status status) {
    EmbedResult out;
    out.status = status;
    out.message = error.what();
    out.span = error.where();
    return out;
}
}

/// Compiles `source` with the state's limits and type-checking option.
/// Reports frontend failures as statuses.
inline EmbedResult compile_source(State& state, std::string_view source, Program& program) {
    EmbedResult out;
    if (source.size() > state.limits().source_bytes) {
        out.status = Status::limit_exceeded;
        out.message = "source exceeds byte limit";
        return out;
    }
    try {
        program = bytecode_detail::compile_source(source, state.limits(), state.options().check_types);
    } catch (const StateError& error) {
        return embed_detail::from_error(error, status_from_kind(error.kind()));
    } catch (const typing::CheckError& error) {
        return embed_detail::from_error(error, Status::compile_error);
    } catch (const Error& error) {
        return embed_detail::from_error(error, embed_detail::classify_plain_error(error));
    } catch (const std::bad_alloc&) {
        out.status = Status::out_of_memory;
        out.message = "out of memory while compiling";
        return out;
    }
    return out;
}

/// Executes `program` through the frozen VM seam `state_execute`. Requires the
/// VM owner's definition of that seam to be linked in.
inline EmbedResult execute(State& state, const Program& program) {
    EmbedResult check;
    if (embed_detail::check_program(program, state.limits(), check) != Status::ok) return check;
    return embed_detail::from_protected(run_protected(state, [&state, &program] { return state_execute(state, program); }, Span{}));
}

/// Same validation and error policy as `execute`, but with a caller-supplied
/// executor. Lets callers (and tests) supply their own program runner without
/// linking the VM, without changing the error surface.
template <class Executor>
EmbedResult execute_with(State& state, const Program& program, Executor&& executor) {
    EmbedResult check;
    if (embed_detail::check_program(program, state.limits(), check) != Status::ok) return check;
    return embed_detail::from_protected(
        run_protected(state, [&executor, &program] { return std::forward<Executor>(executor)(program); }, Span{}));
}

/// Compiles and executes `source` through the frozen VM seam.
inline EmbedResult eval(State& state, std::string_view source) {
    Program program;
    EmbedResult compiled = compile_source(state, source, program);
    if (!compiled.ok()) return compiled;
    return execute(state, program);
}

/// Compiles and executes `source` with a caller-supplied executor.
template <class Executor>
EmbedResult eval_with(State& state, std::string_view source, Executor&& executor) {
    Program program;
    EmbedResult compiled = compile_source(state, source, program);
    if (!compiled.ok()) return compiled;
    return execute_with(state, program, std::forward<Executor>(executor));
}

/// Calls a native function under the protected-call seam.
inline EmbedResult call(State& state, NativeFn fn, const Value* args, std::size_t count, Span where = {}) {
    return embed_detail::from_protected(run_protected(state, fn, args, count, where));
}

/// Runs an arbitrary callable returning `Value` under the protected-call seam.
template <class Callable>
EmbedResult call(State& state, Callable&& callable, Span where = {}) {
    return embed_detail::from_protected(run_protected(state, std::forward<Callable>(callable), where));
}

/// A caller-owned handle over one isolated `State`.
///
/// Lifecycle: `open` allocates a state, `close` destroys it, and every
/// operation on a closed engine returns `Status::invalid_argument` instead of
/// dereferencing a destroyed state. Engines are neither copyable nor movable
/// while an operation is in flight.
class Engine {
public:
    /// Opens a state with default options. Allocation failure yields a closed
    /// engine; use `ccamr::open` for a noexcept factory.
    Engine() : state_(make_state(StateOptions{})) {}
    explicit Engine(StateOptions options) : state_(make_state(std::move(options))) {}
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;
    Engine(Engine&&) = delete;
    Engine& operator=(Engine&&) = delete;
    ~Engine() = default;

    bool is_open() const noexcept { return state_ != nullptr; }
    State* state() noexcept { return state_.get(); }
    const State* state() const noexcept { return state_.get(); }

    /// Releases every per-state resource. Safe to call twice.
    void close() noexcept {
        state_.reset();
        last_value_ = Value{};
        message_.clear();
        span_ = Span{};
        status_ = Status::ok;
    }

    // --- policy -------------------------------------------------------
    const Limits& limits() const noexcept { return state_ ? state_->limits() : default_limits_; }
    EmbedResult set_limits(Limits limits) {
        if (!state_) return closed();
        state_->set_limits(limits);
        return EmbedResult{};
    }
    const HostCapabilities& capabilities() const noexcept {
        return state_ ? state_->capabilities() : default_capabilities_;
    }
    EmbedResult set_capabilities(HostCapabilities capabilities) {
        if (!state_) return closed();
        state_->set_capabilities(capabilities);
        return EmbedResult{};
    }
    std::size_t heap_budget() const noexcept { return state_ ? state_->heap_budget() : 0; }
    EmbedResult set_heap_budget(std::size_t bytes) {
        if (!state_) return closed();
        state_->set_heap_budget(bytes);
        return EmbedResult{};
    }
    AllocationStats allocation_stats() const noexcept { return state_ ? state_->account().stats() : AllocationStats{}; }

    // --- globals and registry ----------------------------------------
    EmbedResult set_global(std::string_view name, Value value) {
        if (!state_) return closed();
        if (name.empty()) return invalid("global name must not be empty");
        if (!state_->set_global(name, std::move(value))) return limit("global storage limit reached");
        return EmbedResult{};
    }
    Value get_global(std::string_view name) const {
        return state_ ? state_->get_global(name) : Value{};
    }
    bool has_global(std::string_view name) const { return state_ && state_->has_global(name); }
    EmbedResult clear_global(std::string_view name) {
        if (!state_) return closed();
        if (!state_->clear_global(name)) return invalid("global is not set");
        return EmbedResult{};
    }
    /// Handle of this state's globals table (nil until the object model
    /// attaches one). Callers must not cache it across `close`.
    Value globals() const noexcept { return state_ ? state_->globals() : Value{}; }

    EmbedResult register_function(std::string_view name, NativeFn fn) {
        if (!state_) return closed();
        if (name.empty() || fn == nullptr) return invalid("native function name and pointer are required");
        if (!state_->register_function(name, fn)) return invalid("native function already registered");
        return EmbedResult{};
    }
    const NativeFn* find_function(std::string_view name) const {
        return state_ ? state_->find_function(name) : nullptr;
    }
    EmbedResult register_value(std::string_view name, Value value) {
        if (!state_) return closed();
        if (!state_->register_value(name, std::move(value))) return limit("registry storage limit reached");
        return EmbedResult{};
    }
    const Value* find_value(std::string_view name) const {
        return state_ ? state_->find_value(name) : nullptr;
    }
    std::size_t registry_size() const noexcept { return state_ ? state_->registry_size() : 0; }

    // --- execution ----------------------------------------------------
    /// Compiles `source` into `program` with this state's limits and reports
    /// frontend failures without executing anything.
    EmbedResult compile(std::string_view source, Program& program) {
        if (!state_) return closed();
        return track(compile_source(*state_, source, program));
    }
    EmbedResult execute(const Program& program) {
        if (!state_) return closed();
        return track(ccamr::execute(*state_, program));
    }
    template <class Executor>
    EmbedResult execute_with(const Program& program, Executor&& executor) {
        if (!state_) return closed();
        return track(ccamr::execute_with(*state_, program, std::forward<Executor>(executor)));
    }
    EmbedResult eval(std::string_view source) {
        if (!state_) return closed();
        return track(ccamr::eval(*state_, source));
    }
    template <class Executor>
    EmbedResult eval_with(std::string_view source, Executor&& executor) {
        if (!state_) return closed();
        return track(ccamr::eval_with(*state_, source, std::forward<Executor>(executor)));
    }
    EmbedResult call(NativeFn fn, const Value* args, std::size_t count, Span where = {}) {
        if (!state_) return closed();
        return track(ccamr::call(*state_, fn, args, count, where));
    }
    template <class Callable>
    EmbedResult call(Callable&& callable, Span where = {}) {
        if (!state_) return closed();
        return track(ccamr::call(*state_, std::forward<Callable>(callable), where));
    }

    // --- error observability -----------------------------------------
    EmbedResult last_result() const {
        EmbedResult out;
        out.status = status_;
        out.message = message_;
        out.span = span_;
        return out;
    }
    Status last_status() const noexcept { return status_; }
    /// Records a failure observed outside the engine (for example by a C ABI
    /// wrapper or a host callback) so `last_result()`/`error_message()` stay
    /// authoritative for the next `ccamr_error`-style query.
    void record_failure(Status status, std::string message, Span where = {}) {
        status_ = status;
        message_ = std::move(message);
        span_ = where;
        last_value_ = Value{};
    }
    /// Value produced by the last successful `compile`/`execute`/`eval` (nil
    /// for operations that produce no value). `return a, b` transports `a`.
    const Value& last_value() const noexcept { return last_value_; }
    const std::string& error_message() const noexcept { return message_; }
    Span error_span() const noexcept { return span_; }

private:
    static std::unique_ptr<State> make_state(StateOptions options) {
        try {
            return std::make_unique<State>(std::move(options));
        } catch (...) {
            return nullptr;
        }
    }
    EmbedResult closed() {
        return invalid("state is closed");
    }
    EmbedResult invalid(const char* message) {
        EmbedResult out;
        out.status = Status::invalid_argument;
        out.message = message;
        span_ = out.span;
        status_ = out.status;
        message_ = out.message;
        return out;
    }
    EmbedResult limit(const char* message) {
        EmbedResult out;
        out.status = Status::limit_exceeded;
        out.message = message;
        span_ = out.span;
        status_ = out.status;
        message_ = out.message;
        return out;
    }
    EmbedResult track(EmbedResult result) {
        last_value_ = embed_detail::retain_result(result.value);
        status_ = result.status;
        message_ = result.message;
        span_ = result.span;
        return result;
    }

    std::unique_ptr<State> state_{};
    Status status_ = Status::ok;
    Value last_value_{};
    std::string message_{};
    Span span_{};
    Limits default_limits_{};
    HostCapabilities default_capabilities_{};
};

/// Allocates an engine. Never throws: allocation failure yields a closed
/// engine, which reports `invalid_argument` on use.
inline std::unique_ptr<Engine> open(StateOptions options = {}) {
    try {
        return std::make_unique<Engine>(std::move(options));
    } catch (...) {
        return nullptr;
    }
}
}
