#pragma once
/// @file vm.hpp
/// @implstring Reference interpreter for verified CCAMR bytecode (completion
/// phase 3/4 execution). It is the correctness oracle for later backends: no
/// host C recursion for ordinary calls or tail calls, explicit slot files,
/// shared upvalue cells, open multi-result lists, defensive operand checks on
/// top of `verify(Program)`, instruction/frame/slot budgets and a per-machine
/// GC heap with registered roots. It is not a sandbox and not a VMWeave VM.
/// Lua `pcall`/`xpcall` are a VM seam (`Machine::protected_call`): every caught
/// failure becomes the exact Lua error value and the frame stack, GC roots and
/// native nesting are restored. Yields across that seam are refused explicitly.
/// Coroutines are cooperative machines over the same frame vector: `resume`
/// delivers the full result list, `wrap` forwards errors unchanged, `status`
/// distinguishes running/normal/suspended/dead, `close` runs `__close`, and each
/// coroutine has its own instruction/stack budget and rooted stack. Normative
/// opcode and coroutine semantics, divergences: docs/vm.md.
#include "bytecode.hpp"
#include "callframe.hpp"
#include "gc.hpp"
#include "host_policy.hpp"
#include "object.hpp"
#include "state.hpp"
#include "stdlib.hpp"
#include "stdlib_coroutine.hpp"
#include "stdlib_debug.hpp"
#include "stdlib_io.hpp"
#include "stdlib_os.hpp"
#include "stdlib_package.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <exception>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ccamr {

/// The executing VM's collector for `collectgarbage`/`gc_control`. Declared in
/// `state.hpp` (the seam pattern) and defined here because only the VM owns a
/// `GcHeap`.
inline GcHeap& gc_heap_of(State& state) {
    GcHeap* heap = state.gc_heap();
    if (heap == nullptr)
        raise(ErrorKind::runtime, Span{},
              "no collector is attached to this State (no running VM)");
    return *heap;
}

namespace stdlib {

/// Auto-registration used by `ccamr::run`, `VM::execute` and `state_execute`:
/// every pure and host library lands in the shared `LibraryRegistry`, so `io`,
/// `os`, `package`, `coroutine` and `debug` are callable from Lua without the
/// embedder hand-calling five `register_library` functions. Idempotent per
/// state; capability checks still decide whether each host operation is
/// allowed. Explicit control remains available: call the individual
/// `register_library` functions yourselves and the extra `add` calls fail
/// harmlessly.
inline std::size_t register_standard_libraries(State& state) {
    // A marker value in the registry keeps this idempotent without global
    // state: a state is either already complete or it gets completed here.
    if (state.find_value("__ccamr.stdlib.installed") != nullptr) return 0;
    std::size_t added = register_library(state);  // base, math, string, utf8, table
    added += io::register_library(state);
    added += os::register_library(state);
    added += package::register_library(state);
    added += coroutine::register_library(state);
    added += debug::register_library(state);
    state.register_value("__ccamr.stdlib.installed", Value(std::int64_t{1}));
    return added;
}

}  // namespace stdlib

/// Suspension signal. Thrown only across interpreter frames, never across the
/// C ABI; `coroutine_resume` catches it at the coroutine boundary.
struct YieldSignal : std::exception {
    explicit YieldSignal(std::vector<Value> v) : values(std::move(v)) {}
    std::vector<Value> values{};
    const char* what() const noexcept override { return "coroutine yield"; }
};

/// One resumable protected call (`pcall`/`xpcall`) continuation. A coroutine
/// keeps a stack of these so a yield inside a protected body can suspend only
/// the protected frames: on resume the ordinary run loop continues them and
/// completes the record when its body has returned (or failed). Main-thread
/// protected calls cannot yield and keep the host-stack path.
struct ProtectedFrame {
    std::size_t base = 0;        ///< frame count where the protected body starts
    ResultSink outer_sink{};     ///< where `{ok, ...}` / `{false, err}` must go
    Value handler{};             ///< xpcall message handler (nil for pcall)
    Span where{};                ///< call-site span for the handler call
    bool is_xpcall = false;
    bool handler_phase = false;  ///< the body failed and the handler is running
    /// Body/handler results. A std::deque-owned record gives this vector a
    /// stable address, which is what `ResultSink::collect` points at.
    std::vector<Value> collected{};
};

/// Opaque coroutine record referenced by `ThreadObject::coroutine`. Owned by
/// the machine recorded in `owner`; a thread Value alone is not enough to run
/// code (the closure and its shared upvalues live in the owning machine).
struct CoroutineState {
    void* owner = nullptr;  ///< `vm_detail::Machine*`
    Value function{};
    Value thread_value{};
    bool started = false;
    bool dead = false;
    bool running = false;
    bool normal = false;  ///< resumed another coroutine and is waiting for it
    bool is_main = false; ///< the machine's main thread record
    bool function_rooted = false;
    bool pending_delivery = false;
    bool failed = false;      ///< died from an error (close reports it again)
    Value last_error{};       ///< exact Lua error value of the failure
    std::size_t frame_base = 0;     ///< frame index this coroutine started at
    std::size_t instructions = 0;   ///< per-coroutine instruction budget usage
    ResultSink pending_sink{};
    std::vector<std::unique_ptr<CallFrame>> suspended{};
    /// Live protected-call continuations (innermost last). Stable element
    /// addresses matter: a record's `collected` vector is a result sink.
    std::deque<ProtectedFrame> protections{};
};

namespace vm_detail {

/// Every metamethod event, so a name string can be mapped back to its event for
/// the `__ccamr.metamethod.get` seam.
inline constexpr MetaEvent kMetaEvents[] = {
    MetaEvent::index,   MetaEvent::newindex, MetaEvent::add,      MetaEvent::sub,
    MetaEvent::mul,     MetaEvent::mod,      MetaEvent::pow,      MetaEvent::div,
    MetaEvent::idiv,    MetaEvent::band,     MetaEvent::bor,      MetaEvent::bxor,
    MetaEvent::shl,     MetaEvent::shr,      MetaEvent::unm,      MetaEvent::bnot,
    MetaEvent::concat,  MetaEvent::len,      MetaEvent::eq,       MetaEvent::lt,
    MetaEvent::le,      MetaEvent::call,     MetaEvent::tostring, MetaEvent::name,
    MetaEvent::metatable, MetaEvent::pairs,  MetaEvent::close,    MetaEvent::gc,
    MetaEvent::mode,
};

inline bool meta_event_from_name(std::string_view name, MetaEvent& out) noexcept {
    for (const MetaEvent event : kMetaEvents) {
        if (name == metamethod_name(event)) {
            out = event;
            return true;
        }
    }
    return false;
}

/// Result of one protected call (`pcall`/`xpcall`). `ok` distinguishes success
/// from failure independently of `error`, so a `nil` error value is observable.
struct ProtectedCallOutcome {
    bool ok = true;
    std::vector<Value> results{};
    Value error{};
};

/// Host-side prototype descriptors are kept in stable deques because function
/// objects borrow a pointer to them.
class Machine final : public MetamethodHost {
public:
    Machine(State& state, const Program& program, Limits limits);
    ~Machine();

    Machine(const Machine&) = delete;
    Machine& operator=(const Machine&) = delete;

    /// Retained-execution factories. The returned machine keeps its `GcHeap`
    /// (and therefore every object it produced) alive for as long as a
    /// `shared_ptr` to it exists. `retained_owned` also owns a copy of the
    /// program *and* a freshly created `State`, so an `ExecResult` built from
    /// it is self-contained; `retained_on` borrows the caller's state, which
    /// must outlive the result.
    static std::shared_ptr<Machine> retained_owned(StateOptions options, Program program,
                                                   Limits limits);
    static std::shared_ptr<Machine> retained_on(State& state, Program program, Limits limits);

    /// Run `program.main` to completion; returns the first result or nil.
    Value execute_program();

    /// Calls `fn` on the retained machine and returns its full result list.
    /// Throws `ccamr::Error` (never a raw `LuaError`) on failure, exactly like
    /// `execute_program` at the top level. Used by `ExecResult::call`.
    std::vector<Value> retained_call_results(const Value& fn, std::span<const Value> args,
                                             Span where);

    // --- protected calls (pcall/xpcall) --------------------------------
    /// The protected-call seam: runs `fn(args)` at an unwind point, catches a
    /// Lua error value (`LuaError`), a runtime/limit/unsupported `ccamr::Error`,
    /// a thrown host value, a budget violation or a yield attempt, restores the
    /// frame stack and its GC roots, and returns either the full result list or
    /// the Lua error value. Never throws for a failure of the protected call.
    ProtectedCallOutcome protected_call(const Value& fn, std::vector<Value> args, Span where);
    /// Starts a resumable protected call inside the active coroutine: pushes a
    /// `ProtectedFrame` and the body frame, then completes it immediately if the
    /// body was a native. A yield propagates out with the record intact.
    void start_protected_call(const Value& fn, std::vector<Value> args,
                              const ResultSink& outer, Span where, bool is_xpcall,
                              const Value& handler);
    /// Completes every record whose body has returned, innermost first.
    void complete_protections();
    /// Turns the in-flight exception into a Lua error value and routes it to
    /// the innermost protected record; false when no record covers `floor`.
    bool handle_protected_failure(std::size_t floor);
    /// Applies an error value to `rec`: runs the xpcall handler or delivers
    /// `false, err` to the enclosing sink.
    void protected_failure(ProtectedFrame& rec, Value error);
    /// Converts a `LuaError` to the Lua error value a protected call returns,
    /// applying `error`'s level by walking the *live* frame chain (call this
    /// before any frames are dropped).
    Value lua_error_value(const LuaError& error) const;

    // --- coroutine support (called by the frozen seams) -----------------
    Value create_coroutine(const Value& function, Span where);
    Value resume_coroutine(const Value& thread, const Value* args, std::size_t n, Span where);
    /// Full Lua result list: `{true, results...}` or `{false, error}`.
    ValueList resume_coroutine_results(const Value& thread, const Value* args, std::size_t n,
                                       Span where);
    Value coroutine_status(const Value& thread, Span where);
    Value coroutine_running(Span where);
    /// Full `coroutine.running` list: `{thread, is_main}`.
    ValueList coroutine_running_results(Span where);
    Value coroutine_close(const Value& thread, Span where);
    /// Full `coroutine.close` list: `{true}` or `{false, error}`.
    ValueList coroutine_close_results(const Value& thread, Span where);
    Value create_wrapper(const Value& function, Span where);
    Value coroutine_isyieldable() const;
    /// True only while a non-main coroutine is executing (a yield point).
    bool in_coroutine() const noexcept {
        return active_coroutine_ != nullptr && !active_coroutine_->is_main;
    }

    // --- MetamethodHost -------------------------------------------------
    Value call(const Value& fn, std::span<const Value> args, Span where) override;
    Table* as_table(const Value& value) override;
    Value raw_metatable(const Value& value) override;
    bool raw_set_metatable(const Value& value, const Value& metatable) override;
    bool is_callable(const Value& value) const override;

    const Program& program() const noexcept { return *program_; }
    const GcHeap& heap() const noexcept { return heap_; }
    GcHeap& heap() noexcept { return heap_; }
    const State* state() const noexcept { return state_; }
    std::size_t instruction_count() const noexcept { return instructions_; }
    std::size_t max_frames() const noexcept { return max_frames_; }

private:
    friend struct CoroutineState;
    friend class ExecResult;

    /// Owned-state constructor: the machine copies `program` and owns a State.
    Machine(StateOptions options, Program program, Limits limits);
    /// Borrowed-state, owned-program constructor used by `retained_on`.
    struct OwnedProgramTag {};
    Machine(State& state, Program program, Limits limits, OwnedProgramTag);
    /// Shared constructor body for every overload above.
    void initialize();

    struct ClosureData {
        std::vector<std::shared_ptr<UpvalueCell>> cells{};
    };

    [[noreturn]] void fail(Span where, std::string message) const;
    [[noreturn]] void fail_limit(Span where, std::string message) const;
    void tick(Span where);

    Value globals_value() const noexcept { return globals_; }
    void install_globals();
    void install_coroutine_seams();
    void install_table_seams();
    void install_library_seams();
    /// Installs `{ __index = string }` as the shared metatable of every string
    /// value so method syntax works without touching the `string` table.
    void install_string_metatable();
    /// Registers the multi-result natives for every pure-library name (and the
    /// hidden iterator entry points) in `State::libraries()`.
    void register_multi_natives();
    Value make_native(NativeFn fn, std::string_view name);
    Value make_multi_native(NativeMultiFn fn, std::string_view name);
    Value make_closure(std::uint32_t proto_index, std::vector<std::shared_ptr<UpvalueCell>> cells);

    std::shared_ptr<UpvalueCell> new_cell(Value value);
    /// Ensures a cell produced by `CallFrame::capture` is registered as a GC
    /// root. A cell created while a frame is open is reachable through the
    /// frame, but after the frame returns only the closure refers to it; the
    /// collector must still trace its value. Idempotent.
    std::shared_ptr<UpvalueCell> root_cell(std::shared_ptr<UpvalueCell> cell);
    const std::vector<std::shared_ptr<UpvalueCell>>* closure_cells(const Value& fn) const;

    /// Push a frame (or invoke a native) for `fn`. Results are delivered to
    /// `sink`; native calls deliver immediately.
    void push_call(const Value& fn, std::vector<Value> args, ResultSink sink, Span where);
    void deliver(const ResultSink& sink, std::vector<Value> results);
    void write_sink(const ResultSink& sink, const std::vector<Value>& results);
    void reset_open(CallFrame& frame);
    void set_open(CallFrame& frame, std::vector<Value> values, std::uint32_t base);
    void close_frame(CallFrame& frame, std::uint32_t first, const Value& error, bool run_close);
    /// Runs the frame's `__close` handlers in reverse declaration order,
    /// continuing after a handler failure and replacing `error` with the newest
    /// failure (`failed` records that a replacement happened).
    void run_frame_closers(CallFrame& frame, Value& error, bool& failed);
    /// Unwinds every frame above `base`, running `__close` top frame first and
    /// replacing `error` when a handler raises. Always releases the frames.
    void unwind_to(std::size_t base, Value& error, bool* replaced = nullptr);
    void register_frame_roots(CallFrame& frame);
    void unregister_frame_roots(CallFrame& frame);

    std::vector<Value> call_captured(const Value& fn, std::vector<Value> args, Span where);
    /// Builds the argument vector for one CALL/METHOD/TAILCALL: the fixed range
    /// `[first, open_base)` followed by the caller's open result list, exactly
    /// as Lua adjusts an expression list whose last field is a call or vararg.
    std::vector<Value> call_arguments(CallFrame& frame, std::uint32_t first, std::uint32_t count,
                                      Span where);
    std::vector<Value> resume_coroutine_inner(CoroutineState& co, std::vector<Value> args,
                                              Span where);
    std::vector<Value> wrapper_call(CoroutineState& co, std::vector<Value> args, Span where);
    /// Runs pending `__close` handlers of a suspended coroutine (top frame
    /// first) without touching the machine's own frame stack. Returns false and
    /// `error_out` when a handler fails; always releases the stack roots.
    bool close_suspended(CoroutineState& co, const Value& handler_error, Value& error_out);
    /// Drops suspended frames and their GC roots without running handlers.
    void discard_suspended(CoroutineState& co) noexcept;
    /// Releases a dead coroutine's rooted closure reference.
    void release_coroutine_function(CoroutineState& co) noexcept;
    void run_until(std::size_t base);

    void step();
    void step_call(const Instruction& in, CallFrame& frame, Span where);
    void step_return(const Instruction& in, CallFrame& frame, Span where);
    void step_metamethod(const Instruction& in, CallFrame& frame, Span where);

    Value read_constant(const Prototype& proto, std::uint32_t index, Span where) const;
    Table& table_for(const Value& value, Span where) const;
    Value table_get(const Value& object, const Value& key, Span where, bool raw);
    void table_set(const Value& object, const Value& key, Value value, Span where, bool raw);
    void set_list(const Instruction& in, CallFrame& frame, Span where);
    Value get_field(const Value& object, const Value& key, Span where, bool raw);

    void coroutine_yield_now(std::vector<Value> values);

    /// Drops every frame above `base`, releasing its GC root ranges.
    void restore_frames(std::size_t base);
    /// `source:line: ` for a known source name; empty otherwise (no chunk name).
    std::string position_prefix(Span where) const;
    /// Resolves `error`'s positive `level` exactly like Lua 5.4: level 1 is
    /// the running instruction (the `error` call itself), level 2 its caller,
    /// and so on. A native (C) call boundary between two Lua frames occupies a
    /// level with no source, so it produces no `source:line:` prefix. Returns
    /// false when the level has no Lua source (level 0, a C boundary, or past
    /// the outermost chunk).
    bool error_level_span(std::int64_t level, Span call_where, Span& out) const;
    /// Textual form of a `LuaError` with `error`'s level prefix applied.
    std::string lua_error_message(const LuaError& error) const;
    /// Text an ordinary runtime/limit error contributes as a Lua error value.
    /// Adds the position prefix once when the chunk has a source name; VM
    /// errors (`fail`) already carry it and are left untouched.
    std::string protect_error_text(const Error& error) const;

    /// Owned backing for retained executions. Declared before `state_` and
    /// `program_` so they are destroyed after `heap_` and the destructor body
    /// has detached the heap.
    std::unique_ptr<State> owned_state_{};
    std::unique_ptr<Program> owned_program_{};
    State* state_ = nullptr;
    const Program* program_ = nullptr;
    Limits limits_{};
    GcHeap heap_{};
    /// Roots for every live frame are registered as ranges through this scope
    /// (task-2 `GcRootScope`): frame slots, varargs, closure and the open
    /// result list, for the machine's own frames and suspended coroutine
    /// frames alike. Declared after `heap_` so it is destroyed first.
    GcRootScope frame_root_scope_{heap_};
    struct FrameRootIds {
        GcHeap::RootRangeId slots = static_cast<GcHeap::RootRangeId>(-1);
        GcHeap::RootRangeId varargs = static_cast<GcHeap::RootRangeId>(-1);
        GcHeap::RootRangeId closure = static_cast<GcHeap::RootRangeId>(-1);
        GcHeap::RootRangeId open = static_cast<GcHeap::RootRangeId>(-1);
    };
    std::unordered_map<const CallFrame*, FrameRootIds> frame_root_ids_{};

    std::vector<std::unique_ptr<CallFrame>> frames_{};
    std::size_t max_frames_ = 0;
    std::size_t instructions_ = 0;       ///< total executed (diagnostics)
    std::size_t main_instructions_ = 0;  ///< main thread's own budget usage

    std::deque<FunctionPrototype> prototypes_{};
    std::unordered_map<const Object*, ClosureData> closures_{};
    /// Prototype -> full-result-list native. Keyed by the borrowed descriptor
    /// (stable: `prototypes_` is a deque) so no object identity is needed.
    std::unordered_map<const FunctionPrototype*, NativeMultiFn> multi_natives_{};
    /// Hidden iterator entry points published for `pairs`/`ipairs`/`gmatch`/
    /// `utf8.codes` through the `__ccamr.native.value` seam.
    std::map<std::string, Value> hidden_natives_{};
    /// Shared metatable of every string value: `{ __index = string }`.
    Value string_metatable_{};
    std::vector<std::shared_ptr<UpvalueCell>> cells_{};

    Value globals_{};
    Value vm_handle_{};
    std::vector<Value> last_results_{};

    // Coroutine bookkeeping for the currently suspended native call.
    CoroutineState* active_coroutine_ = nullptr;
    CoroutineState main_coroutine_{};  ///< records the main thread object
    std::size_t protected_depth_ = 0;  ///< pcall/xpcall seams (yields refused there)
    /// Wrapper function prototype -> the coroutine it drives. Prototypes live
    /// in the stable `prototypes_` deque, so this key outlives the function.
    std::unordered_map<const FunctionPrototype*, CoroutineState*> wrappers_{};
    bool pending_delivery_ = false;
    /// Set immediately before a `push_call` that enters a Lua function from a
    /// native (C) caller, so `CallFrame::native_caller` records the boundary
    /// `error`'s level walk must account for. Consumed by `push_call`.
    bool push_from_native_ = false;
    ResultSink pending_sink_{};
    std::size_t coroutine_boundary_ = 0;
    std::vector<Value> coroutine_results_{};

    std::size_t nested_depth_ = 0;
    std::size_t base_frame_count_ = 0;

    // Registered seam names survive for diagnostics/tests.
    std::vector<CoroutineState*> coroutines_{};
};

}  // namespace vm_detail

// ---------------------------------------------------------------------------
// Frozen seams (declared in state.hpp, defined once here)
// ---------------------------------------------------------------------------

/// Machine behind the current `State`, or nullptr when no VM is executing.
inline vm_detail::Machine* vm_current_machine(State& state) {
    const Value* slot = state.find_value("__ccamr.vm.current");
    if (slot == nullptr) return nullptr;
    UserdataObject* object = as_userdata_object(*slot);
    if (object == nullptr || object->size() < sizeof(vm_detail::Machine*)) return nullptr;
    vm_detail::Machine* machine = nullptr;
    const void* bytes = object->data();
    std::memcpy(&machine, bytes, sizeof(machine));
    return machine;
}

namespace vm_detail {

/// The executing `Machine` owns the only `GcHeap` for that execution, and it is
/// destroyed when `execute_program()` returns. Returning an object value
/// (table/function/userdata/thread) through the facade would therefore hand the
/// caller a dangling `Object*`. The reference VM transports only the values
/// that own their storage (nil/boolean/integer/float/string); an object result
/// decays to nil, exactly like the embedding facade (`embed_detail::
/// retain_result`). Use `run_retained`/`VM::execute_retained`/
/// `state_execute_retained` when an object result must outlive the call; those
/// keep the machine (and its heap) alive through an `ExecResult`.
inline Value retain_execution_result(const Value& value) {
    return value.is_object() ? Value{} : value;
}

}  // namespace vm_detail

/// A first result that is kept alive together with the machine (and therefore
/// the `GcHeap`) that produced it.
///
/// `run()`/`VM::execute`/`state_execute` keep their frozen `Value` return type,
/// so they must decay object results to nil; there is no way for a bare
/// `Value` to own an `Object*`. `ExecResult` is the honest alternative:
///
/// * `run_retained(source)` owns a private `State` *and* a copy of the compiled
///   program, so the handle is self-contained and may outlive the chunk;
/// * `run_retained(state, source)` / `VM::execute_retained(state, program)`
///   own the program copy but borrow `state`; the caller must keep that `State`
///   alive until the last `ExecResult` referring to it is destroyed;
/// * the retained value is a registered GC root, so calling a retained closure
///   (which may run a collection) cannot free the value it was called on;
/// * object identities are never handed out as raw pointers; accesses go
///   through the handle (`value()`, `get()`, `call()`).
///
/// Copying is refused; moving transfers the keep-alive. `value()` is nil for an
/// empty/invalid handle.
class ExecResult {
public:
    ExecResult() = default;
    ExecResult(const ExecResult&) = delete;
    ExecResult& operator=(const ExecResult&) = delete;
    ExecResult(ExecResult&&) noexcept = default;
    ExecResult& operator=(ExecResult&& other) noexcept {
        if (this == &other) return *this;
        // Release the roots before the old machine (and its heap) so a root is
        // never unregistered from a dead heap.
        last_call_.reset();
        root_.reset();
        machine_.reset();
        machine_ = std::move(other.machine_);
        root_ = std::move(other.root_);
        last_call_ = std::move(other.last_call_);
        value_ = std::move(other.value_);
        return *this;
    }
    ~ExecResult() = default;

    /// Builds a handle from a retained machine and one value (the value is
    /// rooted for the handle's lifetime). Public so callers that already own a
    /// retained `Machine` can package their own result.
    ExecResult(std::shared_ptr<vm_detail::Machine> machine, Value value)
        : machine_(std::move(machine)), value_(std::move(value)) {
        if (machine_) {
            root_ = std::make_unique<GcRoot>(machine_->heap(), value_);
            value_ = Value{};
        }
    }

    bool valid() const noexcept { return machine_ != nullptr; }
    explicit operator bool() const noexcept { return valid(); }

    /// The retained first result (`nil` when the chunk returned nothing).
    const Value& value() const noexcept { return root_ != nullptr ? root_->value() : value_; }

    /// Raw table read through the retained handle. Raises
    /// `ErrorKind::invalid_argument` when the retained value is not a table.
    /// Other object kinds remain reachable only by passing the handle back into
    /// a chunk or by `call()` for functions.
    Value get(const Value& key) const {
        TableObject* table = as_table_object(value());
        if (table == nullptr)
            raise(ErrorKind::invalid_argument, Span{}, "ExecResult::get: retained value is not a table");
        return table->table.raw_get(key);
    }
    Value get_field(std::string_view name) const { return get(Value(std::string(name))); }

    /// Calls the retained function value. The *original* `value()` stays rooted
    /// and callable; the first result of the most recent call is kept rooted as
    /// well (see `last_call_result()`). A failed call throws `ccamr::Error`; the
    /// handle remains usable for later calls.
    Value call(std::span<const Value> args) const {
        if (!machine_)
            raise(ErrorKind::invalid_argument, Span{}, "ExecResult::call: no retained machine");
        std::vector<Value> results = machine_->retained_call_results(value(), args, Span{});
        Value first = results.empty() ? Value() : std::move(results.front());
        last_call_ = std::make_unique<GcRoot>(machine_->heap(), std::move(first));
        return last_call_->value();
    }
    Value call(std::initializer_list<Value> args) const {
        return call(std::span<const Value>(args.begin(), args.size()));
    }
    Value call() const { return call(std::span<const Value>()); }

    /// First result of the most recent `call()`, or nil before any call.
    const Value& last_call_result() const noexcept {
        return last_call_ != nullptr ? last_call_->value() : value_;
    }

    /// The heap that owns the retained object; nullptr for an empty handle.
    const GcHeap* heap() const noexcept { return machine_ ? &machine_->heap() : nullptr; }

    /// Drops the keep-alive (and with it the heap and every object in it).
    void reset() noexcept {
        value_ = Value{};
        last_call_.reset();
        root_.reset();
        machine_.reset();
    }

private:
    /// Declared before the roots so each root is unregistered before the heap
    /// dies.
    std::shared_ptr<vm_detail::Machine> machine_{};
    std::unique_ptr<GcRoot> root_{};
    mutable std::unique_ptr<GcRoot> last_call_{};
    /// Only meaningful for an empty handle; with a machine the rooted slot wins.
    Value value_{};
};

/// Retained variant of `state_execute`: the returned handle owns a copy of the
/// program and borrows `state` (which must outlive the handle).
inline ExecResult state_execute_retained(State& state, const Program& program) {
    auto machine = vm_detail::Machine::retained_on(state, program, state.limits());
    Value value = machine->execute_program();
    return ExecResult(std::move(machine), std::move(value));
}

/// Retained variant of `run`: self-contained, owning the state, program and
/// heap until the handle is destroyed.
inline ExecResult run_retained(std::string_view source, Limits limits = {}) {
    StateOptions options;
    options.limits = limits;
    Program program = compile(source, limits);
    auto machine = vm_detail::Machine::retained_owned(std::move(options), std::move(program), limits);
    Value value = machine->execute_program();
    return ExecResult(std::move(machine), std::move(value));
}

inline ExecResult run_retained(std::string_view source, StateOptions options) {
    const Limits limits = options.limits;
    Program program = compile(source, limits);
    auto machine = vm_detail::Machine::retained_owned(std::move(options), std::move(program), limits);
    Value value = machine->execute_program();
    return ExecResult(std::move(machine), std::move(value));
}

/// Retained variant of `run(State&, source)`: borrows `state`.
inline ExecResult run_retained(State& state, std::string_view source) {
    Program program = compile(source, state.limits());
    auto machine = vm_detail::Machine::retained_on(state, std::move(program), state.limits());
    Value value = machine->execute_program();
    return ExecResult(std::move(machine), std::move(value));
}

/// Execute a verified program through the frozen state seam. Object results
/// decay to nil (see `retain_execution_result`).
inline Value state_execute(State& state, const Program& program) {
    vm_detail::Machine machine(state, program, state.limits());
    return vm_detail::retain_execution_result(machine.execute_program());
}

inline Value coroutine_resume(State& state, const Value& thread, const Value* args, std::size_t n) {
    (void)state;
    if (!is_thread(thread))
        raise(ErrorKind::invalid_argument, Span{}, "coroutine_resume: thread expected");
    ThreadObject* object = as_thread_object(thread);
    CoroutineState* co = object == nullptr ? nullptr : static_cast<CoroutineState*>(object->coroutine);
    if (co == nullptr || co->owner == nullptr)
        raise(ErrorKind::invalid_argument, Span{}, "coroutine_resume: coroutine has no VM");
    return static_cast<vm_detail::Machine*>(co->owner)->resume_coroutine(thread, args, n, Span{});
}

inline Value coroutine_yield(State& state, const Value* values, std::size_t n) {
    vm_detail::Machine* machine = vm_current_machine(state);
    if (machine == nullptr || !machine->in_coroutine())
        raise(ErrorKind::runtime, Span{}, "attempt to yield from outside a coroutine");
    std::vector<Value> list;
    list.reserve(n);
    for (std::size_t i = 0; i < n; ++i) list.push_back(values[i]);
    throw YieldSignal{std::move(list)};
}

namespace vm_detail {

inline Machine::Machine(State& state, const Program& program, Limits limits)
    : state_(&state), program_(&program), limits_(limits) {
    initialize();
}

inline Machine::Machine(StateOptions options, Program program, Limits limits)
    : limits_(limits) {
    owned_state_ = std::make_unique<State>(std::move(options));
    owned_program_ = std::make_unique<Program>(std::move(program));
    state_ = owned_state_.get();
    program_ = owned_program_.get();
    initialize();
}

inline Machine::Machine(State& state, Program program, Limits limits, OwnedProgramTag)
    : limits_(limits) {
    owned_program_ = std::make_unique<Program>(std::move(program));
    state_ = &state;
    program_ = owned_program_.get();
    initialize();
}

inline std::shared_ptr<Machine> Machine::retained_owned(StateOptions options, Program program,
                                                         Limits limits) {
    return std::shared_ptr<Machine>(new Machine(std::move(options), std::move(program), limits));
}

inline std::shared_ptr<Machine> Machine::retained_on(State& state, Program program,
                                                      Limits limits) {
    return std::shared_ptr<Machine>(new Machine(state, std::move(program), limits, OwnedProgramTag{}));
}

inline void Machine::initialize() {
    verify(*program_, limits_);
    heap_.set_metamethod_host(this);
    state_->attach_gc_heap(&heap_);
    // The main thread is a real thread value so `coroutine.running()`,
    // `coroutine.status` and `coroutine.close` can speak about it truthfully.
    main_coroutine_.owner = this;
    main_coroutine_.is_main = true;
    main_coroutine_.started = true;
    main_coroutine_.thread_value = heap_.make_thread(&main_coroutine_);
    heap_.register_root(&main_coroutine_.thread_value);
    // One call installs base/math/string/utf8/table *and* io/os/package/
    // coroutine/debug, so `ccamr::run` has the full standard library.
    stdlib::register_standard_libraries(*state_);
    register_multi_natives();
    install_table_seams();
    install_coroutine_seams();
    install_library_seams();
    install_globals();
    install_string_metatable();
    Value handle = heap_.make_userdata(sizeof(Machine*));
    UserdataObject* userdata = as_userdata_object(handle);
    Machine* self = this;
    std::memcpy(userdata->data(), &self, sizeof(self));
    vm_handle_ = handle;
    heap_.register_root(&vm_handle_);
    state_->register_value("__ccamr.vm.current", vm_handle_);
}

inline Machine::~Machine() {
    state_->detach_gc_heap(&heap_);
    state_->unregister_value("__ccamr.vm.current");
    heap_.unregister_root(&main_coroutine_.thread_value);
    for (CoroutineState* co : coroutines_) {
        if (co == nullptr) continue;
        discard_suspended(*co);
        if (co->function_rooted) heap_.unregister_root(&co->function);
        heap_.unregister_root(&co->thread_value);
        delete co;
    }
    coroutines_.clear();
    wrappers_.clear();
}

/// Lua's `luaO_chunkid`: `@name` is a file name, `=name` is verbatim, anything
/// else is literal source text rendered (and truncated) as `[string "..."]`.
inline std::string chunk_id(const std::string& name) {
    if (name.empty()) return std::string();
    if (name[0] == '=' || name[0] == '@') return name.substr(1);
    constexpr std::size_t kIds = 60;
    std::string out = "[string \"";
    const std::size_t budget = kIds - 14;  // room for "[string \"...\"]"
    std::size_t n = 0;
    bool truncated = false;
    for (char c : name) {
        if (c == '\n') { truncated = true; break; }
        if (n >= budget) { truncated = true; break; }
        out.push_back(c);
        ++n;
    }
    if (truncated) out += "...";
    out += "\"]";
    return out;
}

inline void Machine::fail(Span where, std::string message) const {
    std::string prefix = program_ != nullptr ? chunk_id(program_->source_name) : std::string();
    if (!prefix.empty()) {
        prefix += ":";
        prefix += std::to_string(where.begin.line);
        prefix += ": ";
        message = prefix + message;
    }
    throw Error(where, std::move(message), ErrorCategory::runtime,
                program_ != nullptr ? program_->source_name : std::string());
}

inline void Machine::fail_limit(Span where, std::string message) const {
    throw Error(where, std::move(message), ErrorCategory::limit,
                program_ != nullptr ? program_->source_name : std::string());
}

inline void Machine::tick(Span where) {
    // Each coroutine has its own instruction budget: one coroutine exhausting
    // its budget must not consume the caller's or vice versa.
    std::size_t& counter =
        active_coroutine_ != nullptr ? active_coroutine_->instructions : main_instructions_;
    if (counter >= limits_.instructions) fail_limit(where, "instruction budget exhausted");
    ++counter;
    ++instructions_;
}

inline Value Machine::make_native(NativeFn fn, std::string_view name) {
    (void)name;
    Value value = heap_.make_function();
    FunctionObject* object = as_function_object(value);
    prototypes_.push_back(FunctionPrototype{kNoParent, fn, nullptr});
    object->prototype = &prototypes_.back();
    return value;
}

/// A multi-result native carries no single-value entry point: `push_call`
/// resolves `multi_natives_` before it inspects `FunctionPrototype::native`.
inline Value Machine::make_multi_native(NativeMultiFn fn, std::string_view name) {
    (void)name;
    Value value = heap_.make_function();
    FunctionObject* object = as_function_object(value);
    prototypes_.push_back(FunctionPrototype{kNoParent, nullptr, nullptr});
    object->prototype = &prototypes_.back();
    multi_natives_.emplace(object->prototype, fn);
    return value;
}

namespace vm_detail {

/// Per-name trampoline over the pure library dispatch: the whole result list is
/// preserved instead of being truncated to the first value.
template <std::size_t Index>
ValueList stdlib_multi_native(State& state, std::span<const Value> args, Span where) {
    return ValueList(stdlib::call(state, stdlib::kNames[Index], args, where));
}

template <std::size_t... Index>
constexpr std::array<NativeMultiFn, sizeof...(Index)> make_multi_natives(
    std::index_sequence<Index...>) {
    return {{&stdlib_multi_native<Index>...}};
}

// Hidden iterator entry points. Each is one shared function; the per-call state
// travels in the generic-`for` state variable, so no closure object and no host
// pointer outlives the loop.
inline ValueList iter_next_native(State& s, std::span<const Value> a, Span w) {
    return ValueList(stdlib::base::next_fn(s, a, w));
}
inline ValueList iter_ipairs_native(State& s, std::span<const Value> a, Span w) {
    return ValueList(stdlib::base::ipairs_iter_fn(s, a, w));
}
inline ValueList iter_gmatch_native(State& s, std::span<const Value> a, Span w) {
    return ValueList(stdlib::string::gmatch_iter_fn(s, a, w));
}
inline ValueList iter_utf8_native(State& s, std::span<const Value> a, Span w) {
    return ValueList(stdlib::utf8::codes_iter_fn(s, a, w, true));
}
inline ValueList iter_utf8lax_native(State& s, std::span<const Value> a, Span w) {
    return ValueList(stdlib::utf8::codes_iter_fn(s, a, w, false));
}

inline bool is_hidden_name(std::string_view name) {
    return name.rfind("__ccamr.iter.", 0) == 0;
}

/// `pcall(f, ...)`: `true, results...` on success, `false, err` on failure.
/// `err` is the exact Lua value: a string, table, nil, number, ... . Yields are
/// refused (this native runs on the host C++ stack); the refusal is itself a
/// catchable error value.
inline ValueList pcall_native(State& state, std::span<const Value> args, Span where) {
    Machine* machine = vm_current_machine(state);
    if (machine == nullptr)
        raise(ErrorKind::unsupported, where, "pcall: no attached VM (protected-call seam)");
    if (args.empty())
        raise(ErrorKind::invalid_argument, where, "bad argument #1 to 'pcall' (value expected)");
    std::vector<Value> rest(args.begin() + 1, args.end());
    ProtectedCallOutcome outcome = machine->protected_call(args[0], std::move(rest), where);
    ValueList out;
    out.push_back(Value(outcome.ok));
    if (outcome.ok) {
        for (const Value& value : outcome.results) out.push_back(value);
    } else {
        out.push_back(outcome.error);
    }
    return out;
}

/// `xpcall(f, handler, ...)`: like `pcall`, but the error value is passed to
/// `handler`. Every handler result is returned; if the handler itself fails the
/// result is exactly `false, "error in error handling"` (never recursion).
inline ValueList xpcall_native(State& state, std::span<const Value> args, Span where) {
    Machine* machine = vm_current_machine(state);
    if (machine == nullptr)
        raise(ErrorKind::unsupported, where, "xpcall: no attached VM (protected-call seam)");
    if (args.empty())
        raise(ErrorKind::invalid_argument, where, "bad argument #1 to 'xpcall' (value expected)");
    const Value handler = args.size() > 1 ? args[1] : Value();
    if (!is_function(handler))
        raise(ErrorKind::invalid_argument, where,
              std::string("bad argument #2 to 'xpcall' (function expected, got ") +
                  (args.size() > 1 ? handler.type() : "no value") + ")");
    std::vector<Value> rest(args.begin() + 2, args.end());
    ProtectedCallOutcome outcome = machine->protected_call(args[0], std::move(rest), where);
    ValueList out;
    out.push_back(Value(outcome.ok));
    if (outcome.ok) {
        for (const Value& value : outcome.results) out.push_back(value);
        return out;
    }
    std::vector<Value> handler_args{outcome.error};
    ProtectedCallOutcome handled = machine->protected_call(handler, std::move(handler_args), where);
    if (!handled.ok) {
        out.push_back(Value(std::string("error in error handling")));
        return out;
    }
    if (handled.results.empty()) handled.results.push_back(Value());
    for (const Value& value : handled.results) out.push_back(value);
    return out;
}

inline Value first_result(const ValueList& list) { return list.empty() ? Value() : list[0]; }
inline Value pcall_single_native(State& s, std::span<const Value> a, Span w) {
    return first_result(pcall_native(s, a, w));
}
inline Value xpcall_single_native(State& s, std::span<const Value> a, Span w) {
    return first_result(xpcall_native(s, a, w));
}

}  // namespace vm_detail

inline void Machine::register_multi_natives() {
    using namespace vm_detail;
    constexpr std::size_t count = sizeof(stdlib::kNames) / sizeof(stdlib::kNames[0]);
    static constexpr auto table = make_multi_natives(std::make_index_sequence<count>{});
    for (std::size_t i = 0; i < count; ++i)
        state_->register_multi_function(stdlib::kNames[i], table[i]);
    state_->register_multi_function(native_seams::kIterNext, &iter_next_native);
    state_->register_multi_function(native_seams::kIterIpairs, &iter_ipairs_native);
    state_->register_multi_function(native_seams::kIterGmatch, &iter_gmatch_native);
    state_->register_multi_function(native_seams::kIterUtf8, &iter_utf8_native);
    state_->register_multi_function(native_seams::kIterUtf8Lax, &iter_utf8lax_native);
}


inline Value Machine::make_closure(std::uint32_t proto_index,
                                   std::vector<std::shared_ptr<UpvalueCell>> cells) {
    Value value = heap_.make_function();
    FunctionObject* object = as_function_object(value);
    FunctionPrototype descriptor;
    descriptor.bytecode = proto_index;
    prototypes_.push_back(descriptor);
    object->prototype = &prototypes_.back();
    closures_[object] = ClosureData{std::move(cells)};
    return value;
}

inline std::shared_ptr<UpvalueCell> Machine::new_cell(Value value) {
    auto cell = std::make_shared<UpvalueCell>();
    cell->value = std::move(value);
    cells_.push_back(cell);
    heap_.register_root(&cell->value);
    return cell;
}

inline std::shared_ptr<UpvalueCell> Machine::root_cell(std::shared_ptr<UpvalueCell> cell) {
    for (const auto& existing : cells_) {
        if (existing == cell) return cell;
    }
    cells_.push_back(cell);
    heap_.register_root(&cell->value);
    return cell;
}

inline const std::vector<std::shared_ptr<UpvalueCell>>* Machine::closure_cells(
    const Value& fn) const {
    const Object* object = fn.as_object();
    if (object == nullptr) return nullptr;
    auto it = closures_.find(object);
    return it == closures_.end() ? nullptr : &it->second.cells;
}

inline void Machine::install_coroutine_seams() {
    state_->register_function("__ccamr.coroutine.create", [](State& st, std::span<const Value> a,
                                                              Span where) -> Value {
        Machine* machine = vm_current_machine(st);
        if (machine == nullptr) raise(ErrorKind::runtime, where, "coroutine.create: no VM");
        return machine->create_coroutine(a.empty() ? Value() : a[0], where);
    });
    state_->register_function("__ccamr.coroutine.status", [](State& st, std::span<const Value> a,
                                                              Span where) -> Value {
        Machine* machine = vm_current_machine(st);
        if (machine == nullptr) raise(ErrorKind::runtime, where, "coroutine.status: no VM");
        return machine->coroutine_status(a.empty() ? Value() : a[0], where);
    });
    state_->register_function("__ccamr.coroutine.running", [](State& st, std::span<const Value>,
                                                               Span where) -> Value {
        Machine* machine = vm_current_machine(st);
        if (machine == nullptr) raise(ErrorKind::runtime, where, "coroutine.running: no VM");
        return machine->coroutine_running(where);
    });
    state_->register_function("__ccamr.coroutine.close", [](State& st, std::span<const Value> a,
                                                             Span where) -> Value {
        Machine* machine = vm_current_machine(st);
        if (machine == nullptr) raise(ErrorKind::runtime, where, "coroutine.close: no VM");
        return machine->coroutine_close(a.empty() ? Value() : a[0], where);
    });
    state_->register_function("__ccamr.coroutine.isyieldable", [](State& st, std::span<const Value>,
                                                                   Span where) -> Value {
        Machine* machine = vm_current_machine(st);
        if (machine == nullptr) raise(ErrorKind::runtime, where, "coroutine.isyieldable: no VM");
        return machine->coroutine_isyieldable();
    });
    state_->register_function("__ccamr.coroutine.wrap", [](State& st, std::span<const Value> a,
                                                            Span where) -> Value {
        Machine* machine = vm_current_machine(st);
        if (machine == nullptr) raise(ErrorKind::runtime, where, "coroutine.wrap: no VM");
        return machine->create_wrapper(a.empty() ? Value() : a[0], where);
    });
    // Full-result-list seams. The single-value entries above stay callable for
    // the legacy frozen seam; the standard library prefers these.
    state_->register_multi_function(
        "__ccamr.coroutine.resume",
        [](State& st, std::span<const Value> a, Span where) -> ValueList {
            Machine* machine = vm_current_machine(st);
            if (machine == nullptr)
                raise(ErrorKind::runtime, where, "coroutine.resume: no VM");
            const Value thread = a.empty() ? Value() : a[0];
            return machine->resume_coroutine_results(
                thread, a.empty() ? nullptr : a.data() + 1, a.empty() ? 0 : a.size() - 1, where);
        });
    state_->register_multi_function(
        "__ccamr.coroutine.close",
        [](State& st, std::span<const Value> a, Span where) -> ValueList {
            Machine* machine = vm_current_machine(st);
            if (machine == nullptr) raise(ErrorKind::runtime, where, "coroutine.close: no VM");
            return machine->coroutine_close_results(a.empty() ? Value() : a[0], where);
        });
    state_->register_multi_function(
        "__ccamr.coroutine.running",
        [](State& st, std::span<const Value>, Span where) -> ValueList {
            Machine* machine = vm_current_machine(st);
            if (machine == nullptr) raise(ErrorKind::runtime, where, "coroutine.running: no VM");
            return machine->coroutine_running_results(where);
        });
    stdlib::coroutine::register_library(*state_);
}

inline void Machine::install_table_seams() {
    // The `table` library reaches table storage through per-state seams; the
    // machine owns the heap, so this is where the bridge belongs.
    state_->register_function(stdlib::detail::kTableNew,
                              [](State& st, std::span<const Value>, Span where) -> Value {
        Machine* machine = vm_current_machine(st);
        if (machine == nullptr) raise(ErrorKind::runtime, where, "table.new: no VM");
        return machine->heap_.make_table();
    });
    state_->register_function(stdlib::detail::kTableGet,
                              [](State& st, std::span<const Value> a, Span where) -> Value {
        Machine* machine = vm_current_machine(st);
        if (machine == nullptr) raise(ErrorKind::runtime, where, "table.get: no VM");
        Table* table = table_of(a.empty() ? Value() : a[0]);
        if (table == nullptr) raise(ErrorKind::runtime, where, "table.get: not a table");
        return table->raw_get(a.size() > 1 ? a[1] : Value());
    });
    state_->register_function(stdlib::detail::kTableSet,
                              [](State& st, std::span<const Value> a, Span where) -> Value {
        Machine* machine = vm_current_machine(st);
        if (machine == nullptr) raise(ErrorKind::runtime, where, "table.set: no VM");
        const Value table_value = a.empty() ? Value() : a[0];
        Table* table = table_of(table_value);
        if (table == nullptr) raise(ErrorKind::runtime, where, "table.set: not a table");
        const Value key = a.size() > 1 ? a[1] : Value();
        const Value value = a.size() > 2 ? a[2] : Value();
        // The heap-installed TableBarrier shades the child automatically; an
        // explicit second barrier here would be redundant.
        table->raw_set(key, value, where);
        return value;
    });
    state_->register_function(stdlib::detail::kTableLen,
                              [](State& st, std::span<const Value> a, Span where) -> Value {
        Machine* machine = vm_current_machine(st);
        if (machine == nullptr) raise(ErrorKind::runtime, where, "table.len: no VM");
        Table* table = table_of(a.empty() ? Value() : a[0]);
        if (table == nullptr) raise(ErrorKind::runtime, where, "table.len: not a table");
        return Value(static_cast<std::int64_t>(table->raw_len(where)));
    });
    state_->register_function(stdlib::detail::kTableNext,
                              [](State& st, std::span<const Value> a, Span where) -> Value {
        Machine* machine = vm_current_machine(st);
        if (machine == nullptr) raise(ErrorKind::runtime, where, "table.next: no VM");
        Table* table = table_of(a.empty() ? Value() : a[0]);
        if (table == nullptr) raise(ErrorKind::runtime, where, "table.next: not a table");
        Value out_key;
        Value out_value;
        const Value key = a.size() > 1 ? a[1] : Value();
        if (!table->next(key, out_key, out_value, where)) return Value();
        return out_key;
    });
    // `collectgarbage` reaches the machine's collector through this seam; the
    // shared implementation is task-2's `gc_control`, whose explicit refusals
    // (generational/incremental tuning) stay `unsupported`.
    state_->register_function(native_seams::kGcControl,
                              [](State& st, std::span<const Value> a, Span where) -> Value {
        Machine* machine = vm_current_machine(st);
        if (machine == nullptr)
            raise(ErrorKind::unsupported, where, "collectgarbage: no VM heap");
        const std::string* option = a.empty() ? nullptr : a[0].as_string();
        if (option == nullptr)
            raise(ErrorKind::invalid_argument, where, "collectgarbage: option expected");
        const std::span<const Value> extra =
            a.size() > 1 ? std::span<const Value>(a.data() + 1, a.size() - 1)
                         : std::span<const Value>();
        try {
            return gc_control(st, *option, extra, where);
        } catch (const GcOptionError& error) {
            throw StateError(ErrorKind::unsupported, where, error.what());
        }
    });
}

inline void Machine::install_globals() {
    globals_ = heap_.make_table();
    heap_.register_root(&globals_);    Table* table = table_of(globals_);
    auto ensure_namespace = [&](std::string_view name) -> Table* {
        const std::size_t dot = name.find('.');
        if (dot == std::string_view::npos) return table;
        const std::string first(name.substr(0, dot));
        Value existing = table->raw_get(Value(first));
        if (Table* found = table_of(existing)) return found;
        Value created = heap_.make_table();
        table->raw_set(Value(first), created, Span{});
        return table_of(created);
    };
    auto put = [&](std::string_view name, Value value) {
        Table* target = ensure_namespace(name);
        const std::size_t dot = name.find('.');
        const std::string leaf(dot == std::string_view::npos ? name : name.substr(dot + 1));
        if (target != nullptr) target->raw_set(Value(leaf), std::move(value), Span{});
    };
    for (const auto& entry : state_->libraries().functions) {
        // A full-result-list entry wins over the single-value adapter: that is
        // what makes `select('#', f())`, `{f()}` and `return f()` exact for
        // natives as well as for Lua closures.
        if (const NativeMultiFn* multi = state_->libraries().find_multi(entry.first))
            put(entry.first, make_multi_native(*multi, entry.first));
        else
            put(entry.first, make_native(entry.second, entry.first));
    }
    // Hidden iterator entry points are published for the callable seam only;
    // they never appear in the globals table.
    for (const auto& entry : state_->libraries().multi_functions) {
        if (!vm_detail::is_hidden_name(entry.first)) continue;
        if (state_->libraries().find(entry.first) != nullptr) continue;
        auto inserted = hidden_natives_.emplace(entry.first,
                                                make_multi_native(entry.second, entry.first));
        heap_.register_root(&inserted.first->second);
    }
    static constexpr const char* kRegistryValues[] = {
        "_VERSION",     "math.huge",    "math.pi",         "math.maxinteger",
        "math.mininteger", "utf8.charpattern", "package.path", "package.cpath",
        "package.config",  "package.searchers"};
    for (const char* name : kRegistryValues) {
        const Value* value = state_->find_value(name);
        if (value != nullptr) put(name, *value);
    }
    for (const std::string& name : state_->global_names()) {
        const Value value = state_->get_global(name);
        table->raw_set(Value(name), value, Span{});
    }
    state_->attach_globals(globals_);
}

inline void Machine::install_string_metatable() {
    Table* globals = table_of(globals_);
    const Value string_table = globals == nullptr ? Value() : globals->raw_get(Value("string"));
    if (!is_table(string_table)) return;
    string_metatable_ = heap_.make_table();
    heap_.register_root(&string_metatable_);
    if (Table* metatable = table_of(string_metatable_))
        metatable->raw_set(Value("__index"), string_table, Span{});
}

inline void Machine::install_library_seams() {
    // Protected calls are a VM seam, not a pure-library function: catching an
    // error needs the live frame chain to apply `error`'s level and to restore
    // the stack. Registered with both entry points so the VM delivers the full
    // `true, ...` / `false, err` list while `find_function` stays callable.
    state_->register_function("pcall", &vm_detail::pcall_single_native);
    state_->register_multi_function("pcall", &vm_detail::pcall_native);
    state_->register_function("xpcall", &vm_detail::xpcall_single_native);
    state_->register_multi_function("xpcall", &vm_detail::xpcall_native);
    // Callable lookup for `pairs`/`ipairs`/`gmatch`/`utf8.codes`: the pure
    // library cannot build a function value, so the machine publishes one.
    state_->register_multi_function(
        native_seams::kCallValue,
        [](State& st, std::span<const Value> a, Span where) -> ValueList {
            Machine* machine = vm_current_machine(st);
            if (machine == nullptr)
                raise(ErrorKind::unsupported, where, "native.call: no attached VM");
            if (a.empty())
                raise(ErrorKind::invalid_argument, where, "native.call: function expected");
            std::vector<Value> rest(a.begin() + 1, a.end());
            return ValueList(machine->call_captured(a[0], std::move(rest), where));
        });
    state_->register_function(native_seams::kNativeValue,
                              [](State& st, std::span<const Value> a, Span where) -> Value {
        Machine* machine = vm_current_machine(st);
        if (machine == nullptr) raise(ErrorKind::runtime, where, "native.value: no VM");
        const std::string* name = a.empty() ? nullptr : a[0].as_string();
        if (name == nullptr)
            raise(ErrorKind::invalid_argument, where, "native.value: name expected");
        auto hidden = machine->hidden_natives_.find(*name);
        if (hidden != machine->hidden_natives_.end()) return hidden->second;
        Table* globals = table_of(machine->globals_);
        return globals == nullptr ? Value() : globals->raw_get(Value(*name));
    });
    // `getmetatable`/`setmetatable` need the machine's metatable storage; they
    // are registered here (and therefore published as globals) because the pure
    // library names in stdlib.hpp are not editable by this task.
    state_->register_function("getmetatable",
                              [](State& st, std::span<const Value> a, Span where) -> Value {
        Machine* machine = vm_current_machine(st);
        if (machine == nullptr) raise(ErrorKind::runtime, where, "getmetatable: no VM");
        return metamethod_get_metatable(*machine, a.empty() ? Value() : a[0]);
    });
    state_->register_function("setmetatable",
                              [](State& st, std::span<const Value> a, Span where) -> Value {
        Machine* machine = vm_current_machine(st);
        if (machine == nullptr) raise(ErrorKind::runtime, where, "setmetatable: no VM");
        if (a.size() < 2)
            raise(ErrorKind::invalid_argument, where, "setmetatable: metatable expected");
        if (!machine->raw_set_metatable(a[0], a[1]))
            raise(ErrorKind::invalid_argument, where,
                  "setmetatable: cannot set this metatable");
        return a[0];
    });
    state_->register_multi_function(
        "getmetatable", [](State& st, std::span<const Value> a, Span where) -> ValueList {
            return ValueList(stdlib::call(st, "getmetatable", a, where));
        });
    state_->register_multi_function(
        "setmetatable", [](State& st, std::span<const Value> a, Span where) -> ValueList {
            return ValueList(stdlib::call(st, "setmetatable", a, where));
        });
    // Metamethod storage seams used by `getmetatable`/`setmetatable`.
    state_->register_function(native_seams::kMetaMetatable,
                              [](State& st, std::span<const Value> a, Span where) -> Value {
        Machine* machine = vm_current_machine(st);
        if (machine == nullptr) raise(ErrorKind::runtime, where, "metamethod.metatable: no VM");
        return metamethod_get_metatable(*machine, a.empty() ? Value() : a[0]);
    });
    state_->register_function(native_seams::kMetaSet,
                              [](State& st, std::span<const Value> a, Span where) -> Value {
        Machine* machine = vm_current_machine(st);
        if (machine == nullptr) raise(ErrorKind::runtime, where, "metamethod.set: no VM");
        if (a.size() < 2)
            raise(ErrorKind::invalid_argument, where, "metamethod.set: metatable expected");
        if (!machine->raw_set_metatable(a[0], a[1]))
            raise(ErrorKind::invalid_argument, where, "metamethod.set: cannot set metatable");
        return a[0];
    });
    // Raw metafield lookup, used by `pairs` for __pairs and `ipairs` for
    // __index presence.
    state_->register_function(native_seams::kMetaGet,
                              [](State& st, std::span<const Value> a, Span where) -> Value {
        Machine* machine = vm_current_machine(st);
        if (machine == nullptr) raise(ErrorKind::runtime, where, "metamethod.get: no VM");
        const std::string* name = a.size() > 1 ? a[1].as_string() : nullptr;
        MetaEvent event = MetaEvent::index;
        if (name == nullptr || !meta_event_from_name(*name, event))
            raise(ErrorKind::invalid_argument, where,
                  "metamethod.get: unknown metamethod name");
        return metamethod_raw(*machine, a.empty() ? Value() : a[0], event);
    });
    // Metamethod-aware table read (`lua_geti`), used by the `ipairs` iterator.
    state_->register_function(native_seams::kMetaIndex,
                              [](State& st, std::span<const Value> a, Span where) -> Value {
        Machine* machine = vm_current_machine(st);
        if (machine == nullptr) raise(ErrorKind::runtime, where, "metamethod.index: no VM");
        if (a.size() < 2)
            raise(ErrorKind::invalid_argument, where, "metamethod.index: key expected");
        return metamethod_get(*machine, a[0], a[1], where);
    });
    // `__pairs`: zero results when absent, otherwise the call's full result list.
    state_->register_multi_function(
        native_seams::kMetaPairs,
        [](State& st, std::span<const Value> a, Span where) -> ValueList {
            Machine* machine = vm_current_machine(st);
            if (machine == nullptr) return ValueList{};
            const Value object = a.empty() ? Value() : a[0];
            const Value handler = metamethod_pairs(*machine, object);
            if (handler.is_nil()) return ValueList{};
            const std::array<Value, 1> args{{object}};
            return ValueList(machine->call_captured(handler,
                                                    std::vector<Value>(args.begin(), args.end()),
                                                    where));
        });
}

inline Value Machine::read_constant(const Prototype& proto, std::uint32_t index,
                                    Span where) const {
    if (index >= proto.constants.size()) fail(where, "bad constant index");
    return proto.constants[index];
}

inline Table& Machine::table_for(const Value& value, Span where) const {
    Table* table = table_of(value);
    if (table == nullptr)
        fail(where, std::string("attempt to index a ") + value.type() + " value");
    return *table;
}

inline Value Machine::table_get(const Value& object, const Value& key, Span where, bool raw) {
    if (raw) return table_for(object, where).raw_get(key);
    return metamethod_get(*this, object, key, where);
}

inline void Machine::table_set(const Value& object, const Value& key, Value value, Span where,
                               bool raw) {
    if (raw) {
        Table& table = table_for(object, where);
        // Automatic table-store barrier (docs/gc.md); no manual barrier here.
        table.raw_set(key, value, where);
        return;
    }
    metamethod_set(*this, object, key, std::move(value), where);
}

inline Value Machine::get_field(const Value& object, const Value& key, Span where, bool raw) {
    return table_get(object, key, where, raw);
}

/// Sentinel for "this frame has no rooted range of that kind".
inline constexpr GcHeap::RootRangeId kNoRootRange = static_cast<GcHeap::RootRangeId>(-1);

inline void Machine::register_frame_roots(CallFrame& frame) {
    // Frame roots are *ranges* owned by a `GcRootScope` (out-of-order release),
    // so a coroutine can park and resume its frames without a host stack.
    FrameRootIds ids;
    ids.slots = frame_root_scope_.push(frame.slots.data(), frame.slots.size());
    ids.varargs = frame_root_scope_.push(frame.varargs.data(), frame.varargs.size());
    ids.closure = frame_root_scope_.push(&frame.closure, 1);
    if (frame.has_open)
        ids.open = frame_root_scope_.push(frame.open_values.data(), frame.open_values.size());
    frame_root_ids_[&frame] = ids;
}

inline void Machine::unregister_frame_roots(CallFrame& frame) {
    auto it = frame_root_ids_.find(&frame);
    if (it == frame_root_ids_.end()) return;
    const FrameRootIds ids = it->second;
    frame_root_ids_.erase(it);
    if (ids.open != kNoRootRange) frame_root_scope_.pop(ids.open);
    if (ids.closure != kNoRootRange) frame_root_scope_.pop(ids.closure);
    if (ids.varargs != kNoRootRange) frame_root_scope_.pop(ids.varargs);
    if (ids.slots != kNoRootRange) frame_root_scope_.pop(ids.slots);
}

inline void Machine::reset_open(CallFrame& frame) {
    auto it = frame_root_ids_.find(&frame);
    if (it != frame_root_ids_.end() && it->second.open != kNoRootRange) {
        frame_root_scope_.pop(it->second.open);
        it->second.open = kNoRootRange;
    }
    frame.open_values.clear();
    frame.has_open = false;
    frame.open_base = 0;
}

inline void Machine::set_open(CallFrame& frame, std::vector<Value> values,
                              std::uint32_t base) {
    reset_open(frame);
    frame.open_values = std::move(values);
    frame.open_base = base;
    frame.has_open = true;
    auto it = frame_root_ids_.find(&frame);
    if (it != frame_root_ids_.end())
        it->second.open =
            frame_root_scope_.push(frame.open_values.data(), frame.open_values.size());
}

inline void Machine::write_sink(const ResultSink& sink, const std::vector<Value>& results) {
    if (sink.frame == nullptr) return;
    if (sink.count == kOpen) {
        set_open(*sink.frame, results, sink.base);
        return;
    }
    if (sink.discard || sink.count == 0) return;
    for (std::uint32_t i = 0; i < sink.count; ++i)
        sink.frame->write_slot(sink.base + i, i < results.size() ? results[i] : Value());
}

inline void Machine::deliver(const ResultSink& sink, std::vector<Value> results) {
    if (sink.collect != nullptr) {
        *sink.collect = std::move(results);
        return;
    }
    if (sink.frame == nullptr) {
        last_results_ = std::move(results);
        return;
    }
    write_sink(sink, results);
}


inline std::vector<Value> Machine::call_arguments(CallFrame& frame, std::uint32_t first,
                                                 std::uint32_t count, Span where) {
    std::vector<Value> args;
    if (is_open_count(count)) {
        // Lua's expression-list adjustment: the fixed arguments before the
        // open field, followed by every value of the open list.
        const std::uint32_t open_base = frame.has_open ? frame.open_base : frame.slots.size();
        if (first > frame.slots.size() || open_base > frame.slots.size() || open_base < first)
            fail(where, "call argument range out of range");
        for (std::uint32_t i = first; i < open_base; ++i) args.push_back(frame.read_slot(i));
        for (const Value& value : frame.open_values) args.push_back(value);
        reset_open(frame);
        return args;
    }
    if (first > frame.slots.size() || count > frame.slots.size() - first)
        fail(where, "call argument range out of range");
    for (std::uint32_t i = 0; i < count; ++i) args.push_back(frame.read_slot(first + i));
    return args;
}

inline void Machine::push_call(const Value& fn, std::vector<Value> args, ResultSink sink,
                               Span where) {
    FunctionObject* object = as_function_object(fn);
    const FunctionPrototype* descriptor = object == nullptr ? nullptr : object->prototype;
    if (descriptor != nullptr) {
        auto wrapper = wrappers_.find(descriptor);
        if (wrapper != wrappers_.end()) {
            if (!state_->enter_call()) fail_limit(where, "call nesting limit exceeded");
            std::vector<Value> results;
            try {
                results = wrapper_call(*wrapper->second, std::move(args), where);
            } catch (...) {
                state_->leave_call();
                throw;
            }
            state_->leave_call();
            deliver(sink, std::move(results));
            return;
        }
        auto multi = multi_natives_.find(descriptor);
        if (multi != multi_natives_.end()) {
            // Resumable protected calls inside a coroutine. Main-thread calls
            // cannot yield, so they keep the host-stack seam in `protected_call`.
            const bool want_pcall = multi->second == &vm_detail::pcall_native;
            const bool want_xpcall = multi->second == &vm_detail::xpcall_native;
            if ((want_pcall || want_xpcall) && active_coroutine_ != nullptr &&
                !active_coroutine_->is_main && !args.empty() &&
                (!want_xpcall || (args.size() > 1 && is_function(args[1])))) {
                const Value body_fn = args[0];
                const Value handler = want_xpcall ? args[1] : Value();
                std::vector<Value> body(args.begin() + (want_xpcall ? 2 : 1), args.end());
                start_protected_call(body_fn, std::move(body), sink, where, want_xpcall,
                                     handler);
                return;
            }
            if (!state_->enter_call()) fail_limit(where, "call nesting limit exceeded");
            ValueList results;
            try {
                results = multi->second(*state_,
                                        std::span<const Value>(args.data(), args.size()), where);
                if (results.size() > ValueList::max_results)
                    fail_limit(where, "too many results from a native function");
            } catch (...) {
                state_->leave_call();
                throw;
            }
            state_->leave_call();
            deliver(sink, results.to_vector());
            return;
        }
    }
    if (descriptor != nullptr && descriptor->is_native()) {
        if (!state_->enter_call()) fail_limit(where, "call nesting limit exceeded");
        std::vector<Value> results;
        try {
            results.push_back(descriptor->native(*state_,
                                                 std::span<const Value>(args.data(), args.size()),
                                                 where));
        } catch (...) {
            state_->leave_call();
            throw;
        }
        state_->leave_call();
        deliver(sink, std::move(results));
        return;
    }
    if (descriptor == nullptr || descriptor->bytecode >= program_->functions.size())
        fail(where, "attempt to call a non-function value");
    const Prototype& proto = program_->functions[descriptor->bytecode];
    const std::size_t frame_base = active_coroutine_ != nullptr ? active_coroutine_->frame_base : 0;
    const std::size_t depth_used = frames_.size() >= frame_base ? frames_.size() - frame_base
                                                                 : frames_.size();
    if (depth_used >= limits_.stack) fail_limit(where, "call depth limit exceeded");
    auto frame = std::make_unique<CallFrame>();
    frame->proto = &proto;
    frame->proto_index = descriptor->bytecode;
    frame->pc = 0;
    frame->slots.assign(proto.num_slots, Value());
    frame->sink = sink;
    frame->closure = fn;
    frame->call_span = where;
    frame->label = proto.name;
    frame->native_caller = push_from_native_;
    push_from_native_ = false;
    const std::uint32_t params = std::min(proto.num_params, proto.num_slots);
    for (std::uint32_t i = 0; i < params; ++i)
        frame->slots[i] = i < args.size() ? args[i] : Value();
    if (proto.vararg) {
        for (std::size_t i = params; i < args.size(); ++i) frame->varargs.push_back(args[i]);
    }
    if (const auto* cells = closure_cells(fn)) frame->upvalues = *cells;
    register_frame_roots(*frame);
    frames_.push_back(std::move(frame));
    max_frames_ = std::max(max_frames_, frames_.size());
}

inline void Machine::close_frame(CallFrame& frame, std::uint32_t first, const Value& error,
                                 bool run_close) {
    if (run_close) {
        // Drop the slot list before calling any handler: a failing `__close`
        // must not be retried by a later unwinding pass.
        std::vector<std::uint32_t> slots;
        for (auto it = frame.to_be_closed.rbegin(); it != frame.to_be_closed.rend(); ++it)
            if (*it >= first) slots.push_back(*it);
        frame.to_be_closed.erase(
            std::remove_if(frame.to_be_closed.begin(), frame.to_be_closed.end(),
                           [&](std::uint32_t slot) { return slot >= first; }),
            frame.to_be_closed.end());
        for (const std::uint32_t slot : slots) {
            const Value value = frame.read_slot(slot);
            (void)metamethod_close(*this, value, error,
                                   frame.proto != nullptr && !frame.proto->spans.empty()
                                       ? frame.proto->spans.front()
                                       : Span{});
        }
    }
    frame.close_from(first);
}

inline void Machine::run_frame_closers(CallFrame& frame, Value& error, bool& failed) {
    std::vector<std::uint32_t> slots;
    for (auto it = frame.to_be_closed.rbegin(); it != frame.to_be_closed.rend(); ++it)
        slots.push_back(*it);
    frame.to_be_closed.clear();
    for (const std::uint32_t slot : slots) {
        const Value value = frame.read_slot(slot);
        try {
            (void)metamethod_close(*this, value, error,
                                   frame.proto != nullptr && !frame.proto->spans.empty()
                                       ? frame.proto->spans.front()
                                       : Span{});
        } catch (const YieldSignal&) {
            throw;
        } catch (const LuaError& raised) {
            error = lua_error_value(raised);
            failed = true;
        } catch (const StateError& raised) {
            error = Value(protect_error_text(raised));
            failed = true;
        } catch (const Error& raised) {
            error = Value(protect_error_text(raised));
            failed = true;
        } catch (const std::exception& raised) {
            error = Value(std::string(raised.what()));
            failed = true;
        } catch (...) {
            error = Value(std::string("unknown error"));
            failed = true;
        }
    }
}

inline void Machine::unwind_to(std::size_t base, Value& error, bool* replaced) {
    bool failed = false;
    while (frames_.size() > base) {
        CallFrame& frame = *frames_.back();
        run_frame_closers(frame, error, failed);
        unregister_frame_roots(frame);
        frames_.pop_back();
    }
    if (replaced != nullptr) *replaced = failed;
}

inline std::vector<Value> Machine::call_captured(const Value& fn, std::vector<Value> args,
                                                 Span where) {
    if (nested_depth_ >= limits_.stack) fail_limit(where, "call depth limit exceeded");
    ++nested_depth_;
    std::vector<Value> out;
    ResultSink sink;
    sink.collect = &out;
    const std::size_t base = frames_.size();
    push_from_native_ = true;
    try {
        push_call(fn, std::move(args), sink, where);
        run_until(base);
    } catch (const YieldSignal&) {
        // This seam is a C++ native callback (`string.gsub` replacement,
        // `table.sort` comparator, a metamethod, the single-value pcall
        // adapter): its stack frame cannot be suspended. Dropping the frames
        // the callback pushed before reporting is mandatory; letting the
        // YieldSignal escape would leave a sink pointing at this dead stack
        // frame and corrupt the next resume.
        push_from_native_ = false;
        --nested_depth_;
        restore_frames(base);
        raise(ErrorKind::runtime, where,
              "attempt to yield across a C-call boundary (library callback)");
    } catch (...) {
        push_from_native_ = false;
        --nested_depth_;
        throw;
    }
    --nested_depth_;
    return out;
}

inline std::vector<Value> Machine::retained_call_results(const Value& fn,
                                                          std::span<const Value> args,
                                                          Span where) {
    const std::size_t base = frames_.size();
    std::vector<Value> call_args(args.begin(), args.end());
    try {
        return call_captured(fn, std::move(call_args), where);
    } catch (const LuaError& error) {
        // Apply the level while the frame chain is live, then report a plain
        // `ccamr::Error` so no Lua value crosses the C++ boundary.
        Error converted(error.where(), lua_error_message(error), ErrorCategory::runtime,
                        program_ != nullptr ? program_->source_name : std::string());
        restore_frames(base);
        throw converted;
    } catch (...) {
        restore_frames(base);
        throw;
    }
}

inline void Machine::restore_frames(std::size_t base) {
    while (frames_.size() > base) {
        CallFrame& frame = *frames_.back();
        unregister_frame_roots(frame);
        frames_.pop_back();
    }
}

inline std::string Machine::position_prefix(Span where) const {
    if (program_ == nullptr || program_->source_name.empty()) return std::string();
    return chunk_id(program_->source_name) + ":" + std::to_string(where.begin.line) + ": ";
}

inline bool Machine::error_level_span(std::int64_t level, Span call_where, Span& out) const {
    if (level <= 0 || frames_.empty()) return false;
    if (level == 1) {
        out = call_where;
        return true;
    }
    std::int64_t remaining = level - 1;
    std::size_t index = frames_.size() - 1;  // innermost frame
    for (;;) {
        if (remaining == 0) break;
        const CallFrame& frame = *frames_[index];
        if (frame.native_caller) {
            // The caller of this frame is a C function: a level with no source.
            --remaining;
            if (remaining == 0) return false;
        }
        if (index == 0) return false;  // past the outermost chunk
        out = frames_[index]->call_span;
        --index;
        --remaining;
        if (remaining == 0) return true;
    }
    return false;
}

inline std::string Machine::lua_error_message(const LuaError& error) const {
    const std::string* text = error.value().as_string();
    if (text == nullptr) return error.what();  // host rendering of a non-string
    Span level_span{};
    std::string message;
    if (error.level() > 0 && error_level_span(error.level(), error.where(), level_span))
        message = position_prefix(level_span);
    message += *text;
    return message;
}

inline std::string Machine::protect_error_text(const Error& error) const {
    std::string message(error.what());
    if (program_ == nullptr || program_->source_name.empty()) return message;
    const std::string prefix = chunk_id(program_->source_name) + ":";
    if (message.compare(0, prefix.size(), prefix) == 0) return message;
    return position_prefix(error.where()) + message;
}

inline Value Machine::lua_error_value(const LuaError& error) const {
    if (error.value().as_string() == nullptr || error.level() <= 0) return error.value();
    return Value(lua_error_message(error));
}

inline ProtectedCallOutcome Machine::protected_call(const Value& fn, std::vector<Value> args,
                                                    Span where) {
    ProtectedCallOutcome outcome;
    const std::size_t base = frames_.size();
    const std::size_t saved_nested = nested_depth_;
    const bool saved_pending = pending_delivery_;
    const ResultSink saved_sink = pending_sink_;
    CoroutineState* saved_active = active_coroutine_;
    Value callee = fn;
    std::vector<Value> call_args = std::move(args);
    if (!is_callable(callee)) {
        const Value handler = metamethod_raw(*this, callee, MetaEvent::call);
        if (handler.is_nil()) {
            outcome.ok = false;
            outcome.error = Value(std::string("attempt to call a ") + callee.type() + " value");
            return outcome;
        }
        call_args.insert(call_args.begin(), callee);
        callee = handler;
    }
    try {
        ++protected_depth_;
        outcome.results = call_captured(callee, std::move(call_args), where);
        --protected_depth_;
        return outcome;
    } catch (const YieldSignal&) {
        // This seam is a C++ native: its frame cannot be suspended, so a yield
        // is refused as a catchable error instead of silently unwinding.
        outcome.error = Value(std::string("attempt to yield across a C-call boundary "
                                          "(pcall/xpcall)"));
    } catch (const LuaError& error) {
        outcome.error = lua_error_value(error);
    } catch (const StateError& error) {
        outcome.error = Value(protect_error_text(error));
    } catch (const Error& error) {
        outcome.error = Value(protect_error_text(error));
    } catch (const std::bad_alloc&) {
        outcome.error = Value(std::string("out of memory"));
    } catch (const std::exception& error) {
        outcome.error = Value(std::string(error.what()));
    } catch (...) {
        outcome.error = Value(std::string("unknown error"));
    }
    outcome.ok = false;
    if (protected_depth_ > 0) --protected_depth_;
    // A failing protected body unwinds through the seam and runs its `__close`
    // handlers; a failing handler replaces the error value.
    unwind_to(base, outcome.error);
    nested_depth_ = saved_nested;
    pending_delivery_ = saved_pending;
    pending_sink_ = saved_sink;
    active_coroutine_ = saved_active;
    return outcome;
}

inline void Machine::start_protected_call(const Value& fn, std::vector<Value> args,
                                           const ResultSink& outer, Span where, bool is_xpcall,
                                           const Value& handler) {
    CoroutineState& co = *active_coroutine_;
    co.protections.push_back(ProtectedFrame{});
    ProtectedFrame& rec = co.protections.back();
    rec.base = frames_.size();
    rec.outer_sink = outer;
    rec.where = where;
    rec.is_xpcall = is_xpcall;
    rec.handler = handler;
    Value callee = fn;
    std::vector<Value> call_args = std::move(args);
    if (!is_callable(callee)) {
        const Value call_handler = metamethod_raw(*this, callee, MetaEvent::call);
        if (call_handler.is_nil()) {
            std::vector<Value> out;
            out.push_back(Value(false));
            out.push_back(Value(std::string("attempt to call a ") + callee.type() + " value"));
            co.protections.pop_back();
            deliver(outer, std::move(out));
            return;
        }
        call_args.insert(call_args.begin(), callee);
        callee = call_handler;
    }
    ResultSink sink;
    sink.collect = &rec.collected;
    push_from_native_ = true;
    try {
        push_call(callee, std::move(call_args), sink, where);
    } catch (const YieldSignal&) {
        push_from_native_ = false;
        // A native protected body (for example `pcall(coroutine.yield, 1)`)
        // yields without a body frame: its resume values are the body results.
        if (!pending_delivery_) {
            pending_sink_ = sink;
            pending_delivery_ = true;
        }
        throw;
    } catch (...) {
        push_from_native_ = false;
        if (!handle_protected_failure(rec.base)) throw;
        return;
    }
    complete_protections();
}

inline Value Machine::execute_program() {
    if (program_->main >= program_->functions.size())
        fail(Span{}, "main prototype index out of range");
    const Prototype& main_proto = program_->functions[program_->main];
    std::vector<std::shared_ptr<UpvalueCell>> cells;
    if (!main_proto.upvalues.empty()) cells.push_back(new_cell(globals_));
    Value main_closure = make_closure(program_->main, std::move(cells));
    ResultSink sink;
    sink.count = kOpen;
    last_results_.clear();
    try {
        push_call(main_closure, std::vector<Value>(), sink, Span{});
        run_until(0);
    } catch (const LuaError& error) {
        // A Lua error object that no protected call caught. Apply `error`'s
        // level prefix while the frame chain is still intact, attach the call
        // trace and report a plain Error so no Lua value crosses the C++/C
        // boundary.
        Error converted(error.where(), lua_error_message(error), ErrorCategory::runtime,
                        program_ != nullptr ? program_->source_name : std::string());
        for (std::size_t i = frames_.size(); i > 0; --i) {
            CallFrame& frame = *frames_[i - 1];
            converted.add_trace(frame.label.empty() ? std::string("<function>") : frame.label,
                                frame.call_span);
        }
        throw converted;
    } catch (const Error& error) {
        if (error.trace().empty()) {
            // Preserve the embedding classification (unsupported for a host
            // capability denial, limit for a budget, ...). Slicing a
            // `StateError` to `Error` would silently downgrade it to `runtime`.
            auto add_frames = [this](Error& copy) {
                for (std::size_t i = frames_.size(); i > 0; --i) {
                    CallFrame& frame = *frames_[i - 1];
                    copy.add_trace(frame.label.empty() ? std::string("<function>")
                                                      : frame.label,
                                   frame.call_span);
                }
            };
            if (const auto* classified = dynamic_cast<const StateError*>(&error)) {
                StateError copy(*classified);
                add_frames(copy);
                throw copy;
            }
            Error copy = error;
            add_frames(copy);
            throw copy;
        }
        throw;
    }
    if (last_results_.empty()) return Value();
    return last_results_.front();
}

inline void Machine::run_until(std::size_t base) {
    while (frames_.size() > base) {
        try {
            step();
        } catch (const YieldSignal&) {
            // Suspension keeps the frame vector and the protected records; the
            // coroutine boundary parks both.
            throw;
        } catch (...) {
            // A protected body inside this run may own the failure. Only the
            // records that started at or above `base` belong to this loop.
            if (!handle_protected_failure(base)) throw;
            continue;
        }
        complete_protections();
    }
}

inline bool Machine::handle_protected_failure(std::size_t floor) {
    if (active_coroutine_ == nullptr || active_coroutine_->is_main) return false;
    std::deque<ProtectedFrame>& records = active_coroutine_->protections;
    if (records.empty() || records.back().base < floor) return false;
    Value error;
    try {
        throw;
    } catch (const LuaError& raised) {
        error = lua_error_value(raised);
    } catch (const StateError& raised) {
        error = Value(protect_error_text(raised));
    } catch (const Error& raised) {
        error = Value(protect_error_text(raised));
    } catch (const std::bad_alloc&) {
        error = Value(std::string("out of memory"));
    } catch (const std::exception& raised) {
        error = Value(std::string(raised.what()));
    } catch (...) {
        error = Value(std::string("unknown error"));
    }
    protected_failure(records.back(), std::move(error));
    return true;
}

inline void Machine::protected_failure(ProtectedFrame& rec, Value error) {
    unwind_to(rec.base, error);
    if (rec.is_xpcall && !rec.handler_phase) {
        rec.handler_phase = true;
        rec.collected.clear();
        ResultSink sink;
        sink.collect = &rec.collected;
        std::vector<Value> handler_args;
        handler_args.push_back(std::move(error));
        push_from_native_ = true;
        try {
            push_call(rec.handler, std::move(handler_args), sink, rec.where);
        } catch (const YieldSignal&) {
            push_from_native_ = false;
            throw;
        } catch (...) {
            push_from_native_ = false;
            // A failing message handler must not recurse: Lua's bounded
            // replacement is the string `error in error handling`.
            rec.collected.clear();
            std::vector<Value> out;
            out.push_back(Value(false));
            out.push_back(Value(std::string("error in error handling")));
            const ResultSink outer = rec.outer_sink;
            active_coroutine_->protections.pop_back();
            deliver(outer, std::move(out));
            return;
        }
        complete_protections();
        return;
    }
    std::vector<Value> out;
    out.push_back(Value(false));
    out.push_back(std::move(error));
    const ResultSink outer = rec.outer_sink;
    active_coroutine_->protections.pop_back();
    deliver(outer, std::move(out));
}

inline void Machine::complete_protections() {
    if (active_coroutine_ == nullptr || active_coroutine_->is_main) return;
    std::deque<ProtectedFrame>& records = active_coroutine_->protections;
    while (!records.empty() && frames_.size() == records.back().base) {
        ProtectedFrame& rec = records.back();
        std::vector<Value> out;
        out.push_back(Value(!rec.handler_phase));
        if (rec.handler_phase && rec.collected.empty()) out.push_back(Value());
        for (Value& value : rec.collected) out.push_back(std::move(value));
        const ResultSink outer = rec.outer_sink;
        records.pop_back();
        deliver(outer, std::move(out));
    }
}

inline void Machine::step() {
    CallFrame& frame = *frames_.back();
    if (!frame.valid_pc()) fail(frame.call_span, "instruction pointer out of range");
    const Instruction in = frame.proto->code[frame.pc];
    const Span where = frame.pc < frame.proto->spans.size() ? frame.proto->spans[frame.pc] : Span{};
    tick(where);
    const std::uint32_t next = frame.pc + 1;
    auto slot_read = [&](std::uint32_t index) -> Value {
        if (index >= frame.slots.size()) fail(where, "slot index out of range");
        return frame.read_slot(index);
    };
    auto slot_write = [&](std::uint32_t index, Value value) {
        if (index >= frame.slots.size()) fail(where, "slot index out of range");
        frame.write_slot(index, std::move(value));
    };
    auto constant = [&](std::uint32_t index) { return read_constant(*frame.proto, index, where); };
    switch (in.op) {
    case CCAMR_OP_NOP: break;
    case CCAMR_OP_LOADK: slot_write(in.a, constant(in.b)); break;
    case CCAMR_OP_LOADNIL: slot_write(in.a, Value()); break;
    case CCAMR_OP_LOADBOOL:
        if (in.b > 1) fail(where, "loadbool immediate must be 0 or 1");
        slot_write(in.a, Value(in.b != 0));
        break;
    case CCAMR_OP_MOVE: slot_write(in.a, slot_read(in.b)); break;
    case CCAMR_OP_VARARG: {
        if (!frame.proto->vararg) fail(where, "vararg in a non-variadic function");
        if (is_open_count(in.b)) {
            set_open(frame, frame.varargs, in.a);
        } else {
            for (std::uint32_t i = 0; i < in.b; ++i)
                slot_write(in.a + i, i < frame.varargs.size() ? frame.varargs[i] : Value());
        }
        break;
    }
    case CCAMR_OP_ADD: case CCAMR_OP_SUB: case CCAMR_OP_MUL: case CCAMR_OP_DIV:
    case CCAMR_OP_IDIV: case CCAMR_OP_MOD: case CCAMR_OP_POW:
    case CCAMR_OP_BAND: case CCAMR_OP_BOR: case CCAMR_OP_BXOR:
    case CCAMR_OP_SHL: case CCAMR_OP_SHR: {
        ArithOp op = ArithOp::add;
        switch (in.op) {
        case CCAMR_OP_ADD: op = ArithOp::add; break;
        case CCAMR_OP_SUB: op = ArithOp::sub; break;
        case CCAMR_OP_MUL: op = ArithOp::mul; break;
        case CCAMR_OP_DIV: op = ArithOp::div; break;
        case CCAMR_OP_IDIV: op = ArithOp::idiv; break;
        case CCAMR_OP_MOD: op = ArithOp::mod; break;
        case CCAMR_OP_POW: op = ArithOp::pow; break;
        case CCAMR_OP_BAND: op = ArithOp::band; break;
        case CCAMR_OP_BOR: op = ArithOp::bor; break;
        case CCAMR_OP_BXOR: op = ArithOp::bxor; break;
        case CCAMR_OP_SHL: op = ArithOp::shl; break;
        default: op = ArithOp::shr; break;
        }
        slot_write(in.a, metamethod_arith(*this, op, slot_read(in.b), slot_read(in.c), where));
        break;
    }
    case CCAMR_OP_UNM:
        slot_write(in.a, metamethod_arith(*this, ArithOp::unm, slot_read(in.b), Value(), where));
        break;
    case CCAMR_OP_BNOT:
        slot_write(in.a, metamethod_arith(*this, ArithOp::bnot, slot_read(in.b), Value(), where));
        break;
    case CCAMR_OP_CONCAT:
        slot_write(in.a, metamethod_concat(*this, slot_read(in.b), slot_read(in.c), where));
        break;
    case CCAMR_OP_LEN:
        slot_write(in.a, metamethod_len(*this, slot_read(in.b), where));
        break;
    case CCAMR_OP_NOT: slot_write(in.a, Value(!slot_read(in.b).truthy())); break;
    case CCAMR_OP_EQ:
        slot_write(in.a, Value(metamethod_equal(*this, slot_read(in.b), slot_read(in.c), where)));
        break;
    case CCAMR_OP_NE:
        slot_write(in.a, Value(!metamethod_equal(*this, slot_read(in.b), slot_read(in.c), where)));
        break;
    case CCAMR_OP_LT:
        slot_write(in.a, Value(metamethod_less(*this, slot_read(in.b), slot_read(in.c), where)));
        break;
    case CCAMR_OP_LE:
        slot_write(in.a, Value(metamethod_less_equal(*this, slot_read(in.b), slot_read(in.c), where)));
        break;
    case CCAMR_OP_GT:
        slot_write(in.a, Value(metamethod_less(*this, slot_read(in.c), slot_read(in.b), where)));
        break;
    case CCAMR_OP_GE:
        slot_write(in.a, Value(metamethod_less_equal(*this, slot_read(in.c), slot_read(in.b), where)));
        break;
    case CCAMR_OP_NEWTABLE: slot_write(in.a, heap_.make_table()); break;
    case CCAMR_OP_GETTABLE:
        slot_write(in.a, table_get(slot_read(in.b), slot_read(in.c), where, false));
        break;
    case CCAMR_OP_GETFIELD:
        slot_write(in.a, get_field(slot_read(in.b), constant(in.c), where, false));
        break;
    case CCAMR_OP_GETINDEX:
        slot_write(in.a, get_field(slot_read(in.b), constant(in.c), where, false));
        break;
    case CCAMR_OP_GETTABLERAW:
        slot_write(in.a, table_get(slot_read(in.b), slot_read(in.c), where, true));
        break;
    case CCAMR_OP_GETFIELDRAW:
        slot_write(in.a, get_field(slot_read(in.b), constant(in.c), where, true));
        break;
    case CCAMR_OP_GETINDEXRAW:
        slot_write(in.a, get_field(slot_read(in.b), constant(in.c), where, true));
        break;
    case CCAMR_OP_SETTABLE:
        table_set(slot_read(in.a), slot_read(in.b), slot_read(in.c), where, false);
        break;
    case CCAMR_OP_SETFIELD:
        table_set(slot_read(in.a), constant(in.b), slot_read(in.c), where, false);
        break;
    case CCAMR_OP_SETINDEX:
        table_set(slot_read(in.a), constant(in.b), slot_read(in.c), where, false);
        break;
    case CCAMR_OP_SETTABLERAW:
        table_set(slot_read(in.a), slot_read(in.b), slot_read(in.c), where, true);
        break;
    case CCAMR_OP_SETFIELDRAW:
        table_set(slot_read(in.a), constant(in.b), slot_read(in.c), where, true);
        break;
    case CCAMR_OP_SETINDEXRAW:
        table_set(slot_read(in.a), constant(in.b), slot_read(in.c), where, true);
        break;
    case CCAMR_OP_SETLIST: set_list(in, frame, where); break;
    case CCAMR_OP_CALL: step_call(in, frame, where); break;
    case CCAMR_OP_TAILCALL: {
        const Value callee = slot_read(in.b);
        std::vector<Value> args = call_arguments(frame, in.b + 1, in.aux, where);
        const ResultSink sink = frame.sink;
        close_frame(frame, 0, Value(), true);
        unregister_frame_roots(frame);
        frames_.pop_back();
        push_call(callee, std::move(args), sink, where);
        return;
    }
    case CCAMR_OP_CLOSURE: {
        if (in.b >= program_->functions.size()) fail(where, "closure prototype index out of range");
        const Prototype& child = program_->functions[in.b];
        std::vector<std::shared_ptr<UpvalueCell>> cells;
        cells.reserve(child.upvalues.size());
        for (const UpvalueDesc& up : child.upvalues) {
            if (up.source == UpvalueSource::parent_slot) {
                cells.push_back(root_cell(frame.capture(up.index)));
            } else if (up.source == UpvalueSource::parent_upvalue) {
                if (up.index >= frame.upvalues.size()) fail(where, "upvalue index out of range");
                cells.push_back(frame.upvalues[up.index]);
            } else {
                fail(where, "unknown upvalue source");
            }
        }
        slot_write(in.a, make_closure(in.b, std::move(cells)));
        break;
    }
    case CCAMR_OP_GETUPVAL:
        if (in.b >= frame.upvalues.size()) fail(where, "upvalue index out of range");
        slot_write(in.a, frame.upvalues[in.b]->value);
        break;
    case CCAMR_OP_SETUPVAL:
        if (in.a >= frame.upvalues.size()) fail(where, "upvalue index out of range");
        frame.upvalues[in.a]->value = slot_read(in.b);
        break;
    case CCAMR_OP_CLOSE: close_frame(frame, in.a, Value(), true); break;
    case CCAMR_OP_TBC: {
        if (in.a >= frame.slots.size()) fail(where, "slot index out of range");
        // Lua 5.4: a to-be-closed variable must hold a value with a `__close`
        // metamethod; false and nil are the no-op exceptions.
        const Value closable = frame.read_slot(in.a);
        if (!closable.is_nil() && !(closable.is_boolean() && !closable.truthy()) &&
            metamethod_raw(*this, closable, MetaEvent::close).is_nil())
            fail(where, "variable got a non-closable value");
        if (std::find(frame.to_be_closed.begin(), frame.to_be_closed.end(), in.a) ==
            frame.to_be_closed.end())
            frame.to_be_closed.push_back(in.a);
        break;
    }
    case CCAMR_OP_ERROR: {
        const Value value = slot_read(in.a);
        std::string text;
        if (!value_tostring(value, text)) text = value.type();
        fail(where, text);
        return;
    }
    case CCAMR_OP_YIELD: {
        std::vector<Value> values;
        if (is_open_count(in.b)) {
            values = frame.open_values;
        } else {
            if (in.a > frame.slots.size() || in.b > frame.slots.size() - in.a)
                fail(where, "yield range out of range");
            for (std::uint32_t i = 0; i < in.b; ++i) values.push_back(frame.read_slot(in.a + i));
        }
        frame.pc += 1;  // a resume continues after the YIELD instruction
        throw YieldSignal{std::move(values)};
    }
    case CCAMR_OP_SAFEPOINT:
        if (in.a >= frame.proto->safepoints.size()) fail(where, "safepoint index out of range");
        heap_.safepoint();
        break;
    case CCAMR_OP_JMP: frame.pc = in.a; return;
    case CCAMR_OP_BRANCH:
        frame.pc = slot_read(in.a).truthy() ? in.b : in.c;
        return;
    case CCAMR_OP_RETURN: step_return(in, frame, where); return;
    case CCAMR_OP_METHOD: {
        const Value object = slot_read(in.b);
        if (in.d >= frame.proto->constants.size()) fail(where, "method constant index out of range");
        Value callee = get_field(object, constant(in.d), where, false);
        std::vector<Value> args;
        args.push_back(object);
        {
            std::vector<Value> extra = call_arguments(frame, in.b + 1, in.aux, where);
            for (Value& value : extra) args.push_back(std::move(value));
        }
        ResultSink sink;
        sink.frame = &frame;
        sink.base = in.a;
        sink.count = in.c;
        try {
            push_call(callee, std::move(args), sink, where);
        } catch (const YieldSignal&) {
            if (!pending_delivery_) {
                pending_sink_ = sink;
                pending_delivery_ = true;
            }
            throw;
        }
        break;
    }
    case CCAMR_OP_MM: case CCAMR_OP_MMUN:
        step_metamethod(in, frame, where);
        break;
    case CCAMR_OP_GETMETATABLE:
        slot_write(in.a, raw_metatable(slot_read(in.b)));
        break;
    case CCAMR_OP_SETMETATABLE: {
        const Value object = slot_read(in.a);
        const Value metatable = slot_read(in.b);
        if (!raw_set_metatable(object, metatable)) fail(where, "cannot set metatable");
        break;
    }
    case CCAMR_OP_RESUME: {
        const Value thread = slot_read(in.b);
        std::vector<Value> args;
        for (std::uint32_t i = 0; i < in.aux; ++i) args.push_back(frame.read_slot(in.b + 1 + i));
        const Value result = coroutine_resume(*state_, thread, args.data(), args.size());
        std::vector<Value> results;
        if (!result.is_nil()) results.push_back(result);
        write_sink(ResultSink{&frame, nullptr, in.a, in.c, false}, results);
        break;
    }
    default: fail(where, "invalid opcode");
    }
    frame.pc = next;
}

inline void Machine::step_call(const Instruction& in, CallFrame& frame, Span where) {
    Value callee = frame.read_slot(in.b);
    std::vector<Value> args = call_arguments(frame, in.b + 1, in.aux, where);
    if (!is_callable(callee)) {
        const Value handler = metamethod_raw(*this, callee, MetaEvent::call);
        if (handler.is_nil())
            fail(where, std::string("attempt to call a ") + callee.type() + " value");
        args.insert(args.begin(), callee);
        callee = handler;
    }
    ResultSink sink;
    sink.frame = &frame;
    sink.base = in.a;
    sink.count = in.c;
    try {
        push_call(callee, std::move(args), sink, where);
    } catch (const YieldSignal&) {
        frame.pc += 1;  // a resume continues after the yielding call
        if (!pending_delivery_) {
            pending_sink_ = sink;
            pending_delivery_ = true;
        }
        throw;
    }
}

inline void Machine::step_return(const Instruction& in, CallFrame& frame, Span where) {
    std::vector<Value> results;
    if (is_open_count(in.b)) {
        results = frame.open_values;
    } else {
        if (in.a > frame.slots.size() || in.b > frame.slots.size() - in.a)
            fail(where, "return range out of range");
        for (std::uint32_t i = 0; i < in.b; ++i) results.push_back(frame.read_slot(in.a + i));
    }
    const ResultSink sink = frame.sink;
    close_frame(frame, 0, Value(), true);
    unregister_frame_roots(frame);
    frames_.pop_back();
    deliver(sink, std::move(results));
}

inline void Machine::set_list(const Instruction& in, CallFrame& frame, Span where) {
    Value table_value = frame.read_slot(in.a);
    Table& table = table_for(table_value, where);
    std::vector<Value> values;
    if (is_open_count(in.aux)) {
        values = frame.open_values;
        reset_open(frame);
    } else {
        if (in.b > frame.slots.size() || in.aux > frame.slots.size() - in.b)
            fail(where, "setlist range out of range");
        values.reserve(in.aux);
        for (std::uint32_t i = 0; i < in.aux; ++i) values.push_back(frame.read_slot(in.b + i));
    }
    const std::uint32_t start = in.c == 0 ? 1u : in.c;
    for (std::size_t i = 0; i < values.size(); ++i) {
        const Value key(static_cast<std::int64_t>(start + i));
        // `raw_set` triggers the heap-installed TableBarrier automatically.
        table.raw_set(key, values[i], where);
    }
}

inline MetaEvent meta_event_from_opcode(std::uint32_t event) {
    switch (event) {
    case CCAMR_MM_INDEX: return MetaEvent::index;
    case CCAMR_MM_NEWINDEX: return MetaEvent::newindex;
    case CCAMR_MM_CALL: return MetaEvent::call;
    case CCAMR_MM_CONCAT: return MetaEvent::concat;
    case CCAMR_MM_LEN: return MetaEvent::len;
    case CCAMR_MM_EQ: return MetaEvent::eq;
    case CCAMR_MM_LT: return MetaEvent::lt;
    case CCAMR_MM_LE: return MetaEvent::le;
    case CCAMR_MM_ADD: return MetaEvent::add;
    case CCAMR_MM_SUB: return MetaEvent::sub;
    case CCAMR_MM_MUL: return MetaEvent::mul;
    case CCAMR_MM_DIV: return MetaEvent::div;
    case CCAMR_MM_IDIV: return MetaEvent::idiv;
    case CCAMR_MM_MOD: return MetaEvent::mod;
    case CCAMR_MM_POW: return MetaEvent::pow;
    case CCAMR_MM_UNM: return MetaEvent::unm;
    case CCAMR_MM_BNOT: return MetaEvent::bnot;
    case CCAMR_MM_BAND: return MetaEvent::band;
    case CCAMR_MM_BOR: return MetaEvent::bor;
    case CCAMR_MM_BXOR: return MetaEvent::bxor;
    case CCAMR_MM_SHL: return MetaEvent::shl;
    case CCAMR_MM_SHR: return MetaEvent::shr;
    case CCAMR_MM_CLOSE: return MetaEvent::close;
    case CCAMR_MM_GC: return MetaEvent::gc;
    case CCAMR_MM_MODE: return MetaEvent::mode;
    case CCAMR_MM_METATABLE: return MetaEvent::metatable;
    case CCAMR_MM_TOSTRING: return MetaEvent::tostring;
    case CCAMR_MM_PAIRS: return MetaEvent::pairs;
    case CCAMR_MM_NAME: return MetaEvent::name;
    default: return MetaEvent::index;
    }
}

inline void Machine::step_metamethod(const Instruction& in, CallFrame& frame, Span where) {
    if (in.aux >= CCAMR_MM_COUNT) fail(where, "metamethod event out of range");
    const MetaEvent event = meta_event_from_opcode(in.aux);
    const Value lhs = frame.read_slot(in.b);
    Value handler = metamethod_raw(*this, lhs, event);
    if (handler.is_nil() && in.op == CCAMR_OP_MM)
        handler = metamethod_raw(*this, frame.read_slot(in.c), event);
    if (handler.is_nil()) fail(where, "metamethod is not present");
    std::vector<Value> args;
    args.push_back(lhs);
    if (in.op == CCAMR_OP_MM) args.push_back(frame.read_slot(in.c));
    std::vector<Value> results = call_captured(handler, std::move(args), where);
    frame.write_slot(in.a, results.empty() ? Value() : results.front());
}

inline Value Machine::call(const Value& fn, std::span<const Value> args, Span where) {
    std::vector<Value> list(args.begin(), args.end());
    std::vector<Value> results = call_captured(fn, std::move(list), where);
    return results.empty() ? Value() : results.front();
}

inline Table* Machine::as_table(const Value& value) { return table_of(value); }

inline Value Machine::raw_metatable(const Value& value) {
    if (value.is_string()) return string_metatable_;
    const Object* object = value.as_object();
    return object == nullptr ? Value() : object->metatable();
}

inline bool Machine::raw_set_metatable(const Value& value, const Value& metatable) {
    Object* object = value.as_object();
    if (object == nullptr) return false;
    if (!metatable.is_nil() && !is_table(metatable)) return false;
    object->set_metatable(metatable);
    return true;
}

inline bool Machine::is_callable(const Value& value) const { return is_function(value); }

inline Value Machine::create_coroutine(const Value& function, Span where) {
    if (!is_callable(function)) fail(where, "coroutine.create: function expected");
    auto* co = new CoroutineState();
    co->owner = this;
    co->function = function;
    co->thread_value = heap_.make_thread(co);
    heap_.register_root(&co->thread_value);
    heap_.register_root(&co->function);
    co->function_rooted = true;
    coroutines_.push_back(co);
    ThreadObject* thread = as_thread_object(co->thread_value);
    if (thread != nullptr) thread->started = false;
    return co->thread_value;
}

inline void Machine::discard_suspended(CoroutineState& co) noexcept {
    for (auto& frame : co.suspended) unregister_frame_roots(*frame);
    co.suspended.clear();
}

inline void Machine::release_coroutine_function(CoroutineState& co) noexcept {
    if (co.function_rooted) {
        heap_.unregister_root(&co.function);
        co.function_rooted = false;
    }
    co.function = Value();
}

inline bool Machine::close_suspended(CoroutineState& co, const Value& handler_error,
                                    Value& error_out) {
    bool ok = true;
    Value current = handler_error;
    for (auto it = co.suspended.rbegin(); it != co.suspended.rend(); ++it) {
        CallFrame& frame = **it;
        const std::size_t base = frames_.size();
        bool failed = false;
        run_frame_closers(frame, current, failed);
        if (failed) {
            error_out = current;  // newest failure replaces the pending error
            ok = false;
        }
        restore_frames(base);
        frame.close_from(0);
        unregister_frame_roots(frame);
    }
    co.suspended.clear();
    return ok;
}

inline std::vector<Value> Machine::resume_coroutine_inner(CoroutineState& co,
                                                          std::vector<Value> args,
                                                          Span where) {
    if (co.is_main || co.running || co.normal)
        throw Error(where, "cannot resume non-suspended coroutine");
    if (co.dead) throw Error(where, "cannot resume dead coroutine");
    CoroutineState* saved_active = active_coroutine_;
    const bool saved_pending = pending_delivery_;
    const ResultSink saved_sink = pending_sink_;
    const std::size_t saved_nested = nested_depth_;
    const std::size_t base = frames_.size();
    // Native re-entry depth is per coroutine too: a deep host call in the
    // parent must not consume the child's stack budget.
    nested_depth_ = 0;
    if (saved_active != nullptr) {
        saved_active->running = false;
        saved_active->normal = true;
    }
    for (auto& frame : co.suspended) frames_.push_back(std::move(frame));
    co.suspended.clear();
    co.frame_base = base;
    active_coroutine_ = &co;
    co.running = true;
    co.normal = false;
    try {
        if (!co.started) {
            co.started = true;
            ResultSink sink;
            sink.count = kOpen;
            push_from_native_ = true;  // `resume` is a native caller
            push_call(co.function, std::move(args), sink, where);
        } else if (co.pending_delivery) {
            co.pending_delivery = false;
            pending_delivery_ = true;
            pending_sink_ = co.pending_sink;
            deliver(pending_sink_, std::move(args));
            pending_delivery_ = false;
        }
        pending_delivery_ = false;
        // Resume values may complete a protected call whose body was a native
        // that yielded (`pcall(coroutine.yield, ...)`); finish it before the
        // outer frame continues, otherwise its slots still hold stale values.
        complete_protections();
        run_until(base);
        complete_protections();
    } catch (const YieldSignal& signal) {
        co.pending_delivery = pending_delivery_;
        co.pending_sink = pending_sink_;
        // `suspended` is bottom-to-top so that resuming restores the ordinary
        // call order; a yield inside a callee must not promote it above its
        // caller.
        while (frames_.size() > base) {
            co.suspended.insert(co.suspended.begin(), std::move(frames_.back()));
            frames_.pop_back();
        }
        co.running = false;
        if (saved_active != nullptr) {
            saved_active->normal = false;
            saved_active->running = true;
        }
        active_coroutine_ = saved_active;
        nested_depth_ = saved_nested;
        pending_delivery_ = saved_pending;
        pending_sink_ = saved_sink;
        return signal.values;
    } catch (...) {
        // Capture the exact Lua error value while the frames are still live.
        Value error_value;
        try {
            throw;
        } catch (const LuaError& error) {
            error_value = lua_error_value(error);
        } catch (const StateError& error) {
            error_value = Value(protect_error_text(error));
        } catch (const Error& error) {
            error_value = Value(protect_error_text(error));
        } catch (const std::bad_alloc&) {
            error_value = Value(std::string("out of memory"));
        } catch (const std::exception& error) {
            error_value = Value(std::string(error.what()));
        } catch (...) {
            error_value = Value(std::string("unknown error"));
        }
        // `suspended` is bottom-to-top so that resuming restores the ordinary
        // call order; a yield inside a callee must not promote it above its
        // caller.
        while (frames_.size() > base) {
            co.suspended.insert(co.suspended.begin(), std::move(frames_.back()));
            frames_.pop_back();
        }
        co.protections.clear();
        Value close_error;
        const bool closed = close_suspended(co, error_value, close_error);
        co.failed = true;
        co.last_error = closed ? error_value : close_error;
        co.running = false;
        co.dead = true;
        release_coroutine_function(co);
        if (saved_active != nullptr) {
            saved_active->normal = false;
            saved_active->running = true;
        }
        active_coroutine_ = saved_active;
        nested_depth_ = saved_nested;
        pending_delivery_ = saved_pending;
        pending_sink_ = saved_sink;
        throw;
    }
    while (frames_.size() > base) {
        co.suspended.push_back(std::move(frames_.back()));
        frames_.pop_back();
    }
    co.running = false;
    co.dead = true;
    co.failed = false;
    co.last_error = Value();
    co.protections.clear();
    std::vector<Value> results = std::move(last_results_);
    last_results_.clear();
    release_coroutine_function(co);
    if (saved_active != nullptr) {
        saved_active->normal = false;
        saved_active->running = true;
    }
    active_coroutine_ = saved_active;
    nested_depth_ = saved_nested;
    pending_delivery_ = saved_pending;
    pending_sink_ = saved_sink;
    return results;
}

inline std::vector<Value> Machine::wrapper_call(CoroutineState& co, std::vector<Value> args,
                                               Span where) {
    return resume_coroutine_inner(co, std::move(args), where);
}

inline ValueList Machine::resume_coroutine_results(const Value& thread, const Value* args,
                                                    std::size_t n, Span where) {
    ValueList out;
    if (!is_thread(thread)) {
        out.push_back(Value(false));
        out.push_back(Value(std::string("bad argument #1 to 'resume' (thread expected, got ") +
                            thread.type() + ")"));
        return out;
    }
    ThreadObject* object = as_thread_object(thread);
    CoroutineState* co = object == nullptr ? nullptr : static_cast<CoroutineState*>(object->coroutine);
    if (co == nullptr) {
        out.push_back(Value(false));
        out.push_back(Value(std::string("cannot resume dead coroutine")));
        return out;
    }
    std::vector<Value> list;
    list.reserve(n);
    for (std::size_t i = 0; i < n; ++i) list.push_back(args[i]);
    try {
        const std::vector<Value> results = resume_coroutine_inner(*co, std::move(list), where);
        out.push_back(Value(true));
        for (const Value& value : results) out.push_back(value);
    } catch (const LuaError& error) {
        out.push_back(Value(false));
        out.push_back(co->failed ? co->last_error : lua_error_value(error));
    } catch (const StateError& error) {
        out.push_back(Value(false));
        out.push_back(co->failed ? co->last_error : Value(protect_error_text(error)));
    } catch (const Error& error) {
        out.push_back(Value(false));
        out.push_back(co->failed ? co->last_error : Value(protect_error_text(error)));
    } catch (const std::bad_alloc&) {
        out.push_back(Value(false));
        out.push_back(Value(std::string("out of memory")));
    } catch (const std::exception& error) {
        out.push_back(Value(false));
        out.push_back(Value(std::string(error.what())));
    } catch (...) {
        out.push_back(Value(false));
        out.push_back(Value(std::string("unknown error")));
    }
    return out;
}

inline Value Machine::resume_coroutine(const Value& thread, const Value* args, std::size_t n,
                                       Span where) {
    if (!is_thread(thread)) fail(where, "coroutine expected");
    const ValueList results = resume_coroutine_results(thread, args, n, where);
    if (results.empty() || !results[0].truthy()) {
        state_->record_error(ErrorKind::runtime, where, "cannot resume dead coroutine");
        return Value();
    }
    return results.size() > 1 ? results[1] : Value();
}

inline Value Machine::coroutine_status(const Value& thread, Span where) {
    ThreadObject* object = is_thread(thread) ? as_thread_object(thread) : nullptr;
    CoroutineState* co = object == nullptr ? nullptr : static_cast<CoroutineState*>(object->coroutine);
    if (co == nullptr) return Value("dead");
    if (co->is_main) return Value(active_coroutine_ == nullptr ? "running" : "normal");
    if (co->running) return Value("running");
    if (co->normal) return Value("normal");
    if (co->dead) return Value("dead");
    (void)where;
    return Value("suspended");
}

inline ValueList Machine::coroutine_running_results(Span) {
    ValueList out;
    if (active_coroutine_ == nullptr) {
        out.push_back(main_coroutine_.thread_value);
        out.push_back(Value(true));
    } else {
        out.push_back(active_coroutine_->thread_value);
        out.push_back(Value(false));
    }
    return out;
}

inline Value Machine::coroutine_running(Span where) {
    const ValueList out = coroutine_running_results(where);
    return out.empty() ? Value() : out[0];
}

inline ValueList Machine::coroutine_close_results(const Value& thread, Span where) {
    ValueList out;
    ThreadObject* object = is_thread(thread) ? as_thread_object(thread) : nullptr;
    CoroutineState* co = object == nullptr ? nullptr : static_cast<CoroutineState*>(object->coroutine);
    if (co == nullptr) {
        out.push_back(Value(true));  // already closed
        return out;
    }
    if (co->is_main) {
        if (active_coroutine_ != nullptr) throw Error(where, "cannot close a normal coroutine");
        throw Error(where, "cannot close a running coroutine");
    }
    if (co->running) throw Error(where, "cannot close a running coroutine");
    if (co->normal) throw Error(where, "cannot close a normal coroutine");
    if (co->dead) {
        out.push_back(Value(!co->failed));
        if (co->failed) out.push_back(co->last_error);
        return out;
    }
    Value error;
    const bool closed = close_suspended(*co, Value(), error);
    co->protections.clear();
    co->dead = true;
    co->started = true;
    co->pending_delivery = false;
    co->normal = false;
    release_coroutine_function(*co);
    if (object != nullptr) object->dead = true;
    if (!closed) {
        co->failed = true;
        co->last_error = error;
        out.push_back(Value(false));
        out.push_back(error);
        return out;
    }
    out.push_back(Value(true));
    return out;
}

inline Value Machine::coroutine_close(const Value& thread, Span where) {
    const ValueList out = coroutine_close_results(thread, where);
    return out.empty() ? Value() : out[0];
}

inline Value Machine::coroutine_isyieldable() const {
    return Value(active_coroutine_ != nullptr && !active_coroutine_->is_main &&
                 protected_depth_ == 0);
}

inline Value Machine::create_wrapper(const Value& function, Span where) {
    if (!is_function(function)) {
        fail(where, std::string("bad argument #1 to 'coroutine.wrap' (function expected, got ") +
                        function.type() + ")");
    }
    const Value thread = create_coroutine(function, where);
    ThreadObject* object = as_thread_object(thread);
    CoroutineState* co = object == nullptr ? nullptr : static_cast<CoroutineState*>(object->coroutine);
    if (co == nullptr) fail(where, "coroutine.wrap: cannot create coroutine");
    Value value = heap_.make_function();
    FunctionObject* wrapper = as_function_object(value);
    prototypes_.push_back(FunctionPrototype{kNoParent, nullptr, nullptr});
    wrapper->prototype = &prototypes_.back();
    wrappers_.emplace(wrapper->prototype, co);
    return value;
}

}  // namespace vm_detail

/// Reference interpreter facade. Keeps the scaffold's `execute(const Program&)`
/// callable and adds a `State`-aware overload used by `state_execute`.
class VM {
public:
    explicit VM(Limits limits = {}) : limits_(limits) {}

    Value execute(const Program& program) const {
        State state;
        state.set_limits(limits_);
        return execute(state, program);
    }

    Value execute(State& state, const Program& program) const {
        vm_detail::Machine machine(state, program, limits_);
        return vm_detail::retain_execution_result(machine.execute_program());
    }

    /// Retained variants: see `ExecResult`. They own a copy of `program`; the
    /// `State&` overload borrows the caller's state, the other one owns a state
    /// with `limits_`.
    ExecResult execute_retained(const Program& program) const {
        StateOptions options;
        options.limits = limits_;
        auto machine = vm_detail::Machine::retained_owned(std::move(options), program, limits_);
        Value value = machine->execute_program();
        return ExecResult(std::move(machine), std::move(value));
    }

    ExecResult execute_retained(State& state, const Program& program) const {
        auto machine = vm_detail::Machine::retained_on(state, program, limits_);
        Value value = machine->execute_program();
        return ExecResult(std::move(machine), std::move(value));
    }

    const Limits& limits() const noexcept { return limits_; }

private:
    Limits limits_{};
};

/// Parse, lower, compile, verify and execute a chunk. The entry point frozen by
/// the scaffold/contract; unsupported input fails before or during execution.
/// The state is created here with default (`StateOptions`) capabilities, so it
/// is **sandboxed**: no filesystem, process, environment or native modules.
/// Use the `StateOptions` overload (or `State&` overload) to opt in explicitly.
inline Value run_named(std::string_view source, std::string_view source_name, Limits limits = {});

inline Value run(std::string_view source, Limits limits = {}) {
    return VM(limits).execute(compile(source, limits));
}

/// Runs a chunk with an explicit chunk name (`@file.lua`, `=id`, or literal
/// source text) so error and traceback positions render like Lua's.
inline Value run_named(std::string_view source, std::string_view source_name, Limits limits) {
    return VM(limits).execute(compile(source, std::string(source_name), limits));
}

/// Run a chunk with caller-chosen limits *and* host capabilities. The standard
/// library is installed automatically; capability checks still gate every host
/// operation.
inline Value run(std::string_view source, StateOptions options) {
    State state(std::move(options));
    return VM(state.limits()).execute(state, compile(source, state.limits()));
}

/// Run a chunk on a caller-owned state (limits and capabilities already set),
/// installing the standard library if it is not there yet.
inline Value run(State& state, std::string_view source) {
    return VM(state.limits()).execute(state, compile(source, state.limits()));
}

}  // namespace ccamr
