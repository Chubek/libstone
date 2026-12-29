#pragma once
/// @file vm.hpp
/// @implstring Reference interpreter for verified CCAMR bytecode (completion
/// phase 3/4 execution). It is the correctness oracle for later backends: no
/// host C recursion for ordinary calls or tail calls, explicit slot files,
/// shared upvalue cells, open multi-result lists, defensive operand checks on
/// top of `verify(Program)`, instruction/frame/slot budgets and a per-machine
/// GC heap with registered roots. The VMWeave tape dispatcher shares these
/// frame and opcode semantics. The interpreter is not a sandbox.
/// Lua `pcall`/`xpcall` are a VM seam (`Machine::protected_call`): every caught
/// failure becomes the exact Lua error value and the frame stack, GC roots and
/// native nesting are restored. Yields across that seam are refused explicitly.
/// Coroutines are cooperative machines over the same frame vector: `resume`
/// delivers the full result list, `wrap` forwards errors unchanged, `status`
/// distinguishes running/normal/suspended/dead, `close` runs `__close`, and each
/// coroutine has its own instruction/stack budget and rooted stack. Normative
/// opcode and coroutine semantics, divergences: docs/vm.md.
/// `debug.getinfo` reads its data from the VM seam
/// `__ccamr.debug.getinfo` (`Machine::debug_getinfo`): level 0 is the running
/// native function, the retained Lua frames follow innermost first, each real
/// C function call owns one level (and is named from the call site that entered
/// it), a metamethod the interpreter invokes for a bytecode operation keeps the
/// caller's level as in Lua, and nothing below the active coroutine's base frame
/// is described.
#include "bytecode.hpp"
#include "lua_dump.hpp"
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
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <exception>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "stdlib_meta.hpp"
#include "stdlib_ppx.hpp"
#include "stdlib_csp.hpp"
#include "stdlib_functools.hpp"
#include "stdlib_typing.hpp"

namespace ccamr {

namespace vmweave {
class TapeExecutor;
}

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
/// `os`, `package`, `coroutine`, `debug` and the CCAMR extension libraries are
/// callable from Lua without manual registration. Idempotent per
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
    added += meta::register_library(state);
    added += ppx::register_library(state);
    added += csp::register_library(state);
    added += functools::register_library(state);
    added += typing::register_library(state);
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
    Value function{};
    diagnostic_detail::Name name{};
    Value error{};
    bool unwinding = false;
    Span where{};                ///< call-site span for the handler call
    bool calling = false;       ///< push_call has not returned from this native yet
    /// Body/handler results. A std::deque-owned record gives this vector a
    /// stable address, which is what `ResultSink::collect` points at.
    std::vector<Value> collected{};
};

/// Opaque coroutine record referenced by `ThreadObject::coroutine`. Owned by
/// the machine recorded in `owner`; a thread Value alone is not enough to run
/// code (the closure and its shared upvalues live in the owning machine).
struct CoroutineState {
    struct Transfer {
        Value* values;
        std::size_t first, count;
    };
    struct Hook {
        bool enabled = false;
        std::string mask;
        int count = 0;
        int remaining = 0;
        bool running = false;
        Transfer* transfer = nullptr;
        CallFrame* subject = nullptr;  // nullptr for a C frame
    } hook;
    void* owner = nullptr;  ///< `vm_detail::Machine*`
    Value function{};
    Value thread_value{};
    bool started = false;
    bool dead = false;
    bool running = false;
    bool normal = false;  ///< resumed another coroutine and is waiting for it
    bool is_main = false; ///< the machine's main thread record
    bool pending_delivery = false;
    bool failed = false;      ///< died from an error (close reports it again)
    Value last_error{};       ///< exact Lua error value of the failure
    std::size_t frame_base = 0;     ///< frame index this coroutine started at
    std::size_t instructions = 0;   ///< per-coroutine instruction budget usage
    std::size_t native_callbacks = 0; ///< synchronous callbacks cannot suspend this coroutine
    ResultSink pending_sink{};
    Value yielding_native{};
    diagnostic_detail::Name yielding_name{};
    Span yield_span{};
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
    MetaEvent::mode,    MetaEvent::arrow,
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
class Machine final : public MetamethodHost, public stdlib::io::methods::FileState {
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
    ProtectedCallOutcome protected_call(const Value& fn, std::vector<Value> args, Span where,
                                        const Value& handler = {});
    /// Starts a resumable protected call inside the active coroutine: pushes a
    /// `ProtectedFrame` and the body frame, then completes it immediately if the
    /// body was a native. A yield propagates out with the record intact.
    void start_protected_call(const Value& fn, std::vector<Value> args,
                              const ResultSink& outer, Span where,
                              const Value& handler, const Value& function,
                              const diagnostic_detail::Name* name);
    /// Completes every record whose body has returned, innermost first.
    void complete_protections();
    /// Turns the in-flight exception into a Lua error value and routes it to
    /// the innermost protected record; false when no record covers `floor`.
    bool handle_protected_failure(std::size_t floor);
    /// Applies an error value to `rec`: runs the xpcall handler or delivers
    /// `false, err` to the enclosing sink.
    void protected_failure(ProtectedFrame& rec, Value error);
    void step_unwind(ProtectedFrame& rec);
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
    Value coroutine_isyieldable(const Value& thread = {}) const;
    /// True only while a non-main coroutine is executing (a yield point).
    bool in_coroutine() const noexcept {
        return active_coroutine_ != nullptr && !active_coroutine_->is_main;
    }

    // --- MetamethodHost -------------------------------------------------
    Value call(const Value& fn, std::span<const Value> args, Span where) override;
    void call_finalizer(const Value& fn, const Value& object) override;
    Table* as_table(const Value& value) override;
    Value raw_metatable(const Value& value) override;
    bool raw_set_metatable(const Value& value, const Value& metatable) override;
    bool is_callable(const Value& value) const override;

    const Program& program() const noexcept { return *program_; }
    const GcHeap& heap() const noexcept { return heap_; }
    GcHeap& heap() noexcept { return heap_; }
    const State* state() const noexcept { return state_; }
    void set_cancel_flag(const std::atomic_bool* flag) noexcept { cancel_flag_ = flag; }
    void reset_main_budget() {
        if (!frames_.empty() || active_coroutine_ != nullptr)
            raise(ErrorKind::invalid_argument, Span{}, "fresh budget requires an idle retained machine");
        main_instructions_ = 0;
        main_coroutine_.instructions = 0;
    }
    std::size_t instruction_count() const noexcept { return instructions_; }
    std::size_t max_frames() const noexcept { return max_frames_; }

private:
    friend struct CoroutineState;
    friend class ExecResult;
    friend class vmweave::TapeExecutor;

    /// Owned-state constructor: the machine copies `program` and owns a State.
    Machine(StateOptions options, Program program, Limits limits);
    /// Borrowed-state, owned-program constructor used by `retained_on`.
    struct OwnedProgramTag {};
    Machine(State& state, Program program, Limits limits, OwnedProgramTag);
    /// Shared constructor body for every overload above.
    void initialize();

    [[noreturn]] void fail(Span where, std::string message) const;
    [[noreturn]] void fail_limit(Span where, std::string message) const;
    void tick(Span where);

    Value globals_value() const noexcept { return globals_; }
    void install_globals();
    void install_coroutine_seams();
    void install_table_seams();
    void install_library_seams();
    void install_loading_seams();
    ValueList debug_upvalues(std::string_view operation, std::span<const Value> args, Span where);
    /// `debug.getinfo`'s data seam. `subject` is an integer stack level or a
    /// function value, `what` is the already validated option string. Returns
    /// alternating field/value pairs for the library to write into its table,
    /// or the single value nil when the level has no frame. Raises
    /// `ArgumentError` for an unknown option letter, exactly like Lua.
    ValueList debug_getinfo(const Value& thread, const Value& subject, std::string_view what,
                            Span where);
    /// One retained stack level, resolved the way `error`'s level walk resolves
    /// it: level 0 is the running native function, then the Lua frames innermost
    /// first, with one level consumed at every native (C) call boundary.
    struct DebugLevel {
        enum class Kind { none, native, lua } kind = Kind::none;
        CallFrame* frame = nullptr;
        bool running_native = false;
    };
    DebugLevel debug_level(std::int64_t level) const;
    /// Installs `{ __index = string }` as the shared metatable of every string
    /// value so method syntax works without touching the `string` table.
    void install_string_metatable();
    /// Registers the multi-result natives for every pure-library name (and the
    /// hidden iterator entry points) in `State::libraries()`.
    void register_multi_natives();
    Value make_native(NativeFn fn, std::string_view name);
    Value make_multi_native(NativeMultiFn fn, std::string_view name);
    Value capture_native(const Value& function, std::span<const Value> captures);
    Value make_closure(std::uint32_t proto_index, std::vector<std::shared_ptr<UpvalueCell>> cells,
                       std::shared_ptr<const Program> owned = {});
    ValueList load_chunk(std::span<const Value> args, Span where);
    ValueList load_file(std::span<const Value> args, Span where, std::string_view operation);
    ValueList compile_chunk(std::string_view source, std::string name, std::string_view mode,
                            Value environment, Span where, lua_chunk_detail::Refill refill = {});
    ValueList compile_file(const std::string& path, std::string_view mode,
                           Value environment, Span where);
    ValueList compile_file_source(std::string source, std::string name, std::string_view mode,
                                  Value environment, Span where);
    static ValueList dofile_native(State&, std::span<const Value>, Span);
    Value dofile_chunk(std::span<const Value> args, Span where);
    ValueList require_chunk(std::span<const Value> args, Span where);
    ValueList search_module_path(std::span<const Value> args, Span where, bool native);

    std::shared_ptr<UpvalueCell> new_cell(Value value);

    /// Push a frame (or invoke a native) for `fn`. Results are delivered to
    /// `sink`; native calls deliver immediately.
    void push_call(const Value& fn, std::vector<Value> args, ResultSink sink, Span where,
                   const diagnostic_detail::Name* call_name = nullptr, bool protected_boundary = false,
                   const CallFrame* replaced = nullptr);
    [[noreturn]] void native_argument_error(const stdlib::detail::ArgumentError& error,
                                            const FunctionPrototype& fn,
                                            const diagnostic_detail::Name* call_name,
                                            const std::vector<Value>& args);
    void deliver(const ResultSink& sink, std::vector<Value> results);
    void write_sink(const ResultSink& sink, const std::vector<Value>& results);
    void reset_open(CallFrame& frame);
    void set_open(CallFrame& frame, std::vector<Value> values, std::uint32_t base);
    bool close_frame(CallFrame& frame, std::uint32_t first, Span where);
    void invoke_closer(CallFrame& frame, std::uint32_t slot, const Value& error);
    /// Runs the frame's `__close` handlers in reverse declaration order,
    /// continuing after a handler failure and replacing `error` with the newest
    /// failure (`failed` records that a replacement happened).
    void run_frame_closers(CallFrame& frame, Value& error, bool& failed,
                           const Value& handler = {}, Span where = {});
    /// Unwinds every frame above `base`, running `__close` top frame first and
    /// replacing `error` when a handler raises. Always releases the frames.
    void unwind_to(std::size_t base, Value& error, bool* replaced = nullptr,
                   const Value& handler = {}, Span where = {});
    Value handle_error(const Value& handler, Value error, Span where);
    void register_frame_roots(CallFrame& frame);
    void unregister_frame_roots(CallFrame& frame);

    /// Invokes `fn` from a C++ seam and returns its results. `native_boundary`
    /// records a real C function call in the caller's level numbering (Lua gives
    /// every C function its own stack level); a metamethod that the VM calls on
    /// the caller's behalf is **not** such a boundary, because Lua invokes it
    /// from the caller's own frame.
    std::vector<Value> call_captured(const Value& fn, std::vector<Value> args, Span where,
                                     bool protected_boundary = false,
                                     bool native_boundary = true, const diagnostic_detail::Name* name = nullptr);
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
    /// Releases a dead coroutine's rooted closure reference.
    void run_until(std::size_t base);

    void step();
    CoroutineState::Hook& current_hook() {
        return (active_coroutine_ ? *active_coroutine_ : main_coroutine_).hook;
    }
    ValueList configure_hook(bool set, std::span<const Value> args, Span where);
    ValueList debug_local(bool set, std::span<const Value> args, Span where);
    void hook_event(char mask, const char* event, Span where, Value line = {}, bool native = false,
                    CoroutineState::Transfer transfer = {});
    CoroutineState::Transfer* hook_transfer(const DebugLevel& level) {
        auto& hook = current_hook();
        if (level.kind == DebugLevel::Kind::lua && level.frame == hook.subject) return hook.transfer;
        if (level.kind == DebugLevel::Kind::native && !hook.subject && level.frame &&
            level.frame->call_name.kind == diagnostic_detail::NameKind::hook) return hook.transfer;
        return nullptr;
    }
    // Tape-owned frames use a generated dispatcher. Other frames continue
    // through the reference dispatcher below.
    bool (*tape_step_)(void*, Machine&, CallFrame&) = nullptr;
    void* tape_context_ = nullptr;
    template<ccamr_opcode Op = CCAMR_OP_COUNT>
    void execute_instruction(const Instruction& in, CallFrame& frame, Span where);
    const diagnostic_detail::OperandNames& operand_names(const CallFrame& frame) const;
    void resolve_lua_callee(Value& callee, std::vector<Value>& args,
                            const diagnostic_detail::Name& name, Span where,
                            bool protected_boundary = false);
    void step_call(const Instruction& in, CallFrame& frame, Span where);
    void step_return(const Instruction& in, CallFrame& frame, Span where);
    void step_metamethod(const Instruction& in, CallFrame& frame, Span where);

    Value read_constant(const Prototype& proto, std::uint32_t index, Span where) const;
    Table& table_for(const Value& value, Span where) const;
    Value table_get(const Value& object, const Value& key, Span where, bool raw,
                    const diagnostic_detail::Name& name = {});
    void table_set(const Value& object, const Value& key, Value value, Span where, bool raw,
                   const diagnostic_detail::Name& name = {});
    void set_list(const Instruction& in, CallFrame& frame, Span where);
    Value get_field(const Value& object, const Value& key, Span where, bool raw,
                    const diagnostic_detail::Name& name = {});

    void coroutine_yield_now(std::vector<Value> values);

    /// Drops every frame above `base`, releasing its GC root ranges.
    void restore_frames(std::size_t base);
    /// `source:line: ` for a known source name; empty otherwise (no chunk name).
    const std::string& current_source_name() const;
    std::string position_prefix(Span where, const std::string& source) const;
    /// Resolves `error`'s positive `level` exactly like Lua 5.4: level 1 is
    /// the running instruction (the `error` call itself), level 2 its caller,
    /// and so on. A native (C) call boundary between two Lua frames occupies a
    /// level with no source, so it produces no `source:line:` prefix. Returns
    /// false when the level has no Lua source (level 0, a C boundary, or past
    /// the outermost chunk).
    const CallFrame* error_level_frame(std::int64_t level, Span call_where, Span& out) const;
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
    /// result list of active frames. Suspended frames are traced from their
    /// thread object instead. Declared after `heap_` so it is destroyed first.
    GcRootScope frame_root_scope_{heap_};
    struct FrameRootIds {
        GcHeap::RootRangeId slots = static_cast<GcHeap::RootRangeId>(-1);
        GcHeap::RootRangeId varargs = static_cast<GcHeap::RootRangeId>(-1);
        GcHeap::RootRangeId closure = static_cast<GcHeap::RootRangeId>(-1);
        GcHeap::RootRangeId native_caller = static_cast<GcHeap::RootRangeId>(-1);
        GcHeap::RootRangeId open = static_cast<GcHeap::RootRangeId>(-1);
    };
    std::unordered_map<const CallFrame*, FrameRootIds> frame_root_ids_{};

    std::vector<std::unique_ptr<CallFrame>> frames_{};
    /// The native function whose body is running right now, with the name its
    /// call site used and the function value itself. `debug.getinfo` describes
    /// level 0 -- the running C function -- from these, exactly as
    /// `lua_getstack(L, 0, ...)` does.
    struct ActiveNative {
        const FunctionPrototype* prototype = nullptr;
        diagnostic_detail::Name name{};
        Value value{};
    };
    /// Saves and restores `active_native_` around one native invocation, so
    /// nested native calls each see their own function.
    class NativeScope {
    public:
        NativeScope(Machine& machine, const FunctionPrototype& prototype,
                    const diagnostic_detail::Name* name, Value value)
            : machine_(machine), saved_(std::move(machine.active_native_)) {
            machine_.active_native_.prototype = &prototype;
            machine_.active_native_.name = name != nullptr ? *name : diagnostic_detail::Name{};
            machine_.active_native_.value = std::move(value);
        }
        ~NativeScope() { machine_.active_native_ = std::move(saved_); }
        NativeScope(const NativeScope&) = delete;
        NativeScope& operator=(const NativeScope&) = delete;

    private:
        Machine& machine_;
        ActiveNative saved_;
    };
    ActiveNative active_native_{};
    std::size_t max_frames_ = 0;
    std::size_t instructions_ = 0;       ///< total executed (diagnostics)
    const std::atomic_bool* cancel_flag_ = nullptr;
    std::size_t main_instructions_ = 0;  ///< main thread's own budget usage

    std::deque<FunctionPrototype> prototypes_{};
    /// Prototype -> full-result-list native. Keyed by the borrowed descriptor
    /// (stable: `prototypes_` is a deque) so no object identity is needed.
    std::unordered_map<const FunctionPrototype*, NativeMultiFn> multi_natives_{};
    /// Hidden iterator entry points published for `pairs`/`ipairs`/`gmatch`/
    /// `utf8.codes` through the `__ccamr.native.value` seam.
    std::map<std::string, Value> hidden_natives_{};
    /// Lua values other than tables and full userdata share per-type metatables.
    enum SharedType { nil_type, bool_type, number_type, string_type, light_type,
                      function_type, thread_type, shared_type_count };
    std::array<Value, shared_type_count> type_metatables_{};
    Value* shared_metatable(const Value& value);

    Value globals_{};
    Value lua_registry_{};
    Value typing_registry_{};
    Value shutdown_error_{};
    Value package_{};
    Value package_loaded_{};
    Value package_preload_{};
    std::vector<Value> last_results_{};

    // Coroutine bookkeeping for the currently suspended native call.
    CoroutineState* active_coroutine_ = nullptr;
    CoroutineState main_coroutine_{};  ///< records the main thread object
    bool pending_delivery_ = false;
    /// Set immediately before a `push_call` that enters a Lua function from a
    /// native (C) caller, so `CallFrame::native_caller` records the boundary
    /// `error`'s level walk must account for. Consumed by `push_call`.
    bool push_from_native_ = false;
    ResultSink pending_sink_{};
    std::size_t coroutine_boundary_ = 0;
    std::vector<Value> coroutine_results_{};

    std::size_t nested_depth_ = 0;
    std::size_t dispatcher_depth_ = 0; // synchronous native-to-Lua re-entry across all threads
    static constexpr std::size_t handler_frames = 16;
    std::size_t error_frame_limit_ = 0;
    std::size_t base_frame_count_ = 0;

};

}  // namespace vm_detail

// ---------------------------------------------------------------------------
// Frozen seams (declared in state.hpp, defined once here)
// ---------------------------------------------------------------------------

/// Machine behind the current `State`, or nullptr when no VM is executing.
inline vm_detail::Machine* vm_current_machine(State& state) {
    GcHeap* heap = state.gc_heap();
    return heap ? dynamic_cast<vm_detail::Machine*>(heap->metamethod_host()) : nullptr;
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
    return value.is_object() || value.as_light_userdata() ? Value{} : value;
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
    /// Long-lived host sessions get a fresh main-thread instruction budget
    /// for each explicitly submitted command. Suspended coroutine budgets
    /// remain unchanged, and the total diagnostic instruction count is retained.
    Value call_fresh_budget(std::span<const Value> args, const std::atomic_bool* cancel = nullptr) const {
        if (!machine_)
            raise(ErrorKind::invalid_argument, Span{}, "fresh budget requires a retained machine");
        machine_->reset_main_budget();
        machine_->set_cancel_flag(cancel);
        struct ClearCancel { vm_detail::Machine& vm; ~ClearCancel(){ vm.set_cancel_flag(nullptr); } } cleanup{*machine_};
        return call(args);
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
    Program program = bytecode_detail::compile_source(source, limits, options.check_types);
    auto machine = vm_detail::Machine::retained_owned(std::move(options), std::move(program), limits);
    Value value = machine->execute_program();
    return ExecResult(std::move(machine), std::move(value));
}

/// Retained variant of `run(State&, source)`: borrows `state`.
inline ExecResult run_retained(State& state, std::string_view source) {
    Program program =
        bytecode_detail::compile_source(source, state.limits(), state.options().check_types);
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
    if (!machine->coroutine_isyieldable().truthy())
        raise(ErrorKind::runtime, Span{}, "attempt to yield across a C-call boundary");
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
    install_loading_seams();
    install_globals();
    install_string_metatable();
    // The standalone Lua 5.4 interpreter starts in generational mode.
    heap_.set_mode(GcMode::generational);
}

inline Machine::~Machine() {
    // Another retained execution can share this State. Native callbacks must
    // see the closing VM's heap and frames, even if it is released first.
    GcHeap* previous = state_->gc_heap();
    Value previous_globals = state_->globals();
    state_->attach_gc_heap(&heap_);
    state_->attach_globals(globals_);
    if (!frames_.empty()) {
        try {
            GcRoot error(heap_, shutdown_error_);
            unwind_to(0, error.value());
        } catch (...) {
            // Host resource limits can prevent execution of a close handler.
        }
    }
    heap_.finalize_at_close(*this);
    state_->attach_gc_heap(previous == &heap_ ? nullptr : previous);
    state_->attach_globals(previous == &heap_ ? Value() : std::move(previous_globals));
    heap_.unregister_root(&main_coroutine_.thread_value);
}

/// Lua's `luaO_chunkid`: `@name` is a file name, `=name` is verbatim, anything
/// else is literal source text rendered (and truncated) as `[string "..."]`.
inline std::string chunk_id(const std::string& name) {
    if (name.empty()) return "[string \"\"]";
    constexpr std::size_t max_id = 59;  // LUA_IDSIZE includes the terminator
    if (name[0] == '=') return name.substr(1, max_id);
    if (name[0] == '@') {
        if (name.size() <= max_id + 1) return name.substr(1);
        return "..." + name.substr(name.size() - (max_id - 3));
    }
    constexpr std::size_t budget = max_id - 14;  // [string "..."] decoration
    const auto newline = name.find('\n');
    const bool truncated = newline != std::string::npos || name.size() >= budget;
    return "[string \"" + name.substr(0, std::min(newline, budget)) +
           (truncated ? "..." : "") + "\"]";
}

inline void Machine::fail(Span where, std::string message) const {
    const auto& source = current_source_name();
    message = position_prefix(where, source) + message;
    throw Error(where, std::move(message), ErrorCategory::runtime,
                source);
}

inline void Machine::fail_limit(Span where, std::string message) const {
    throw Error(where, std::move(message), ErrorCategory::limit,
                current_source_name());
}

inline void Machine::tick(Span where) {
    if (cancel_flag_ && cancel_flag_->load(std::memory_order_relaxed)) fail_limit(where, "execution cancelled");
    // Each coroutine has its own instruction budget: one coroutine exhausting
    // its budget must not consume the caller's or vice versa.
    std::size_t& counter =
        active_coroutine_ != nullptr ? active_coroutine_->instructions : main_instructions_;
    if (counter >= limits_.instructions) fail_limit(where, "instruction budget exhausted");
    ++counter;
    ++instructions_;
}

inline Value Machine::make_native(NativeFn fn, std::string_view name) {
    Value value = heap_.make_function();
    FunctionObject* object = as_function_object(value);
    prototypes_.push_back(FunctionPrototype{kNoParent, fn, nullptr, {}, std::string(name)});
    object->prototype = &prototypes_.back();
    return value;
}

/// A multi-result native carries no single-value entry point: `push_call`
/// resolves `multi_natives_` before it inspects `FunctionPrototype::native`.
inline Value Machine::make_multi_native(NativeMultiFn fn, std::string_view name) {
    Value value = heap_.make_function();
    FunctionObject* object = as_function_object(value);
    prototypes_.push_back(FunctionPrototype{kNoParent, nullptr, nullptr, {}, std::string(name)});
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
inline ValueList pairs_native(State& s, std::span<const Value> a, Span w) {
    return ValueList(stdlib::base::pairs_fn(s, a, w));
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
/// `handler`. Only its first result is returned; if the handler itself fails the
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
    ProtectedCallOutcome outcome = machine->protected_call(args[0], std::move(rest), where, handler);
    ValueList out;
    out.push_back(Value(outcome.ok));
    if (outcome.ok) {
        for (const Value& value : outcome.results) out.push_back(value);
        return out;
    }
    out.push_back(outcome.error);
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
    state_->register_multi_function("dofile", &Machine::dofile_native);
    state_->register_multi_function("pairs", &pairs_native);
    for (std::size_t i = 0; i < count; ++i)
        state_->register_multi_function(stdlib::kNames[i], table[i]);
    state_->register_multi_function(native_seams::kIterNext, &iter_next_native);
    state_->register_multi_function(native_seams::kIterIpairs, &iter_ipairs_native);
    state_->register_multi_function(native_seams::kIterGmatch, &iter_gmatch_native);
    state_->register_multi_function(native_seams::kIterUtf8, &iter_utf8_native);
    state_->register_multi_function(native_seams::kIterUtf8Lax, &iter_utf8lax_native);
}


inline Value Machine::make_closure(std::uint32_t proto_index,
                                    std::vector<std::shared_ptr<UpvalueCell>> cells,
                                    std::shared_ptr<const Program> owned) {
    Value value = heap_.make_function();
    FunctionObject* object = as_function_object(value);
    FunctionPrototype descriptor;
    descriptor.bytecode = proto_index;
    if (owned) {
        descriptor.owned_program = std::move(owned);
        object->owned_prototype = std::make_shared<FunctionPrototype>(std::move(descriptor));
        object->prototype = object->owned_prototype.get();
    } else {
        prototypes_.push_back(descriptor);
        object->prototype = &prototypes_.back();
    }
    object->shared_upvalues = std::move(cells);
    heap_.account_allocation(object->memory_bytes() - object->accounted_bytes());
    return value;
}

inline std::shared_ptr<UpvalueCell> Machine::new_cell(Value value) {
    auto cell = std::make_shared<UpvalueCell>();
    cell->set(std::move(value));
    return cell;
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
    state_->register_function("__ccamr.coroutine.isyieldable", [](State& st, std::span<const Value> a,
                                                                   Span where) -> Value {
        Machine* machine = vm_current_machine(st);
        if (machine == nullptr) raise(ErrorKind::runtime, where, "coroutine.isyieldable: no VM");
        return machine->coroutine_isyieldable(a.empty() ? Value() : a[0]);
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
    state_->register_function("__ccamr.table.move",
                              [](State& st, std::span<const Value> args, Span where) {
        return stdlib::table::move_sequence(st, args, where, vm_current_machine(st));
    });
    state_->register_function("__ccamr.table.sort",
                              [](State& st, std::span<const Value> args, Span where) {
        auto* machine = vm_current_machine(st);
        if (!machine) raise(ErrorKind::runtime, where, "table.sort: no VM");
        stdlib::table::sort_sequence(st, args, where, machine, [&](const auto& values) {
            return GcRootScope(machine->heap_, values);
        });
        return Value();
    });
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
        // The heap-installed barrier records the changed table automatically.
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
    // `collectgarbage` reaches the machine's collector through this seam.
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
        return gc_control(st, *option, extra, where);
    });
}

inline void Machine::install_globals() {
    globals_ = heap_.make_table();
    heap_.register_root(&globals_);    Table* table = table_of(globals_);
    // Walk dot-separated segments so `meta.rewrite.quote` becomes nested tables
    // (`meta.rewrite.quote`) instead of one `rewrite.quote` key. Internal
    // `__ccamr.*` method values keep the historical one-level layout
    // (`_G.__ccamr["io.read"]`) that `methods::method_value` traverses.
    auto ensure_namespace = [&](std::string_view name) -> Table* {
        if (name.rfind("__ccamr.", 0) == 0) {
            const std::size_t dot = name.find('.');
            if (dot == std::string_view::npos) return table;
            const std::string first(name.substr(0, dot));
            Value existing = table->raw_get(Value(first));
            if (Table* found = table_of(existing)) return found;
            Value created = heap_.make_table();
            table->raw_set(Value(first), created, Span{});
            return table_of(created);
        }
        Table* current = table;
        std::size_t begin = 0;
        while (true) {
            const std::size_t dot = name.find('.', begin);
            if (dot == std::string_view::npos) return current;
            const std::string segment(name.substr(begin, dot - begin));
            Value existing = current->raw_get(Value(segment));
            if (Table* found = table_of(existing)) {
                current = found;
            } else {
                Value created = heap_.make_table();
                current->raw_set(Value(segment), created, Span{});
                current = table_of(created);
            }
            begin = dot + 1;
        }
    };
    auto put = [&](std::string_view name, Value value) {
        Table* target = ensure_namespace(name);
        const bool internal = name.rfind("__ccamr.", 0) == 0;
        const std::size_t dot = internal ? name.find('.') : name.rfind('.');
        const std::string leaf(dot == std::string_view::npos ? std::string(name)
                                                            : std::string(name.substr(dot + 1)));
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
        "math.mininteger", "utf8.charpattern", "package.config"};
    for (const char* name : kRegistryValues) {
        const Value* value = state_->find_value(name);
        if (value != nullptr) put(name, *value);
    }
    const auto init_package_path = [&](const char* field, const char* legacy,
                                       std::string_view default_value) {
        std::string path = stdlib::package::detail::registry_string(*state_, field, default_value);
        if (path == default_value)
            path = stdlib::package::detail::registry_string(*state_, legacy, default_value);
        put(field, Value(std::move(path)));
    };
    init_package_path("package.path", stdlib::package::kPathKey, stdlib::package::kDefaultPath);
    init_package_path("package.cpath", stdlib::package::kCpathKey, "");
    package_ = table->raw_get(Value("package"));
    heap_.register_root(&package_);
    package_loaded_ = heap_.make_table();
    heap_.register_root(&package_loaded_);
    package_preload_ = heap_.make_table();
    heap_.register_root(&package_preload_);
    put("package.loaded", package_loaded_);
    put("package.preload", package_preload_);
    {
        GcRoot searchers(heap_, heap_.make_table());
        auto& list = table_for(searchers.value(), {});
        list.raw_set_int(1, make_multi_native(
            [](State& state, std::span<const Value> args, Span where) -> ValueList {
                auto& machine = *vm_current_machine(state);
                const auto name = stdlib::detail::check_string(args, 0, "searcher", where);
                const auto loader = machine.table_for(machine.package_preload_, where).raw_get(Value(name));
                if (!loader.is_nil()) return {loader, Value(":preload:")};
                return {Value("no field package.preload['" + name + "']")};
            }, "package.preload searcher"));
        list.raw_set_int(2, make_multi_native(
            [](State& state, std::span<const Value> args, Span where) {
                return vm_current_machine(state)->search_module_path(args, where, false);
            }, "package.path searcher"));
        if (state_->capabilities().native_modules)
            list.raw_set_int(3, make_multi_native(
                [](State& state, std::span<const Value> args, Span where) {
                    return vm_current_machine(state)->search_module_path(args, where, true);
                }, "package.cpath searcher"));
        put("package.searchers", searchers.value());
    }
    lua_registry_ = heap_.make_table();
    heap_.register_root(&lua_registry_);
    auto* registry = table_of(lua_registry_);
    registry->raw_set(Value(1), main_coroutine_.thread_value, {});
    registry->raw_set(Value(2), globals_, {});
    registry->raw_set(Value("_LOADED"), package_loaded_, {});
    registry->raw_set(Value("_PRELOAD"), package_preload_, {});
    table->raw_set(Value("_G"), globals_, Span{});
    for (const char* name : {"_G", "coroutine", "debug", "io", "math", "os",
                             "package", "string", "table", "utf8"}) {
        table_of(package_loaded_)->raw_set(Value(name), table->raw_get(Value(name)), Span{});
    }
    state_->attach_globals(globals_);
    namespace file = stdlib::io::methods;
    heap_.register_root(&file_metatable);
    auto publish_stream = [&](const char* name, std::FILE* fp, file::FileKind kind) {
        const Value handle = file::create(*state_, fp, -static_cast<int>(kind), kind, false);
        if (!file::install_metatable(*state_, handle))
            throw Error({}, "missing standard file methods", ErrorCategory::internal);
        put(name, handle);
        return handle;
    };
    input_file = publish_stream("io.stdin", stdin, file::FileKind::stdin_stream);
    output_file = publish_stream("io.stdout", stdout, file::FileKind::stdout_stream);
    publish_stream("io.stderr", stderr, file::FileKind::stderr_stream);
    heap_.register_root(&input_file);
    heap_.register_root(&output_file);
    for (const std::string& name : state_->global_names()) {
        const Value value = state_->get_global(name);
        table->raw_set(Value(name), value, Span{});
    }
}

inline void Machine::install_string_metatable() {
    for (auto& mt : type_metatables_) heap_.register_root(&mt);
    Table* globals = table_of(globals_);
    const Value string_table = globals == nullptr ? Value() : globals->raw_get(Value("string"));
    if (!is_table(string_table)) return;
    type_metatables_[string_type] = heap_.make_table();
    if (Table* metatable = table_of(type_metatables_[string_type]))
        metatable->raw_set(Value("__index"), string_table, Span{});
}

/// Bytecode storage belongs to its closures, and uses the State's logical
/// allocation account as well as the per-compilation frontend limits.
struct LoadedProgram {
    Program program;
    AllocationAccount& account;
    std::size_t charge;

    LoadedProgram(Program code, AllocationAccount& owner, Span where)
        : program(std::move(code)), account(owner),
          charge(sizeof(LoadedProgram) + program.source_name.capacity() +
                 program.functions.capacity() * sizeof(Prototype)) {
        for (const Prototype& proto : program.functions) {
            charge += proto.name.capacity() + proto.code.capacity() * sizeof(Instruction) +
                      proto.spans.capacity() * sizeof(Span) +
                      proto.slots.capacity() * sizeof(SlotInfo) +
                      proto.constants.capacity() * sizeof(Value) +
                      proto.upvalues.capacity() * sizeof(UpvalueDesc) +
                      proto.safepoints.capacity() * sizeof(Safepoint) +
                      proto.regions.capacity() * sizeof(Region) +
                      proto.local_ranges.capacity() * sizeof(LocalDebugRange) +
                      proto.operand_diagnostics.capacity() * sizeof(OperandDiagnostic);
            for (const auto& range : proto.local_ranges) charge += range.name.capacity();
            for (const OperandDiagnostic& entry : proto.operand_diagnostics)
                charge += entry.names.first.text.capacity() + entry.names.second.text.capacity();
            for (const UpvalueDesc& upvalue : proto.upvalues) charge += upvalue.name.capacity();
            for (const Value& constant : proto.constants) {
                if (const auto* string = constant.as_string()) charge += string->capacity();
            }
        }
        account.charge(charge, where);
    }

    ~LoadedProgram() { account.release(charge); }
};

inline ValueList Machine::compile_chunk(std::string_view source, std::string name,
                                        std::string_view mode, Value environment, Span where,
                                        lua_chunk_detail::Refill refill) {
    const bool binary = !source.empty() && source.front() == '\x1b';
    const char format = binary ? 'b' : 't';
    if (mode.find(format) == std::string_view::npos)
        return {Value(), Value(std::string("attempt to load a ") +
                               (binary ? "binary" : "text") + " chunk (mode is '" +
                               std::string(mode) + "')")};
    if (source.substr(0, 2) == "#!")
        return {Value(), Value(position_prefix(Span{}, name) + "unexpected symbol near '#'")};
    if (name.size() > limits_.string_bytes || source.size() > limits_.source_bytes)
        return {Value(), Value("chunk source or name exceeds source byte limit")};

    Program code;
    try {
        // compile verifies the semantic IR and the final executable bytecode.
        code = refill ? read_binary_chunk(source, name, limits_, std::move(refill))
                      : bytecode_detail::compile_source(source, name, limits_,
                                                        state_->options().check_types);
    } catch (const Error& error) {
        if (binary) return {Value(), Value(error.what())};
        Span reported = error.where();
        reported.begin.line = error.reported_line();
        return {Value(), Value(position_prefix(reported, name) + error.what())};
    }
    auto storage = std::make_shared<LoadedProgram>(std::move(code), state_->account(), where);
    const auto main = storage->program.main;
    const auto upvalues = storage->program.functions[main].upvalues.size();
    std::vector<std::shared_ptr<UpvalueCell>> cells;
    if (upvalues != 0) {
        cells.push_back(new_cell(std::move(environment)));
        for (std::size_t i = 1; i < upvalues; ++i) cells.push_back(new_cell(Value()));
    }
    return {make_closure(main, std::move(cells),
                         std::shared_ptr<const Program>(storage, &storage->program))};
}

inline ValueList Machine::load_chunk(std::span<const Value> args, Span where) {
    using namespace stdlib::detail;
    const Value& chunk = arg(args, 0);
    const bool is_reader = is_function(chunk);
    if (!is_reader && !chunk.is_string() && !chunk.is_number())
        arg_error(where, "load", 1, "function or string expected," + got(args, 0));
    const std::string* text = chunk.as_string();
    std::string converted;
    if (!is_reader && text == nullptr) {
        value_tostring(chunk, converted);
        text = &converted;
    }
    if (text != nullptr && text->size() > limits_.source_bytes)
        return {Value(), Value("chunk source exceeds source byte limit")};
    if (args.size() > 1 && args[1].as_string() != nullptr &&
        args[1].as_string()->size() > limits_.string_bytes)
        return {Value(), Value("chunk name exceeds source byte limit")};
    std::string name = args.size() > 1 && !args[1].is_nil()
                           ? check_string(args, 1, "load", where)
                           : (is_reader ? "=(load)" : *text);
    if (args.size() > 2 && args[2].as_string() != nullptr &&
        args[2].as_string()->size() > limits_.string_bytes)
        return {Value(), Value("chunk mode exceeds string byte limit")};
    const std::string mode = args.size() > 2 && !args[2].is_nil()
                                 ? check_string(args, 2, "load", where) : "bt";
    const Value environment = args.size() > 3 ? args[3] : globals_;
    if (!is_reader) return compile_chunk(*text, std::move(name), mode, environment, where);

    GcRoot reader(heap_, chunk);
    GcRoot environment_root(heap_, environment);
    std::string source;
    struct ReaderFailure { Value message; };
    auto append_piece = [&]() -> bool {
        // Even a native reader that emits no Lua instructions uses this budget.
        tick(where);
        auto read = protected_call(chunk, {}, where);
        if (!read.ok) {
            std::string message;
            if (read.error.is_string() || read.error.is_number())
                value_tostring(read.error, message);
            else
                message = std::string("(error object is a ") + read.error.type() + " value)";
            throw ReaderFailure{Value(std::move(message))};
        }
        if (read.results.empty() || read.results[0].is_nil()) return false;
        const Value& first = read.results[0];
        const auto* part = first.as_string();
        if (part == nullptr && first.is_number()) {
            value_tostring(first, converted);
            part = &converted;
        }
        if (part == nullptr) throw ReaderFailure{Value("reader function must return a string")};
        if (part->empty()) return false;
        if (part->size() > limits_.source_bytes - source.size())
            throw ReaderFailure{Value("chunk source exceeds source byte limit")};
        source.append(*part);
        return true;
    };
    try {
        if (append_piece()) {
            if (source.front() == '\x1b') {
                auto refill = [&](std::size_t required) -> std::string_view {
                    while (source.size() < required && append_piece()) {}
                    return source;
                };
                return compile_chunk(source, std::move(name), mode, environment, where, refill);
            }
            if (mode.find('t') != std::string::npos) while (append_piece()) {}
        }
        return compile_chunk(source, std::move(name), mode, environment, where);
    } catch (const ReaderFailure& error) {
        return {Value(), error.message};
    }
}

inline ValueList Machine::load_file(std::span<const Value> args, Span where,
                                    std::string_view operation) {
    stdlib::require_io(*state_, where, operation);
    const bool use_stdin = args.empty() || args[0].is_nil();
    if (const auto* string = stdlib::detail::arg(args, 0).as_string(); string && string->size() > limits_.string_bytes)
        return {Value(), Value("chunk path exceeds string byte limit")};
    const std::string path = use_stdin ? std::string{} : stdlib::detail::check_string(args, 0, operation, where);
    const bool is_dofile = operation == "dofile";
    if (!is_dofile && args.size() > 1 && args[1].as_string() != nullptr &&
        args[1].as_string()->size() > limits_.string_bytes)
        return {Value(), Value("chunk mode exceeds string byte limit")};
    const std::string mode = !is_dofile && args.size() > 1 && !args[1].is_nil()
        ? stdlib::detail::check_string(args, 1, operation, where) : "bt";
    const Value environment = !is_dofile && args.size() > 2 ? args[2] : globals_;
    if (use_stdin) {
        std::FILE* input = state_->capabilities().chunk_stdin;
        if (!input) return {Value(), Value("stdin is not available")};
        const auto cap = std::min(limits_.source_bytes, stdlib::host_max_bytes(*state_));
        std::string source;
        for (int c; (c = std::fgetc(input)) != EOF;) {
            if (source.size() == cap) return {Value(), Value("stdin source exceeds byte limit")};
            source.push_back(static_cast<char>(c));
        }
        if (std::ferror(input)) return {Value(), Value("cannot read stdin")};
        return compile_file_source(std::move(source), "=stdin", mode, environment, where);
    }
    stdlib::require_read(*state_, where, operation, path);
    return compile_file(path, mode, environment, where);
}

inline ValueList Machine::compile_file(const std::string& path, std::string_view mode,
                                       Value environment, Span where) {
    auto file = stdlib::package::detail::read_source_file(
        path, std::min(limits_.source_bytes, stdlib::host_max_bytes(*state_)));
    if (!file.error.empty()) return {Value(), Value(file.error)};
    return compile_file_source(std::move(file.source), "@" + path, mode, environment, where);
}

inline ValueList Machine::compile_file_source(std::string source, std::string name,
                                               std::string_view mode, Value environment, Span where) {
    bytecode_detail::skip_file_header(source);
    return compile_chunk(source, std::move(name), mode, environment, where);
}

inline Value Machine::dofile_chunk(std::span<const Value> args, Span where) {
    const ValueList loaded = load_file(args, where, "dofile");
    if (loaded[0].is_nil()) throw LuaError(where, loaded[1], 0);
    return loaded[0];
}

inline ValueList Machine::dofile_native(State& state, std::span<const Value> args, Span where) {
    return ValueList(stdlib::base::dofile_fn(state, args, where));
}

inline ValueList Machine::require_chunk(std::span<const Value> args, Span where) {
    using namespace stdlib::package;
    stdlib::require_modules(*state_, where, "require");
    const std::string name = stdlib::detail::check_string(args, 0, "require", where);
    if (name.empty() || name.size() > 1024 || name.find('\0') != std::string::npos)
        fail(where, "require: invalid module name");

    const Value key(name);
    Table& loaded = table_for(package_loaded_, where);
    const Value cached = loaded.raw_get(key);
    if (cached.truthy()) return {cached};
    if (cached.is_nil()) {
        if (const Value* host = detail::loaded(*state_, name); host && !host->is_object() &&
                                                              host->truthy())
            return {*host};
    }
    GcRoot searchers(heap_, table_for(package_, where).raw_get(Value("searchers")));
    auto* list = table_of(searchers.value());
    if (!list) fail(where, "'package.searchers' must be a table");
    std::string misses = "module '" + name + "' not found:";
    for (std::int64_t index = 1;; ++index) {
        Value searcher = list->raw_get(Value(index));
        if (searcher.is_nil()) fail(where, std::move(misses));
        tick(where);
        std::vector<Value> search_args{key};
        resolve_lua_callee(searcher, search_args, {}, where);
        auto found = call_captured(searcher, std::move(search_args), where);
        if (found.empty()) continue;
        if (is_function(found.front())) {
            found.resize(2);
            GcRootScope loader_roots(heap_, found);
            const auto results = call_captured(found[0], {key, found[1]}, where);
            Value module = results.empty() ? Value() : results.front();
            if (module.is_nil()) {
                module = loaded.raw_get(key);
                if (module.is_nil()) module = Value(true);
            }
            loaded.raw_set(key, module, where);
            return {module, found[1]};
        }
        if (const auto* miss = found.front().as_string()) {
            constexpr std::size_t max_diagnostic = 1u << 20;
            if (misses.size() > max_diagnostic - 2 ||
                miss->size() > max_diagnostic - misses.size() - 2)
                fail_limit(where, "module search diagnostics exceed byte limit");
            misses += "\n\t" + *miss;
        }
    }
}

inline ValueList Machine::search_module_path(std::span<const Value> args, Span where, bool native) {
    stdlib::require_modules(*state_, where, "require");
    if (native && !state_->capabilities().native_modules)
        raise(ErrorKind::unsupported, where, "require: native module capability denied by host policy");
    const auto name = stdlib::detail::check_string(args, 0, "searcher", where);
    const char* field = native ? "cpath" : "path";
    const Value path_value = table_for(package_, where).raw_get(Value(field));
    const auto* path = path_value.as_string();
    if (!path) fail(where, "'package." + std::string(field) + "' must be a string");
    if (path->size() > 65536) fail_limit(where, "package search path exceeds byte limit");
    std::string found, message;
    if (!stdlib::package::searchpath(*state_, name, *path, ".", "/", found, message))
        return {Value(std::move(message))};
    if (native) raise(ErrorKind::unsupported, where, "require: native C modules are unsupported");
    const ValueList compiled = compile_file(found, "t", globals_, where);
    if (compiled[0].is_nil()) throw LuaError(where, compiled[1], 0);
    return {compiled[0], Value(std::move(found))};
}

inline void Machine::install_loading_seams() {
    if (!state_->find_function(stdlib::detail::kHostLoad))
        state_->register_multi_function(
            stdlib::detail::kHostLoad,
            [](State& state, std::span<const Value> args, Span where) -> ValueList {
                auto* machine = vm_current_machine(state);
                if (!machine) raise(ErrorKind::unsupported, where, "load: no attached VM");
                return machine->load_chunk(args, where);
            });
    if (!state_->find_function(stdlib::detail::kHostLoadFile))
        state_->register_multi_function(
            stdlib::detail::kHostLoadFile,
            [](State& state, std::span<const Value> args, Span where) -> ValueList {
                auto* machine = vm_current_machine(state);
                if (!machine) raise(ErrorKind::unsupported, where, "loadfile: no attached VM");
                return machine->load_file(args, where, "loadfile");
            });
    state_->register_multi_function(
        stdlib::base::kDofile,
        [](State& state, std::span<const Value> args, Span where) -> ValueList {
            auto* machine = vm_current_machine(state);
            if (!machine) raise(ErrorKind::unsupported, where, "dofile: no attached VM");
            return ValueList(machine->call_captured(machine->dofile_chunk(args, where), {}, where));
        });
    state_->register_multi_function(
        stdlib::package::kRequire,
        [](State& state, std::span<const Value> args, Span where) -> ValueList {
            auto* machine = vm_current_machine(state);
            if (!machine) raise(ErrorKind::unsupported, where, "require: no attached VM");
            return machine->require_chunk(args, where);
        });
}

inline ValueList Machine::debug_upvalues(std::string_view operation,
                                         std::span<const Value> args, Span where) {
    using namespace stdlib::detail;
    const bool join = operation == "upvaluejoin";
    if (operation == "setupvalue" && args.size() < 3)
        arg_error(where, operation, 3, "value expected");

    struct Selection {
        FunctionObject* function;
        std::size_t index;
        bool valid;
    };
    const auto select = [&](std::size_t pos) -> Selection {
        const auto index = check_integer(args, pos + 1, operation, where);
        auto* function = as_function_object(arg(args, pos));
        if (function == nullptr || function->prototype == nullptr)
            type_error(where, operation, pos + 1, "function", arg_type(args, pos));
        const bool valid = index > 0 &&
            static_cast<std::uint64_t>(index) <= function->shared_upvalues.size();
        if (!valid && join)
            arg_error(where, operation, pos + 2, "invalid upvalue index");
        return {function, valid ? static_cast<std::size_t>(index - 1) : 0, valid};
    };

    const Selection first = select(0);
    if (!first.valid)
        return operation == "upvalueid" ? ValueList{Value()} : ValueList{};
    auto& cell = first.function->shared_upvalues[first.index];
    if (operation == "upvalueid")
        return {Value(LightUserdata{reinterpret_cast<std::uintptr_t>(cell.get())})};

    const auto& descriptor = *first.function->prototype;
    if (join) {
        const Selection second = select(2);
        if (descriptor.bytecode == kNoParent) arg_error(where, operation, 1, "Lua function expected");
        if (second.function->prototype->bytecode == kNoParent)
            arg_error(where, operation, 3, "Lua function expected");
        const auto& other = second.function->shared_upvalues[second.index];
        heap_.upvalue_write_barrier(other->get());
        cell = other;
        return {};
    }

    const Program* program = descriptor.owned_program ? descriptor.owned_program.get() : program_;
    const Value name = descriptor.bytecode == kNoParent
        ? Value("") : Value(program->functions[descriptor.bytecode].upvalues[first.index].name);
    if (operation == "getupvalue") return {name, cell->get()};
    if (operation != "setupvalue") fail(where, "unknown debug upvalue operation");
    heap_.upvalue_write_barrier(args[2]);
    cell->set(args[2]);
    return {name};
}

inline Machine::DebugLevel Machine::debug_level(std::int64_t level) const {
    DebugLevel out;
    if (level < 0) return out;
    if (level == 0) {
        // `lua_getstack(L, 0, ...)` is the function that is running right now,
        // and during a `debug.getinfo` call that is this library's C function.
        out.kind = DebugLevel::Kind::native;
        out.running_native = true;
        return out;
    }
    // A coroutine owns only the frames at or above its base; the resumer's
    // frames belong to another Lua thread and are not levels of its stack. The
    // main thread's chunk, in contrast, sits under a host (C) call, which the
    // reference reports as its bottom `[C]` level.
    const bool main_thread = active_coroutine_ == nullptr;
    const std::size_t floor = main_thread ? 0 : active_coroutine_->frame_base;
    std::int64_t remaining = level;
    for (std::size_t index = frames_.size(); index > floor;) {
        --index;
        CallFrame& frame = *frames_[index];
        if (frame.unwinding) continue;
        if (--remaining == 0) {
            out.kind = DebugLevel::Kind::lua;
            out.frame = &frame;
            return out;
        }
        if (!main_thread && index == floor) return out;  // coroutine stack exhausted
        // A Lua frame entered from a native function has that C function above
        // it, occupying one level with no Lua frame of its own. `error`'s level
        // walk counts the same boundary, so both agree on level numbers.
        if (frame.native_caller && --remaining == 0) {
            out.kind = DebugLevel::Kind::native;
            out.frame = &frame;
            return out;
        }
    }
    return out;
}

inline ValueList Machine::debug_getinfo(const Value& thread, const Value& subject,
                                        std::string_view what, Span where) {
    using stdlib::detail::arg_error;

    // --- resolve the subject ------------------------------------------------
    // `subject` is either a function value or a stack level that the library
    // already converted with `luaL_checkinteger` semantics.
    const bool function_subject = is_function(subject);
    DebugLevel level;
    if (!function_subject) {
        // The library has already validated `thread`. Frames of a coroutine that
        // is not running are held by its `CoroutineState`, but the C function it
        // yielded through is not, so their level numbers cannot be reproduced
        // without inventing a level; refuse rather than shift every level by one.
        // A function subject is described from its prototype, so any thread is a
        // valid argument for it (Lua moves the function onto that thread).
        if (!thread.is_nil()) {
            const Value running = active_coroutine_ != nullptr ? active_coroutine_->thread_value
                                                              : main_coroutine_.thread_value;
            if (as_thread_object(thread) != as_thread_object(running))
                raise(ErrorKind::unsupported, where,
                      "debug.getinfo: only the running thread's stack can be described; frames of "
                      "a fresh, suspended or dead coroutine are not retained in a describable "
                      "form");
        }
        const auto* number = std::get_if<std::int64_t>(&subject.storage());
        if (number == nullptr)
            raise(ErrorKind::invalid_argument, where, "debug.getinfo: level or function expected");
        level = debug_level(*number);
        if (level.kind == DebugLevel::Kind::none) return {Value()};  // no such level: nil
    }

    // Lua checks the option letters only after the subject resolved to a real
    // function or frame, so an out-of-range level reports nil, not an error.
    const std::size_t what_index = thread.is_nil() ? 2 : 3;
    for (const char letter : what) {
        switch (letter) {
        case 'S': case 'l': case 'u': case 'f': case 't': case 'L': case 'n': case 'r': break;
        default: arg_error(where, "getinfo", what_index, "invalid option");
        }
    }

    // --- one description of the subject ------------------------------------
    struct Description {
        const Prototype* proto = nullptr;  // Lua closure; null for a C function
        const Program* program = nullptr;
        Value function{};                  // `func`, when the value is known
        bool has_function = false;
        std::size_t nups = 0;
        std::int64_t currentline = -1;
        bool tail_call = false;
        diagnostic_detail::Name name{};    // call-site name, when known
        bool has_name = false;
    } info;

    if (function_subject) {
        const FunctionObject* object = as_function_object(subject);
        const FunctionPrototype* descriptor = object == nullptr ? nullptr : object->prototype;
        info.function = subject;
        info.has_function = true;
        if (descriptor != nullptr && descriptor->bytecode != kNoParent) {
            const Program& owner = descriptor->owned_program ? *descriptor->owned_program : *program_;
            if (descriptor->bytecode < owner.functions.size()) {
                info.proto = &owner.functions[descriptor->bytecode];
                info.program = &owner;
            }
        }
        info.nups = info.proto != nullptr
                        ? info.proto->upvalues.size()
                        : (object == nullptr ? 0 : object->shared_upvalues.size());
    } else if (level.kind == DebugLevel::Kind::lua) {
        const CallFrame& frame = *level.frame;
        info.proto = frame.proto;
        info.program = frame.program;
        info.function = frame.closure;
        info.has_function = true;
        info.nups = frame.proto == nullptr ? 0 : frame.proto->upvalues.size();
        info.tail_call = frame.tail_call;
        info.name = frame.call_name;
        info.has_name = frame.call_name.kind != diagnostic_detail::NameKind::none;
        // A frame that is inside a call has already advanced its program
        // counter past the CALL/YIELD that suspended it (the interpreter
        // advances before the callee runs, exactly like Lua's `savedpc`), so
        // the instruction being executed is the preceding one.
        if (frame.proto != nullptr && frame.pc > 0 &&
            frame.pc <= frame.proto->spans.size())
            info.currentline =
                static_cast<std::int64_t>(frame.proto->spans[frame.pc - 1].begin.line);
        if (frame.tracing_instruction && frame.pc < frame.proto->spans.size())
            info.currentline = static_cast<std::int64_t>(frame.proto->spans[frame.pc].begin.line);
    } else {
        // A C level. Level 0 is the native function that is running; any other
        // one is the native call that entered the frame below it, whose name is
        // the name that native call site used.
        if (level.running_native) {
            info.name = active_native_.name;
            info.has_name = active_native_.name.kind != diagnostic_detail::NameKind::none;
            if (!active_native_.value.is_nil()) {
                info.function = active_native_.value;
                info.has_function = true;
            }
        } else if (level.frame != nullptr) {
            info.name = level.frame->native_caller_name;
            info.function = level.frame->native_caller_function;
            info.has_function = !info.function.is_nil();
            info.has_name = info.name.kind != diagnostic_detail::NameKind::none;
        }
    }

    // --- field/value pairs --------------------------------------------------
    ValueList out;
    const auto field = [&](std::string_view key, Value value) {
        out.push_back(Value(std::string(key)));
        out.push_back(std::move(value));
    };
    const auto option = [&](char letter) { return what.find(letter) != std::string_view::npos; };

    if (option('S')) {
        if (info.proto != nullptr && info.program != nullptr) {
            const bool main_chunk =
                info.program->main < info.program->functions.size() &&
                info.proto == &info.program->functions[info.program->main];
            // `linedefined` is the prototype header's first line: 0 for a main
            // chunk compiled from source, while a prototype loaded from a
            // binary chunk carries the header it was dumped with (which also
            // decides `what`, exactly as in Lua).
            std::int64_t linedefined = 0;
            std::int64_t lastlinedefined = 0;
            if (info.proto->definition_line != 0) {
                linedefined = static_cast<std::int64_t>(info.proto->definition_line);
                lastlinedefined = static_cast<std::int64_t>(info.proto->definition_span.end.line);
            } else if (!main_chunk) {
                linedefined = static_cast<std::int64_t>(info.proto->definition_span.begin.line);
                lastlinedefined = static_cast<std::int64_t>(info.proto->definition_span.end.line);
            }
            field("source", Value(info.program->source_name));
            field("short_src", Value(chunk_id(info.program->source_name)));
            field("linedefined", Value(linedefined));
            field("lastlinedefined", Value(lastlinedefined));
            field("what", Value(linedefined == 0 ? "main" : "Lua"));
        } else {
            field("source", Value("=[C]"));
            field("short_src", Value("[C]"));
            field("linedefined", Value(std::int64_t{-1}));
            field("lastlinedefined", Value(std::int64_t{-1}));
            field("what", Value("C"));
        }
    }
    if (option('l')) field("currentline", Value(info.currentline));
    if (option('u')) {
        field("nups", Value(static_cast<std::int64_t>(info.nups)));
        field("nparams",
              Value(info.proto != nullptr ? static_cast<std::int64_t>(info.proto->num_params)
                                          : std::int64_t{0}));
        field("isvararg", Value(info.proto != nullptr ? info.proto->vararg : true));
    }
    if (option('t')) field("istailcall", Value(info.tail_call));
    if (option('f') && info.has_function) field("func", info.function);
    if (option('n')) {
        if (info.has_name) field("name", Value(info.name.text));
        field("namewhat",
              Value(info.has_name ? std::string(diagnostic_detail::kind_label(info.name.kind))
                                  : std::string()));
    }
    if (option('L') && info.proto != nullptr) {
        // Lua's `collectvalidlines`: one key per line that holds code, taken
        // from the retained per-instruction spans. The reference attributes an
        // instruction to the last line of its source construct, so the span's
        // end line is used. Lowered instructions that carry no source span (the
        // `_ENV` upvalue load and scope-closing `CLOSE`s) contribute nothing
        // rather than a made-up line. A C function has no lines, and Lua drops
        // the field for one, so it is simply not emitted.
        //
        // Lua's parser always emits a final `RETURN` attributed to the line of
        // the closing `end` (dead code when the body already returned), so
        // `activelines` contains that line even for a function that falls off no
        // edge. This runtime emits the implicit return only when the body really
        // falls through, so the function's end line is added explicitly to keep
        // the set equal to the reference's.
        Value lines = heap_.make_table();
        GcRoot lines_root(heap_, lines);
        Table* table = table_of(lines);
        if (table != nullptr) {
            for (const Span& span : info.proto->spans) {
                const bool synthetic =
                    span.begin.line == 0 ||
                    (span.begin.offset == 0 && span.end.offset == 0 && span.begin.line == 1 &&
                     span.end.line == 1);
                if (synthetic) continue;
                table->raw_set(Value(static_cast<std::int64_t>(span.end.line)), Value(true),
                               where);
            }
            const std::int64_t end_line =
                static_cast<std::int64_t>(info.proto->definition_span.end.line);
            if (end_line > 0)
                table->raw_set(Value(end_line), Value(true), where);
        }
        field("activelines", lines);
    }
    if (option('r')) {
        const auto* transfer = hook_transfer(level);
        field("ftransfer", Value(static_cast<std::int64_t>(transfer ? transfer->first : 0)));
        field("ntransfer", Value(static_cast<std::int64_t>(transfer ? transfer->count : 0)));
    }
    return out;
}

inline Value Machine::capture_native(const Value& function, std::span<const Value> captures) {
    GcRootScope roots(heap_, captures.data(), captures.size());
    GcRoot value(heap_, heap_.make_function());
    auto* closure = as_function_object(value.value());
    closure->prototype = as_function_object(function)->prototype;
    for (const auto& capture : captures) closure->shared_upvalues.push_back(new_cell(capture));
    heap_.account_allocation(closure->memory_bytes() - closure->accounted_bytes());
    return value.value();
}

inline void Machine::install_library_seams() {
    // A multi-only seam is internal to the library registry and not published
    // as a Lua global. Terms and callbacks are rooted by this VM alone.
    state_->register_multi_function(
        stdlib::typing::detail::kRegistrySeam,
        [](State& state, std::span<const Value>, Span where) -> ValueList {
            Machine* machine = vm_current_machine(state);
            if (machine == nullptr)
                raise(ErrorKind::unsupported, where, "typing: no attached VM");
            if (machine->typing_registry_.is_nil()) {
                namespace typing = stdlib::typing;
                GcHeap& heap = machine->heap_;
                GcRoot registry(heap, heap.make_table());
                GcRoot metatable(heap, heap.make_table());
                Table& methods = *table_of(metatable.value());
                methods.raw_set(Value("__name"), Value("type term"), where);
                methods.raw_set(Value("__metatable"), Value("type term"), where);
                methods.raw_set(Value("__bor"), machine->make_native(
                    &typing::detail::combine<TypeTerm::Kind::union_>, "typing.join"), where);
                methods.raw_set(Value("__band"), machine->make_native(
                    &typing::detail::combine<TypeTerm::Kind::intersection>, "typing.meet"), where);
                methods.raw_set(Value("__arrow"), machine->make_native(
                    &typing::detail::combine<TypeTerm::Kind::arrow>, "typing.arrow"), where);
                methods.raw_set(Value("__call"),
                                machine->make_multi_native(&typing::call, "typing.call"), where);
                Table& fields = *table_of(registry.value());
                fields.raw_set(Value(typing::detail::kMetatable), metatable.value(), where);
                fields.raw_set(Value(typing::detail::kTerms), heap.make_table(), where);
                heap.register_root(&machine->typing_registry_);
                machine->typing_registry_ = registry.value();
            }
            ValueList result;
            result.push_back(machine->typing_registry_);
            return result;
        });
    state_->register_multi_function("__ccamr.string.dump",
        [](State& state, std::span<const Value> args, Span where) -> ValueList {
            auto* machine = vm_current_machine(state);
            auto* closure = as_function_object(stdlib::detail::arg(args, 0));
            if (!machine || !closure || !closure->prototype || closure->prototype->bytecode == kNoParent)
                throw Error(where, "unable to dump given function");
            const auto& descriptor = *closure->prototype;
            const auto& program = descriptor.owned_program ? *descriptor.owned_program : machine->program();
            lua_dump_detail::Writer writer(program, stdlib::detail::arg(args, 1).truthy());
            return {Value(writer.dump(descriptor.bytecode))};
        });
    state_->register_function("debug.getregistry", [](State& state, std::span<const Value>, Span where) {
        if (auto* machine = vm_current_machine(state)) return machine->lua_registry_;
        raise(ErrorKind::unsupported, where, "debug.getregistry: no attached VM");
    });
    state_->register_function("debug.getmetatable", [](State& st, std::span<const Value> a, Span where) {
        if (a.empty()) stdlib::detail::arg_error(where, "getmetatable", 1, "value expected");
        if (auto* machine = vm_current_machine(st)) return machine->raw_metatable(a[0]);
        raise(ErrorKind::unsupported, where, "debug.getmetatable: no attached VM");
    });
    state_->register_function("debug.setmetatable", [](State& st, std::span<const Value> a, Span where) {
        if (a.empty()) stdlib::detail::arg_error(where, "setmetatable", 1, "value expected");
        auto* machine = vm_current_machine(st);
        if (!machine) raise(ErrorKind::unsupported, where, "debug.setmetatable: no attached VM");
        if (a.size() < 2 || !machine->raw_set_metatable(a[0], a[1]))
            stdlib::detail::arg_error(where, "setmetatable", 2, "nil or table expected");
        return a[0];
    });
    state_->register_multi_function("__ccamr.debug.getlocal",
        [](State& state, std::span<const Value> args, Span where) -> ValueList {
            if (auto* machine = vm_current_machine(state)) return machine->debug_local(false, args, where);
            raise(ErrorKind::unsupported, where, "debug.getlocal: no attached VM");
        });
    state_->register_multi_function("__ccamr.debug.setlocal",
        [](State& state, std::span<const Value> args, Span where) -> ValueList {
            if (auto* machine = vm_current_machine(state)) return machine->debug_local(true, args, where);
            raise(ErrorKind::unsupported, where, "debug.setlocal: no attached VM");
        });
    state_->register_function(stdlib::debug::kFramesSeam,
        [](State& state, std::span<const Value>, Span) {
            auto* machine = vm_current_machine(state);
            std::string text;
            if (machine) for (std::int64_t n = 1;; ++n) {
                const auto level = machine->debug_level(n);
                if (level.kind == DebugLevel::Kind::none) break;
                if (!text.empty()) text += '\n';
                if (level.kind == DebugLevel::Kind::native) {
                    text += "\t[C]: in ?";
                    continue;
                }
                const auto& frame = *level.frame;
                const auto pc = frame.pc && !frame.tracing_instruction ? frame.pc - 1 : frame.pc;
                const auto source = chunk_id(frame.program->source_name);
                text += "\t" + source + ":";
                if (pc < frame.proto->spans.size()) text += std::to_string(frame.proto->spans[pc].begin.line) + ":";
                if (frame.call_name.kind != diagnostic_detail::NameKind::none)
                    text += " in " + std::string(diagnostic_detail::kind_label(frame.call_name.kind))
                          + " '" + frame.call_name.text + "'";
                else if (frame.proto_index == frame.program->main) text += " in main chunk";
                else text += " in function <" + source + ":" + std::to_string(frame.proto->definition_span.begin.line) + ">";
            }
            return Value(std::move(text));
        });
    state_->register_multi_function("__ccamr.debug.sethook",
        [](State& state, std::span<const Value> args, Span where) -> ValueList {
            if (auto* machine = vm_current_machine(state)) return machine->configure_hook(true, args, where);
            raise(ErrorKind::unsupported, where, "debug.sethook: hooks require an attached VM");
        });
    state_->register_multi_function("__ccamr.debug.gethook",
        [](State& state, std::span<const Value> args, Span where) -> ValueList {
            if (auto* machine = vm_current_machine(state)) return machine->configure_hook(false, args, where);
            return {Value()};
        });
    state_->register_multi_function(
        stdlib::debug::kGetInfoSeam,
        [](State& state, std::span<const Value> args, Span where) -> ValueList {
            Machine* machine = vm_current_machine(state);
            if (machine == nullptr)
                raise(ErrorKind::unsupported, where, "debug.getinfo: no attached VM");
            const std::string* what =
                args.size() > 2 && args[2].is_string() ? args[2].as_string() : nullptr;
            if (what == nullptr)
                raise(ErrorKind::unsupported, where,
                      "debug.getinfo: the option string must be passed to the seam");
            return machine->debug_getinfo(args.empty() ? Value() : args[0],
                                          args.size() > 1 ? args[1] : Value(), *what, where);
        });
    state_->register_multi_function(
        stdlib::debug::kUpvaluesSeam,
        [](State& state, std::span<const Value> args, Span where) -> ValueList {
            auto* machine = vm_current_machine(state);
            if (machine == nullptr || args.empty() || !args.front().is_string())
                raise(ErrorKind::unsupported, where, "debug upvalue operations need an attached VM");
            const auto operation = *args.front().as_string();
            return machine->debug_upvalues(operation,
                std::span<const Value>(args.data() + 1, args.size() - 1), where);
        });
    state_->register_multi_function(
        native_seams::kGmatchClosure,
        [](State& state, std::span<const Value> args, Span where) -> ValueList {
            auto* machine = vm_current_machine(state);
            if (machine == nullptr || args.size() != 1)
                raise(ErrorKind::unsupported, where, "gmatch: no attached VM iterator state");
            const Value& iterator = machine->hidden_natives_.at(native_seams::kIterGmatch);
            return {machine->capture_native(iterator, args)};
        });
    state_->register_multi_function(stdlib::io::detail::kLinesClosure,
        [](State& state, std::span<const Value> args, Span where) -> ValueList {
            auto* machine = vm_current_machine(state);
            const auto iterator = stdlib::io::methods::method_value(state, stdlib::io::methods::kLinesIter);
            if (!machine || !is_function(iterator))
                raise(ErrorKind::unsupported, where, "io.lines: iterator seam missing");
            return {machine->capture_native(iterator, args)};
        });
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
        if (a.empty() || !is_table(a[0]))
            stdlib::detail::type_error(where, "setmetatable", 1, "table", stdlib::detail::arg_type(a, 0));
        if (a.size() < 2 || (!a[1].is_nil() && !is_table(a[1])))
            stdlib::detail::type_error(where, "setmetatable", 2, "nil or table", stdlib::detail::arg_type(a, 1));
        if (!metamethod_set_metatable(*machine, a[0], a[1]))
            throw Error(where, "cannot change a protected metatable");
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
    state_->register_function(native_seams::kMetaTostring,
                              [](State& st, std::span<const Value> a, Span where) -> Value {
        Machine* machine = vm_current_machine(st);
        if (machine == nullptr || a.empty()) return Value();
        const Value& object = a[0];
        const Value handler = metamethod_raw(*machine, object, MetaEvent::tostring);
        std::string text;
        if (!handler.is_nil()) {
            const Value result = metamethod_call(*machine, handler,
                                                std::span<const Value>(&object, 1), where);
            if (result.is_string()) return result;
            // Lua's string check also accepts a number in the first result.
            if (!result.is_number() || !value_tostring(result, text))
                machine->fail(where, "'__tostring' must return a string");
        } else if (object.is_string()) {
            return object;
        } else if (!value_tostring(object, text)) {
            text = machine->object_identity(object);
            const Value name = metamethod_raw(*machine, object, MetaEvent::name);
            if (const std::string* label = name.as_string())
                text.replace(0, std::string_view(object.type()).size(), label->c_str());
        }
        machine->heap_.account_allocation(sizeof(std::string) + text.size());
        return Value(std::move(text));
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

inline Value Machine::table_get(const Value& object, const Value& key, Span where, bool raw,
                                const diagnostic_detail::Name& name) {
    if (raw) return table_for(object, where).raw_get(key);
    return metamethod_get(*this, object, key, where, metamethod_chain_limit, name);
}

inline void Machine::table_set(const Value& object, const Value& key, Value value, Span where,
                               bool raw, const diagnostic_detail::Name& name) {
    if (raw) {
        Table& table = table_for(object, where);
        // Automatic table-store barrier (docs/gc.md); no manual barrier here.
        table.raw_set(key, value, where);
        return;
    }
    metamethod_set(*this, object, key, std::move(value), where, metamethod_chain_limit, name);
}

inline Value Machine::get_field(const Value& object, const Value& key, Span where, bool raw,
                                const diagnostic_detail::Name& name) {
    return table_get(object, key, where, raw, name);
}

/// Sentinel for "this frame has no rooted range of that kind".
inline constexpr GcHeap::RootRangeId kNoRootRange = static_cast<GcHeap::RootRangeId>(-1);

inline void Machine::register_frame_roots(CallFrame& frame) {
    // Frame roots are *ranges* owned by a `GcRootScope` (out-of-order release),
    // so a coroutine can park and resume its frames without a host stack.
    FrameRootIds& ids = frame_root_ids_[&frame];
    try {
        ids.slots = frame_root_scope_.push(frame.slots.data(), frame.slots.size());
        ids.varargs = frame_root_scope_.push(frame.varargs.data(), frame.varargs.size());
        ids.closure = frame_root_scope_.push(&frame.closure, 1);
        if (!frame.native_caller_function.is_nil())
            ids.native_caller = frame_root_scope_.push(&frame.native_caller_function, 1);
        if (frame.has_open)
            ids.open = frame_root_scope_.push(frame.open_values.data(), frame.open_values.size());
    } catch (...) {
        unregister_frame_roots(frame);
        throw;
    }
}

inline void Machine::unregister_frame_roots(CallFrame& frame) {
    auto it = frame_root_ids_.find(&frame);
    if (it == frame_root_ids_.end()) return;
    const FrameRootIds ids = it->second;
    frame_root_ids_.erase(it);
    if (ids.open != kNoRootRange) frame_root_scope_.pop(ids.open);
    if (ids.closure != kNoRootRange) frame_root_scope_.pop(ids.closure);
    if (ids.native_caller != kNoRootRange) frame_root_scope_.pop(ids.native_caller);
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
    using Adjust = ResultSink::Adjustment;
    if (sink.iterator_triple) results.resize(3);
    if (sink.adjustment == Adjust::truth || sink.adjustment == Adjust::negated_truth) {
        const bool truth = !results.empty() && results.front().truthy();
        results.assign(1, Value(truth != (sink.adjustment == Adjust::negated_truth)));
    }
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

inline void Machine::native_argument_error(const stdlib::detail::ArgumentError& error,
                                            const FunctionPrototype& fn,
                                            const diagnostic_detail::Name* call_name,
                                            const std::vector<Value>& args) {
    using Kind = diagnostic_detail::NameKind;
    const bool named = call_name != nullptr && call_name->kind != Kind::none;
    const std::string_view name = named ? call_name->text.c_str() : fn.registered_name.c_str();
    const auto index = error.index();
    const auto actual = error.is_type_error() && index != 0 && index <= args.size()
                            ? (args[index - 1].as_light_userdata() ? "light userdata"
                               : meta_detail::type_name(*this, args[index - 1]))
                            : std::string();
    auto message = error.at_call(name.empty() ? std::string_view("?") : name,
                                 named && call_name->kind == Kind::method, actual);
    if (call_name == nullptr || !error.where().begin.line) throw LuaError(error.where(), Value(std::move(message)), 0);
    fail(error.where(), std::move(message));
}

inline void Machine::push_call(const Value& fn, std::vector<Value> args, ResultSink sink,
                               Span where, const diagnostic_detail::Name* call_name,
                               bool protected_boundary, const CallFrame* replaced) {
    const bool native_caller = std::exchange(push_from_native_, false);
    const auto caller_depth = frames_.size();
    FunctionObject* object = as_function_object(fn);
    const FunctionPrototype* descriptor = object == nullptr ? nullptr : object->prototype;
    if (descriptor != nullptr) {
        if (object->wrapped_thread != nullptr) {
            if (!state_->enter_call()) fail_limit(where, "call nesting limit exceeded");
            std::vector<Value> results;
            try {
                results = wrapper_call(*object->wrapped_thread->coroutine, std::move(args), where);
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
            if (multi->second == &vm_detail::pairs_native && !args.empty()) {
                Value method = metamethod_pairs(*this, args.front());
                if (!method.is_nil()) {
                    if (dispatcher_depth_ >= 64) fail_limit(where, "C stack overflow");
                    struct Exit {
                        std::size_t& depth;
                        ~Exit() { --depth; }
                    } exit{dispatcher_depth_};
                    ++dispatcher_depth_;
                    args.resize(1);
                    resolve_lua_callee(method, args, {}, where);
                    sink.iterator_triple = true;
                    NativeScope scope(*this, *descriptor, call_name, fn);
                    push_from_native_ = true;
                    push_call(method, std::move(args), sink, where);
                    return;
                }
            }
            // A Lua dofile call can schedule the compiled Lua frame directly:
            // its results go to the original sink and it can yield normally.
            if (multi->second == &Machine::dofile_native) {
                const Value chunk = dofile_chunk(args, where);
                push_from_native_ = true;
                push_call(chunk, {}, sink, where);
                return;
            }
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
                start_protected_call(body_fn, std::move(body), sink, where,
                                     handler, fn, call_name);
                return;
            }
            // A native can call back into Lua and run GC after the caller has
            // detached open arguments from its frame (e.g. print(t, f())).
            if (!object->shared_upvalues.empty()) {
                args.clear();
                for (const auto& capture : object->shared_upvalues) args.push_back(capture->get());
            }
            const auto native_function = multi->second;
            GcRootScope argument_roots(heap_, args);
            argument_roots.push(&fn, 1);
            if (!state_->enter_call()) fail_limit(where, "call nesting limit exceeded");
            // Level 0 of `debug.getinfo` is this running C function.
            NativeScope native_scope(*this, *descriptor, call_name, fn);
            ValueList results;
            try {
                hook_event('c', "call", where, {}, true, {args.data(), 1, args.size()});
                results = native_function(*state_,
                                        std::span<const Value>(args.data(), args.size()), where);
                if (results.size() > ValueList::max_results)
                    fail_limit(where, "too many results from a native function");
                if (current_hook().enabled) {
                    GcRootScope result_roots(heap_, results.data(), results.size());
                    hook_event('r', "return", where, {}, true, {results.data(), args.size() + 1, results.size()});
                }
            } catch (const YieldSignal&) {
                state_->leave_call();
                // The native activation ends only on resume. Retain its
                // identity and result sink even if hooks are installed later.
                if (active_coroutine_ && !pending_delivery_) {
                    active_coroutine_->yielding_native = fn;
                    active_coroutine_->yielding_name = active_native_.name;
                    active_coroutine_->yield_span = where;
                    pending_sink_ = sink;
                    pending_delivery_ = true;
                }
                throw;
            } catch (const stdlib::detail::ArgumentError& error) {
                state_->leave_call();
                native_argument_error(error, *descriptor, call_name, args);
            } catch (const LuaError& error) {
                state_->leave_call();
                if (protected_boundary && error.level() > 0 && frames_.size() == caller_depth)
                    throw LuaError(error.where(), error.value(), error.level() - 1);
                throw;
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
        GcRootScope argument_roots(heap_, args);
        argument_roots.push(&fn, 1);
        if (!state_->enter_call()) fail_limit(where, "call nesting limit exceeded");
        // Level 0 of `debug.getinfo` is this running C function.
        NativeScope native_scope(*this, *descriptor, call_name, fn);
        std::vector<Value> results;
        try {
            hook_event('c', "call", where, {}, true, {args.data(), 1, args.size()});
            results.push_back(descriptor->native(*state_,
                                                 std::span<const Value>(args.data(), args.size()),
                                                 where));
            if (current_hook().enabled) {
                GcRootScope result_roots(heap_, results);
                hook_event('r', "return", where, {}, true, {results.data(), args.size() + 1, results.size()});
            }
        } catch (const stdlib::detail::ArgumentError& error) {
            state_->leave_call();
            native_argument_error(error, *descriptor, call_name, args);
        } catch (const LuaError& error) {
            state_->leave_call();
            if (protected_boundary && error.level() > 0 && frames_.size() == caller_depth)
                throw LuaError(error.where(), error.value(), error.level() - 1);
            throw;
        } catch (...) {
            state_->leave_call();
            throw;
        }
        state_->leave_call();
        deliver(sink, std::move(results));
        return;
    }
    if (descriptor == nullptr) fail(where, "attempt to call a non-function value");
    const Program& program = descriptor->owned_program ? *descriptor->owned_program : *program_;
    if (descriptor->bytecode >= program.functions.size())
        fail(where, "attempt to call a non-function value");
    const Prototype& proto = program.functions[descriptor->bytecode];
    const std::size_t frame_base = active_coroutine_ != nullptr ? active_coroutine_->frame_base : 0;
    const std::size_t depth_used = frames_.size() >= frame_base ? frames_.size() - frame_base
                                                                 : frames_.size();
    // Keep a small, bounded reserve for a message handler and its closers
    // when the Lua frame stack is already full.
    constexpr std::size_t ranges_per_frame = 5;
    const auto root_capacity = heap_.limits().max_root_ranges;
    const auto root_reserve = (handler_frames + 1) * ranges_per_frame;
    if (error_frame_limit_ ? frames_.size() >= error_frame_limit_
                          : (depth_used >= limits_.stack ||
                             (root_capacity > root_reserve &&
                              heap_.root_range_count() >= root_capacity - root_reserve)))
        fail_limit(where, "stack overflow");
    auto frame = std::make_unique<CallFrame>();
    frame->proto = &proto;
    frame->program = &program;
    frame->proto_index = descriptor->bytecode;
    frame->pc = 0;
    frame->slots.assign(proto.num_slots, Value());
    frame->sink = sink;
    frame->closure = fn;
    frame->call_span = where;
    frame->label = proto.name;
    if (call_name && !replaced) frame->call_name = *call_name;
    frame->native_caller = replaced ? replaced->native_caller : native_caller;
    frame->tail_call = replaced != nullptr;
    if (replaced) {
        frame->native_caller_name = replaced->native_caller_name;
        frame->native_caller_function = replaced->native_caller_function;
    } else if (native_caller) {
        frame->native_caller_name = active_native_.name;
        frame->native_caller_function = active_native_.value;
    }
    const std::uint32_t params = std::min(proto.num_params, proto.num_slots);
    for (std::uint32_t i = 0; i < params; ++i)
        frame->slots[i] = i < args.size() ? args[i] : Value();
    if (proto.vararg) {
        for (std::size_t i = params; i < args.size(); ++i) frame->varargs.push_back(args[i]);
    }
    register_frame_roots(*frame);
    frames_.push_back(std::move(frame));
    max_frames_ = std::max(max_frames_, frames_.size());
    hook_event('c', replaced ? "tail call" : "call", where, {}, false,
               {frames_.back()->slots.data(), 1, params});
}

inline void Machine::invoke_closer(CallFrame& frame, std::uint32_t slot, const Value& error) {
    const Value value = frame.read_slot(slot);
    Value handler = metamethod_raw(*this, value, MetaEvent::close);
    static const diagnostic_detail::Name name{diagnostic_detail::NameKind::metamethod, "close"};
    const Span where = frame.proto && frame.pc < frame.proto->spans.size()
        ? frame.proto->spans[frame.pc] : Span{};
    std::vector<Value> args{value, error};
    resolve_lua_callee(handler, args, name, where);
    const bool native_boundary = active_native_.prototype != nullptr && nested_depth_ == 0;
    (void)call_captured(handler, std::move(args), where, false, native_boundary);
}

inline bool Machine::close_frame(CallFrame& frame, std::uint32_t first, Span where) {
    frame.close_upvalues(first);
    const auto next = std::find_if(
        frame.to_be_closed.rbegin(), frame.to_be_closed.rend(),
        [first](std::uint32_t slot) { return slot >= first; });
    frame.closing_instruction = next != frame.to_be_closed.rend();
    if (!frame.closing_instruction) return true;
    const Value value = frame.read_slot(*next);
    frame.to_be_closed.erase(next.base() - 1);
    Value handler = metamethod_raw(*this, value, MetaEvent::close);
    static const diagnostic_detail::Name name{diagnostic_detail::NameKind::metamethod, "close"};
    std::vector<Value> args{value, Value()};
    resolve_lua_callee(handler, args, name, where);
    frame.tracing_instruction = true;
    push_call(handler, std::move(args), ResultSink{&frame, nullptr, 0, 0, true}, where, &name);
    return false;
}

inline void Machine::run_frame_closers(CallFrame& frame, Value& error, bool& failed,
                                          const Value& handler, Span where) {
    std::vector<std::uint32_t> slots;
    for (auto it = frame.to_be_closed.rbegin(); it != frame.to_be_closed.rend(); ++it)
        slots.push_back(*it);
    frame.to_be_closed.clear();
    for (const std::uint32_t slot : slots) {
        const auto base = frames_.size();
        try {
            invoke_closer(frame, slot, error);
            continue;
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
        error = handle_error(handler, std::move(error), where);
        unwind_to(base, error, nullptr, handler, where);
    }
}

inline void Machine::unwind_to(std::size_t base, Value& error, bool* replaced,
                                const Value& handler, Span where) {
    bool failed = false;
    GcRootScope error_root(heap_, &error, 1);
    while (frames_.size() > base) {
        CallFrame& frame = *frames_.back();
        run_frame_closers(frame, error, failed, handler, where);
        if (frames_.back().get() != &frame) continue;  // failed handler left child frames
        unregister_frame_roots(frame);
        frames_.pop_back();
    }
    if (replaced != nullptr) *replaced = failed;
}

inline std::vector<Value> Machine::call_captured(const Value& fn, std::vector<Value> args,
                                                  Span where, bool protected_boundary,
                                                  bool native_boundary, const diagnostic_detail::Name* name) {
    if (nested_depth_ >= limits_.stack) fail_limit(where, "call depth limit exceeded");
    struct CallbackScope {
        CoroutineState* coroutine;
        explicit CallbackScope(CoroutineState* co) : coroutine(co) {
            if (coroutine) ++coroutine->native_callbacks;
        }
        ~CallbackScope() {
            if (coroutine) --coroutine->native_callbacks;
        }
    } callback(active_coroutine_);
    ++nested_depth_;
    std::vector<Value> out;
    ResultSink sink;
    sink.collect = &out;
    const std::size_t base = frames_.size();
    push_from_native_ = native_boundary;
    try {
        push_call(fn, std::move(args), sink, where, name, protected_boundary);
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
                        current_source_name());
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

inline const std::string& Machine::current_source_name() const {
    return (frames_.empty() ? program_ : frames_.back()->program)->source_name;
}

inline std::string Machine::position_prefix(Span where, const std::string& source) const {
    return chunk_id(source) + ":" + (where.begin.line ? std::to_string(where.begin.line) : "-1") + ": ";
}

inline const CallFrame* Machine::error_level_frame(std::int64_t level, Span call_where,
                                                  Span& out) const {
    if (level <= 0 || frames_.empty()) return nullptr;
    if (level == 1) {
        out = call_where;
        return frames_.back().get();
    }
    // As in `debug_level`, a coroutine's stack ends at its own base: the
    // resumer's frames belong to another Lua thread and are not levels here.
    const std::size_t floor = active_coroutine_ != nullptr ? active_coroutine_->frame_base : 0;
    std::int64_t remaining = level - 1;
    std::size_t index = frames_.size() - 1;  // innermost frame
    for (;;) {
        if (remaining == 0) break;
        const CallFrame& frame = *frames_[index];
        if (frame.native_caller) {
            // The caller of this frame is a C function: a level with no source.
            --remaining;
            if (remaining == 0) return nullptr;
        }
        if (index == floor) return nullptr;  // past the outermost chunk
        out = frames_[index]->call_span;
        --index;
        --remaining;
        if (remaining == 0) return frames_[index].get();
    }
    return nullptr;
}

inline std::string Machine::lua_error_message(const LuaError& error) const {
    const std::string* text = error.value().as_string();
    if (text == nullptr) return error.what();  // host rendering of a non-string
    Span level_span{};
    std::string message;
    if (const CallFrame* frame = error_level_frame(error.level(), error.where(), level_span))
        message = position_prefix(level_span, frame->program->source_name);
    message += *text;
    return message;
}

inline std::string Machine::protect_error_text(const Error& error) const {
    std::string message(error.what());
    const auto& source = error.source_name().empty() ? current_source_name() : error.source_name();
    const std::string prefix = position_prefix(error.where(), source);
    if (message.compare(0, prefix.size(), prefix) == 0) return message;
    return prefix + message;
}

inline Value Machine::lua_error_value(const LuaError& error) const {
    if (error.value().as_string() == nullptr || error.level() <= 0) return error.value();
    return Value(lua_error_message(error));
}

inline Value Machine::handle_error(const Value& handler, Value error, Span where) {
    if (handler.is_nil()) return error;
    struct Restore {
        std::size_t& limit;
        std::size_t previous;
        ~Restore() { limit = previous; }
    } restore{error_frame_limit_, error_frame_limit_};
    const auto reserve_limit = frames_.size() + handler_frames;
    error_frame_limit_ = error_frame_limit_ ? std::min(error_frame_limit_, reserve_limit)
                                            : reserve_limit;
    const auto handled = protected_call(handler, {std::move(error)}, where);
    if (!handled.ok) return Value("error in error handling");
    return handled.results.empty() ? Value() : handled.results.front();
}

inline ProtectedCallOutcome Machine::protected_call(const Value& fn, std::vector<Value> args,
                                                    Span where, const Value& handler) {
    ProtectedCallOutcome outcome;
    const std::size_t base = frames_.size();
    const std::size_t saved_nested = nested_depth_;
    const bool saved_pending = pending_delivery_;
    const ResultSink saved_sink = pending_sink_;
    CoroutineState* saved_active = active_coroutine_;
    Value callee = fn;
    std::vector<Value> call_args = std::move(args);
    try {
        resolve_lua_callee(callee, call_args, {}, where, true);
        outcome.results = call_captured(callee, std::move(call_args), where, true);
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
    // A failing protected body unwinds through the seam and runs its `__close`
    // handlers; a failing handler replaces the error value.
    outcome.error = handle_error(handler, std::move(outcome.error), where);
    unwind_to(base, outcome.error, nullptr, handler, where);
    nested_depth_ = saved_nested;
    pending_delivery_ = saved_pending;
    pending_sink_ = saved_sink;
    active_coroutine_ = saved_active;
    return outcome;
}

inline void Machine::start_protected_call(const Value& fn, std::vector<Value> args,
                                           const ResultSink& outer, Span where,
                                           const Value& handler, const Value& function,
                                           const diagnostic_detail::Name* name) {
    CoroutineState& co = *active_coroutine_;
    co.protections.push_back(ProtectedFrame{});
    ProtectedFrame& rec = co.protections.back();
    rec.base = frames_.size();
    rec.outer_sink = outer;
    rec.where = where;
    rec.handler = handler;
    rec.function = function;
    if (name) rec.name = *name;
    heap_.upvalue_write_barrier(handler);
    heap_.upvalue_write_barrier(function);
    Value callee = fn;
    std::vector<Value> call_args = std::move(args);
    ResultSink sink;
    sink.collect = &rec.collected;
    push_from_native_ = true;
    rec.calling = true;
    try {
        resolve_lua_callee(callee, call_args, {}, where, true);
        push_call(callee, std::move(call_args), sink, where, nullptr, true);
    } catch (const YieldSignal&) {
        rec.calling = false;
        push_from_native_ = false;
        // A native protected body (for example `pcall(coroutine.yield, 1)`)
        // yields without a body frame: its resume values are the body results.
        if (!pending_delivery_) {
            pending_sink_ = sink;
            pending_delivery_ = true;
        }
        throw;
    } catch (...) {
        rec.calling = false;
        push_from_native_ = false;
        if (!handle_protected_failure(rec.base)) throw;
        complete_protections();
        return;
    }
    rec.calling = false;
    complete_protections();
}

inline Value Machine::execute_program() {
    if (program_->main >= program_->functions.size())
        fail(Span{}, "main prototype index out of range");
    const Prototype& main_proto = program_->functions[program_->main];
    std::vector<std::shared_ptr<UpvalueCell>> cells;
    for (std::size_t i = 0; i < main_proto.upvalues.size(); ++i)
        cells.push_back(new_cell(i == 0 ? globals_ : Value()));
    Value main_closure = make_closure(program_->main, std::move(cells));
    ResultSink sink;
    sink.count = kOpen;
    last_results_.clear();
    auto add_frames = [this](Error& error) {
        for (auto it = frames_.rbegin(); it != frames_.rend(); ++it) {
            const auto& frame = **it;
            const auto source = chunk_id(frame.program->source_name);
            std::string context;
            if (frame.call_name.kind != diagnostic_detail::NameKind::none) {
                context = std::string(diagnostic_detail::kind_label(frame.call_name.kind)) +
                          " '" + frame.call_name.text.c_str() + "'";
            } else if (frame.proto_index == frame.program->main) {
                context = "main chunk";
            } else {
                context = "function <" + source + ":" + std::to_string(frame.proto->definition_line) + ">";
            }
            error.add_trace(frame.label.empty() ? "<function>" : frame.label, frame.call_span,
                            source, std::move(context));
        }
    };
    try {
        // The chunk is entered from a host (C) call, so it has a C level above
        // it exactly like the reference interpreter's bottom `[C]: in ?`.
        push_from_native_ = true;
        push_call(main_closure, std::vector<Value>(), sink, Span{});
        run_until(0);
    } catch (const LuaError& error) {
        // A Lua error object that no protected call caught. Apply `error`'s
        // level prefix while the frame chain is still intact, attach the call
        // trace and report a plain Error so no Lua value crosses the C++/C
        // boundary.
        Error converted(error.where(), lua_error_message(error), ErrorCategory::runtime,
                        current_source_name());
        add_frames(converted);
        shutdown_error_ = lua_error_value(error);
        throw converted;
    } catch (const Error& error) {
        shutdown_error_ = Value(protect_error_text(error));
        if (error.trace().empty()) {
            // Preserve the embedding classification (unsupported for a host
            // capability denial, limit for a budget, ...). Slicing a
            // `StateError` to `Error` would silently downgrade it to `runtime`.
            if (const auto* classified = dynamic_cast<const StateError*>(&error)) {
                StateError copy(*classified);
                copy.with_lua_message(protect_error_text(error));
                add_frames(copy);
                throw copy;
            }
            Error copy = error;
            copy.with_lua_message(protect_error_text(error));
            add_frames(copy);
            throw copy;
        }
        throw;
    }
    if (last_results_.empty()) return Value();
    return last_results_.front();
}

inline void Machine::run_until(std::size_t base) {
    // Lua-to-Lua calls are iterative. Native callbacks and coroutine resumes
    // re-enter this loop on the host stack, which is much smaller than the
    // configurable heap-backed Lua frame stack.
    constexpr std::size_t max_native_reentry = 64;
    if (dispatcher_depth_ >= max_native_reentry) fail_limit({}, "C stack overflow");
    ++dispatcher_depth_;
    struct Exit {
        std::size_t& depth;
        ~Exit() { --depth; }
    } exit{dispatcher_depth_};
    while (frames_.size() > base) {
        try {
            if (frames_.back()->unwinding)
                step_unwind(active_coroutine_->protections.back());
            else
                step();
        } catch (const YieldSignal&) {
            // Suspension keeps the frame vector and the protected records; the
            // coroutine boundary parks both.
            throw;
        } catch (...) {
            // A protected body inside this run may own the failure. Only the
            // records that started at or above `base` belong to this loop.
            if (!handle_protected_failure(base)) throw;
        }
        // A recovered failure may finish an enclosing protected call at the
        // same depth, just like a normal return. Deliver it before stepping
        // the caller (which may be waiting to forward an open result list).
        complete_protections();
    }
}

inline bool Machine::handle_protected_failure(std::size_t floor) {
    if (active_coroutine_ == nullptr || active_coroutine_->is_main) return false;
    std::deque<ProtectedFrame>& records = active_coroutine_->protections;
    if (records.empty() || records.back().calling || records.back().base < floor) return false;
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
    rec.calling = true;
    rec.error = handle_error(rec.handler, std::move(error), rec.where);
    heap_.upvalue_write_barrier(rec.error);
    rec.calling = false;
    rec.unwinding = true;
    for (auto index = frames_.size(); index > rec.base;) {
        auto& frame = *frames_[--index];
        if (frame.unwinding) break;
        frame.unwinding = true;
    }
}

inline void Machine::step_unwind(ProtectedFrame& rec) {
    auto& frame = *frames_.back();
    frame.close_upvalues(0);
    if (frame.to_be_closed.empty()) {
        unregister_frame_roots(frame);
        frames_.pop_back();
        return;
    }
    // Remove the slot before calling it: a yield or error must not retry it.
    const Value value = frame.read_slot(frame.to_be_closed.back());
    frame.to_be_closed.pop_back();
    Value callee = metamethod_raw(*this, value, MetaEvent::close);
    std::vector<Value> args{value, rec.error};
    static const diagnostic_detail::Name close_name{diagnostic_detail::NameKind::metamethod, "close"};
    resolve_lua_callee(callee, args, close_name, rec.where);
    NativeScope scope(*this, *as_function_object(rec.function)->prototype, &rec.name, rec.function);
    push_from_native_ = true;
    push_call(callee, std::move(args), ResultSink{&frame, nullptr, 0, 0, true}, rec.where);
}

inline void Machine::complete_protections() {
    if (active_coroutine_ == nullptr || active_coroutine_->is_main) return;
    std::deque<ProtectedFrame>& records = active_coroutine_->protections;
    while (!records.empty() && !records.back().calling && frames_.size() == records.back().base) {
        ProtectedFrame& rec = records.back();
        std::vector<Value> out;
        out.push_back(Value(!rec.unwinding));
        if (rec.unwinding) out.push_back(std::move(rec.error));
        else for (Value& value : rec.collected) out.push_back(std::move(value));
        const ResultSink outer = rec.outer_sink;
        records.pop_back();
        deliver(outer, std::move(out));
    }
}

inline ValueList Machine::configure_hook(bool set, std::span<const Value> args, Span where) {
    using namespace stdlib::detail;
    const bool explicit_thread = !args.empty() && is_thread(args[0]);
    CoroutineState* co = active_coroutine_ ? active_coroutine_ : &main_coroutine_;
    if (explicit_thread) {
        co = as_thread_object(args[0])->coroutine;
        if (!co || co->owner != this) fail(where, "thread belongs to another VM");
    }
    auto& hook = co->hook;
    auto* registry = table_of(lua_registry_);
    const Value key("_HOOKKEY");
    auto* hooks = table_of(registry->raw_get(key));
    if (!set) {
        if (!hook.enabled) return {Value()};
        if (!hooks) fail(where, "invalid hook registry table");
        return {hooks->raw_get(co->thread_value), Value(hook.mask), Value(hook.count)};
    }
    const std::size_t base = explicit_thread ? 1 : 0;
    const Value function = arg(args, base);
    std::string mask;
    int count = 0;
    if (!function.is_nil()) {
        const auto requested = check_string(args, base + 1, "sethook", where);
        if (!is_function(function)) arg_error(where, "sethook", base + 1,
                                              "function expected, got " + std::string(function.type()));
        for (char c : std::string_view("crl"))
            if (requested.find(c) != std::string::npos) mask.push_back(c);
        if (!arg(args, base + 2).is_nil())
            count = static_cast<int>(check_integer(args, base + 2, "sethook", where));
    }
    if (!hooks) {
        const Value table = heap_.make_table();
        hooks = table_of(table);
        registry->raw_set(key, table, where);
        hooks->raw_set(Value("__mode"), Value("k"), where);
        raw_set_metatable(table, table);
    }
    hooks->raw_set(co->thread_value, function, where);
    hook.enabled = !mask.empty() || count > 0;
    hook.mask = std::move(mask);
    hook.remaining = hook.count = count;
    return {};
}

inline ValueList Machine::debug_local(bool set, std::span<const Value> args, Span where) {
    using namespace stdlib::detail;
    const auto api = set ? "setlocal" : "getlocal";
    const std::size_t base = !args.empty() && is_thread(args[0]) ? 1 : 0;
    const auto index = static_cast<int>(check_integer(args, base + 1, api, where));
    const auto& subject = arg(args, base);
    CallFrame* frame = nullptr;
    const Prototype* proto = nullptr;
    Value* transferred = nullptr;
    unsigned pc = 0;
    if (!set && is_function(subject)) {
        const auto* descriptor = as_function_object(subject)->prototype;
        if (!descriptor || descriptor->bytecode == kNoParent) return {Value()};
        const auto& owner = descriptor->owned_program ? *descriptor->owned_program : *program_;
        proto = &owner.functions.at(descriptor->bytecode);
    } else {
        const auto n = check_integer(args, base, api, where);
        const auto* running = active_coroutine_ ? active_coroutine_ : &main_coroutine_;
        const auto* target = base ? as_thread_object(args[0])->coroutine : running;
        if (target == running) {
            const auto level = debug_level(n);
            if (const auto* transfer = hook_transfer(level); transfer && index > 0) {
                const auto i = static_cast<std::size_t>(index);
                if (i >= transfer->first && i - transfer->first < transfer->count)
                    transferred = transfer->values + (i - transfer->first);
            }
            if (set && args.size() <= base + 2) arg_error(where, api, base + 3, "value expected");
            if (level.kind == DebugLevel::Kind::native) {
                if (transferred) {
                    if (!set) return {Value("(C temporary)"), *transferred};
                    *transferred = args[base + 2];
                    heap_.upvalue_write_barrier(*transferred);
                    return {Value("(C temporary)")};
                }
                if (level.running_native && index > 0 && static_cast<std::size_t>(index) <= args.size())
                    return set ? ValueList{Value("(C temporary)")}
                               : ValueList{Value("(C temporary)"), args[index - 1]};
                return {Value()};
            }
            frame = level.frame;
        } else if (target && target->owner == this && n > 0 &&
                   static_cast<std::uint64_t>(n) <= target->suspended.size()) {
            frame = target->suspended[target->suspended.size() - static_cast<std::size_t>(n)].get();
        }
        if (!frame) arg_error(where, api, base + 1, "level out of range");
        if (set && args.size() <= base + 2) arg_error(where, api, base + 3, "value expected");
        proto = frame->proto;
        pc = frame->pc && !frame->tracing_instruction ? frame->pc - 1 : frame->pc;
    }
    if (index < 0 && frame) {
        const auto slot = static_cast<unsigned>(-(index + 1));
        if (slot < frame->varargs.size()) {
            if (!set) return {Value("(vararg)"), frame->varargs[slot]};
            frame->varargs[slot] = args[base + 2];
            heap_.upvalue_write_barrier(args[base + 2]);
            return {Value("(vararg)")};
        }
    }
    int number = 0;
    for (const auto& range : proto->local_ranges) {
        if (range.start > pc) break;
        if (pc >= range.end || ++number != index) continue;
        if (!frame) return {Value(range.name)};
        if (!set) return {Value(range.name), transferred ? *transferred : frame->read_slot(index - 1)};
        if (transferred) *transferred = args[base + 2];
        frame->write_slot(index - 1, args[base + 2]);
        heap_.upvalue_write_barrier(args[base + 2]);
        return {Value(range.name)};
    }
    // At a suspended CALL, the callee and its arguments delimit the
    // caller's stack. Slots below it can be inspected even without a name.
    if (transferred) {
        if (!set) return {Value("(temporary)"), *transferred};
        *transferred = args[base + 2];
        heap_.upvalue_write_barrier(*transferred);
        return {Value("(temporary)")};
    }
    if (frame && index > number && pc < proto->code.size()) {
        const auto& in = proto->code[pc];
        const auto slot = static_cast<unsigned>(index - 1);
        if (in.op == CCAMR_OP_CALL && slot < in.b && slot < frame->slots.size()) {
            if (!set) return {Value("(temporary)"), frame->read_slot(slot)};
            frame->write_slot(slot, args[base + 2]);
            heap_.upvalue_write_barrier(args[base + 2]);
            return {Value("(temporary)")};
        }
    }
    return {Value()};
}

inline void Machine::hook_event(char mask, const char* event, Span where, Value line, bool native,
                                CoroutineState::Transfer transfer) {
    auto& hook = current_hook();
    if (hook.running || !hook.enabled ||
        (mask && hook.mask.find(mask) == std::string::npos)) return;
    struct Suppress {
        CoroutineState::Hook& hook;
        ~Suppress() {
            hook.running = false;
            hook.transfer = nullptr;
            hook.subject = nullptr;
        }
    } suppress{hook};
    hook.running = true;
    hook.transfer = transfer.count ? &transfer : nullptr;
    hook.subject = native || frames_.empty() ? nullptr : frames_.back().get();
    const auto* hooks = table_of(table_of(lua_registry_)->raw_get(Value("_HOOKKEY")));
    if (!hooks) fail(where, "invalid hook registry table");
    const Value function = hooks->raw_get((active_coroutine_ ? *active_coroutine_ : main_coroutine_).thread_value);
    if (!is_function(function)) return;
    static const diagnostic_detail::Name name{diagnostic_detail::NameKind::hook, "?"};
    (void)call_captured(function, {Value(event), line}, where, false, native, &name);
}

inline void Machine::step() {
    CallFrame& frame = *frames_.back();
    if (frame.returning_from_native_tail) {
        const auto call_pc = frame.closing_instruction ? frame.pc : frame.pc - 1;
        const Span where = call_pc < frame.proto->spans.size() ? frame.proto->spans[call_pc] : Span{};
        frame.pc = call_pc;
        Instruction ret{};
        ret.b = kOpen;
        step_return(ret, frame, where);
        return;
    }
    auto& hook = current_hook();
    if (!frame.closing_instruction && !hook.enabled && tape_step_ &&
        tape_step_(tape_context_, *this, frame)) return;
    if (!frame.valid_pc()) fail(frame.call_span, "instruction pointer out of range");
    const Instruction in = frame.proto->code[frame.pc];
    const Span where = frame.pc < frame.proto->spans.size() ? frame.proto->spans[frame.pc] : Span{};
    if (frame.closing_instruction) {
        execute_instruction(in, frame, where);
        return;
    }
    tick(where);
    const auto previous = frame.previous_hook_pc;
    frame.previous_hook_pc = frame.pc;
    if (hook.enabled && !hook.running && in.op != CCAMR_OP_SAFEPOINT) {
        frame.tracing_instruction = true;
        if (hook.count > 0 && --hook.remaining == 0) {
            hook.remaining = hook.count;
            hook_event(0, "count", where);
        }
        if (frame.pc <= previous || previous >= frame.proto->spans.size() ||
            where.begin.line != frame.proto->spans[previous].begin.line)
            hook_event('l', "line", where, where.begin.line
                ? Value(static_cast<std::int64_t>(where.begin.line)) : Value());
        frame.tracing_instruction = false;
    }
    if (in.op == CCAMR_OP_SAFEPOINT) frame.previous_hook_pc = previous;
    execute_instruction(in, frame, where);
}

inline const diagnostic_detail::OperandNames& Machine::operand_names(const CallFrame& frame) const {
    static const diagnostic_detail::OperandNames empty{};
    const auto& entries = frame.proto->operand_diagnostics;
    const auto found = std::lower_bound(entries.begin(), entries.end(), frame.pc,
                                        [](const OperandDiagnostic& entry, std::uint32_t pc) {
                                            return entry.pc < pc;
                                        });
    return found != entries.end() && found->pc == frame.pc ? found->names : empty;
}

// Lua opcodes schedule metamethod frames on the same VM stack as CALL.
// Library callbacks still use Machine::call, with their real C boundary.
class OpcodeMetamethods final : public MetamethodHost {
public:
    explicit OpcodeMetamethods(Machine& machine) : machine_(machine) {}
    Table* as_table(const Value& v) override { return machine_.as_table(v); }
    Value raw_metatable(const Value& v) override { return machine_.raw_metatable(v); }
    bool is_callable(const Value& v) const override { return machine_.is_callable(v); }
    Value call(const Value& fn, std::span<const Value> values, Span) override {
        callee = fn;
        arguments.assign(values.begin(), values.end());
        return {};  // the actual result is delivered through the instruction's sink
    }
    Value invoke(MetaEvent event, const Value& fn, std::span<const Value> values, Span where) override {
        name = {diagnostic_detail::NameKind::metamethod, metamethod_name(event) + 2};
        return call(fn, values, where);
    }
    bool compare(MetaEvent event, const Value& fn, const Value& a, const Value& b, Span where,
                 bool negate) override {
        adjustment = negate ? ResultSink::Adjustment::negated_truth : ResultSink::Adjustment::truth;
        return MetamethodHost::compare(event, fn, a, b, where, negate);
    }
    Value callee;
    std::vector<Value> arguments;
    diagnostic_detail::Name name;
    ResultSink::Adjustment adjustment = ResultSink::Adjustment::none;
private:
    Machine& machine_;
};

template<ccamr_opcode Op>
inline void Machine::execute_instruction(const Instruction& in, CallFrame& frame, Span where) {
    // In a generated handler Op is a compile-time constant. Only the
    // reference path (the default instantiation) reads an opcode at runtime.
    const ccamr_opcode opcode = Op == CCAMR_OP_COUNT ? in.op : Op;
    const std::uint32_t next = frame.pc + 1;
    OpcodeMetamethods meta(*this);
    auto slot_read = [&](std::uint32_t index) -> Value {
        if (index >= frame.slots.size()) fail(where, "slot index out of range");
        return frame.read_slot(index);
    };
    auto slot_write = [&](std::uint32_t index, Value value) {
        if (!meta.callee.is_nil()) return;
        if (index >= frame.slots.size()) fail(where, "slot index out of range");
        frame.write_slot(index, std::move(value));
    };
    auto constant = [&](std::uint32_t index) { return read_constant(*frame.proto, index, where); };
    switch (opcode) {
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
        switch (opcode) {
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
        slot_write(in.a, metamethod_arith(meta, op, slot_read(in.b), slot_read(in.c),
                                       where, operand_names(frame)));
        break;
    }
    case CCAMR_OP_UNM:
        slot_write(in.a, metamethod_arith(meta, ArithOp::unm, slot_read(in.b), Value(),
                                       where, operand_names(frame)));
        break;
    case CCAMR_OP_BNOT:
        slot_write(in.a, metamethod_arith(meta, ArithOp::bnot, slot_read(in.b), Value(),
                                       where, operand_names(frame)));
        break;
    case CCAMR_OP_CONCAT: {
        Value result = metamethod_concat(meta, slot_read(in.b), slot_read(in.c),
                                        where, operand_names(frame));
        if (const std::string* text = result.as_string())
            heap_.account_allocation(sizeof(std::string) + text->size());
        slot_write(in.a, std::move(result));
        break;
    }
    case CCAMR_OP_LEN:
        slot_write(in.a, metamethod_len(meta, slot_read(in.b), where, operand_names(frame).first));
        break;
    case CCAMR_OP_NOT: slot_write(in.a, Value(!slot_read(in.b).truthy())); break;
    case CCAMR_OP_EQ:
        slot_write(in.a, Value(metamethod_equal(meta, slot_read(in.b), slot_read(in.c), where)));
        break;
    case CCAMR_OP_NE:
        slot_write(in.a, Value(!metamethod_equal(meta, slot_read(in.b), slot_read(in.c), where)));
        meta.adjustment = ResultSink::Adjustment::negated_truth;
        break;
    case CCAMR_OP_LT:
        slot_write(in.a, Value(metamethod_less(meta, slot_read(in.b), slot_read(in.c), where)));
        break;
    case CCAMR_OP_LE:
        slot_write(in.a, Value(metamethod_less_equal(meta, slot_read(in.b), slot_read(in.c), where)));
        break;
    case CCAMR_OP_GT:
        slot_write(in.a, Value(metamethod_less(meta, slot_read(in.c), slot_read(in.b), where)));
        break;
    case CCAMR_OP_GE:
        slot_write(in.a, Value(metamethod_less_equal(meta, slot_read(in.c), slot_read(in.b), where)));
        break;
    case CCAMR_OP_NEWTABLE: slot_write(in.a, heap_.make_table()); break;
    case CCAMR_OP_GETTABLE:
        slot_write(in.a, metamethod_get(meta, slot_read(in.b), slot_read(in.c), where, metamethod_chain_limit,
                                  operand_names(frame).first));
        break;
    case CCAMR_OP_GETFIELD:
    case CCAMR_OP_GETINDEX:
        slot_write(in.a, metamethod_get(meta, slot_read(in.b), constant(in.c), where, metamethod_chain_limit,
                                  operand_names(frame).first));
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
        metamethod_set(meta, slot_read(in.a), slot_read(in.b), slot_read(in.c), where, metamethod_chain_limit,
                  operand_names(frame).first);
        break;
    case CCAMR_OP_SETFIELD:
    case CCAMR_OP_SETINDEX:
        metamethod_set(meta, slot_read(in.a), constant(in.b), slot_read(in.c), where, metamethod_chain_limit,
                  operand_names(frame).first);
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
        if (!frame.to_be_closed.empty() && !close_frame(frame, 0, where)) return;
        frame.closing_instruction = false;
        Value callee = slot_read(in.b);
        std::vector<Value> args = call_arguments(frame, in.b + 1, in.aux, where);
        const auto name = operand_names(frame).first;
        resolve_lua_callee(callee, args, name, where);
        const auto* function = as_function_object(callee);
        if (!function || !function->prototype) fail(where, "attempt to call a non-function value");
        if (function->prototype->bytecode == kNoParent) {
            // C callees execute with the Lua caller visible, then return
            // its entire open list. This continuation also survives yield.
            const ResultSink result{&frame, nullptr, 0, kOpen, false};
            frame.returning_from_native_tail = true;
            frame.pc = next;
            try {
                push_call(callee, std::move(args), result, where, &name);
            } catch (const YieldSignal&) {
                if (!pending_delivery_) {
                    pending_sink_ = result;
                    pending_delivery_ = true;
                }
                throw;
            }
            return;
        }
        const ResultSink sink = frame.sink;
        frame.close_upvalues(0);
        unregister_frame_roots(frame);
        auto replaced = std::move(frames_.back());
        frames_.pop_back();
        push_call(callee, std::move(args), sink, where, &name, false, replaced.get());
        return;
    }
    case CCAMR_OP_CLOSURE: {
        if (in.b >= frame.program->functions.size())
            fail(where, "closure prototype index out of range");
        const Prototype& child = frame.program->functions[in.b];
        const auto* closure = as_function_object(frame.closure);
        const auto& upvalues = closure->shared_upvalues;
        std::vector<std::shared_ptr<UpvalueCell>> cells;
        cells.reserve(child.upvalues.size());
        for (const UpvalueDesc& up : child.upvalues) {
            if (up.source == UpvalueSource::parent_slot) {
                cells.push_back(frame.capture(up.index));
            } else if (up.source == UpvalueSource::parent_upvalue) {
                if (up.index >= upvalues.size()) fail(where, "upvalue index out of range");
                cells.push_back(upvalues[up.index]);
            } else {
                fail(where, "unknown upvalue source");
            }
        }
        const auto& owned = closure->prototype->owned_program;
        slot_write(in.a, make_closure(in.b, std::move(cells), owned));
        break;
    }
    case CCAMR_OP_GETUPVAL: {
        const auto& upvalues = as_function_object(frame.closure)->shared_upvalues;
        if (in.b >= upvalues.size()) fail(where, "upvalue index out of range");
        slot_write(in.a, upvalues[in.b]->get());
        break;
    }
    case CCAMR_OP_SETUPVAL: {
        const auto& upvalues = as_function_object(frame.closure)->shared_upvalues;
        if (in.a >= upvalues.size()) fail(where, "upvalue index out of range");
        Value value = slot_read(in.b);
        heap_.upvalue_write_barrier(value);
        upvalues[in.a]->set(std::move(value));
        break;
    }
    case CCAMR_OP_CLOSE:
        if (!close_frame(frame, in.a, where)) return;
        frame.tracing_instruction = false;
        break;
    case CCAMR_OP_TBC: {
        if (in.a >= frame.slots.size()) fail(where, "slot index out of range");
        // Lua 5.4: a to-be-closed variable must hold a value with a `__close`
        // metamethod; false and nil are the no-op exceptions.
        const Value closable = frame.read_slot(in.a);
        if (!closable.truthy()) break;
        if (metamethod_raw(*this, closable, MetaEvent::close).is_nil()) {
            const auto& name = operand_names(frame).first;
            fail(where, "variable '" + (name.text.empty() ? std::string("?") : name.text) +
                        "' got a non-closable value");
        }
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
        if (!coroutine_isyieldable().truthy())
            fail(where, "attempt to yield across a C-call boundary");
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
    case CCAMR_OP_SAFEPOINT: {
        if (in.a >= frame.proto->safepoints.size()) fail(where, "safepoint index out of range");
        if (in.aux == 1) {
            std::size_t first = frame.proto->safepoints[in.a].root_count;
            // External bytecode can request cleanup too. Never discard an
            // open upvalue or pending to-be-closed variable.
            for (const auto& entry : frame.open)
                first = std::max(first, static_cast<std::size_t>(entry.first) + 1);
            if (!frame.to_be_closed.empty())
                first = std::max(first, static_cast<std::size_t>(frame.to_be_closed.back()) + 1);
            std::fill(frame.slots.begin() + static_cast<std::ptrdiff_t>(first),
                      frame.slots.end(), Value());
        }
        heap_.safepoint();
        break;
    }
    case CCAMR_OP_FORPREP: {
        const Value init = slot_read(in.b);
        const Value limit = slot_read(in.b + 1);
        const Value step = slot_read(in.b + 2);
        const auto bad_operand = [&](const char* name, const Value& value) {
            std::string type = value.type();
            if (const Object* obj = value.as_object();
                obj && (obj->kind() == ObjectKind::table || obj->kind() == ObjectKind::userdata))
                type = metamethod_type_name(*this, value);
            fail(where, std::string("bad 'for' ") + name + " (number expected, got " + type + ")");
        };
        bool run = false;
        // Only the original tags of init and step select integer iteration.
        // For instance, a string "1" as step makes the whole loop floating.
        if (init.is_integer() && step.is_integer()) {
            const std::int64_t first = *init.as_integer();
            const std::int64_t stride = *step.as_integer();
            if (stride == 0) fail(where, "'for' step is zero");
            const bool descending = stride < 0;
            const Number n = value_tonumber(limit);
            if (n.is_none()) bad_operand("limit", limit);
            std::int64_t last = n.integer;
            bool in_bounds = true;
            if (n.is_float() &&
                !float_to_integer(descending ? std::ceil(n.real) : std::floor(n.real), last)) {
                // Clamp on the far side of the loop, skip on the near side.
                // Lua takes the lower-side path for NaN, too.
                const bool above = n.real > 0;
                in_bounds = above != descending;
                last = above ? INT64_MAX : INT64_MIN;
            }
            run = in_bounds && (descending ? first >= last : first <= last);
            if (run) {
                // Store the number of *additional* iterations as unsigned
                // bits. The distance may span the entire 64-bit range.
                const std::uint64_t distance = descending
                    ? unsigned_bits(first) - unsigned_bits(last)
                    : unsigned_bits(last) - unsigned_bits(first);
                const std::uint64_t magnitude = descending
                    ? std::uint64_t(0) - unsigned_bits(stride) : unsigned_bits(stride);
                slot_write(in.b + 1, Value(signed_bits(distance / magnitude)));
            }
        } else {
            double first = 0, last = 0, stride = 0;
            if (!tonumber(limit, last)) bad_operand("limit", limit);
            if (!tonumber(step, stride)) bad_operand("step", step);
            if (!tonumber(init, first)) bad_operand("initial value", init);
            if (stride == 0) fail(where, "'for' step is zero");
            // The entry test and backedge test are deliberately asymmetric:
            // an unordered float comparison admits the first iteration.
            run = !(stride > 0 ? last < first : first < last);
            if (run) {
                slot_write(in.b, Value(first));
                slot_write(in.b + 1, Value(last));
                slot_write(in.b + 2, Value(stride));
            }
        }
        slot_write(in.a, Value(run));
        break;
    }
    case CCAMR_OP_FORLOOP: {
        const Value index = slot_read(in.b);
        const Value bound = slot_read(in.b + 1);
        const Value step = slot_read(in.b + 2);
        bool run = false;
        if (index.is_integer() && bound.is_integer() && step.is_integer()) {
            const std::uint64_t count = unsigned_bits(*bound.as_integer());
            run = count != 0;
            if (run) {
                slot_write(in.b, Value(wrap_add(*index.as_integer(), *step.as_integer())));
                slot_write(in.b + 1, Value(signed_bits(count - 1)));
            }
        } else if (index.is_float() && bound.is_float() && step.is_float()) {
            const double stride = *step.as_float();
            const double last = *bound.as_float();
            const double updated = *index.as_float() + stride;
            run = stride > 0 ? updated <= last : last <= updated;
            if (run) slot_write(in.b, Value(updated));
        } else {
            fail(where, "invalid numeric for state");
        }
        slot_write(in.a, Value(run));
        break;
    }
    case CCAMR_OP_JMP: frame.pc = in.a; return;
    case CCAMR_OP_BRANCH:
        frame.pc = slot_read(in.a).truthy() ? in.b : in.c;
        return;
    case CCAMR_OP_RETURN: step_return(in, frame, where); return;
    case CCAMR_OP_METHOD: {
        const Value object = slot_read(in.b);
        if (in.d >= frame.proto->constants.size()) fail(where, "method constant index out of range");
        const auto& names = operand_names(frame);
        Value callee = get_field(object, constant(in.d), where, false, names.first);
        std::vector<Value> args;
        args.push_back(object);
        {
            std::vector<Value> extra = call_arguments(frame, in.b + 1, in.aux, where);
            for (Value& value : extra) args.push_back(std::move(value));
        }
        resolve_lua_callee(callee, args, names.second, where);
        ResultSink sink;
        sink.frame = &frame;
        sink.base = in.a;
        sink.count = in.c;
        try {
            push_call(callee, std::move(args), sink, where, &names.second);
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
    if (!meta.callee.is_nil()) {
        const bool discard = opcode == CCAMR_OP_SETTABLE || opcode == CCAMR_OP_SETFIELD ||
                             opcode == CCAMR_OP_SETINDEX;
        ResultSink sink{&frame, nullptr, in.a, 1, discard, meta.adjustment};
        resolve_lua_callee(meta.callee, meta.arguments, meta.name, where);
        push_call(meta.callee, std::move(meta.arguments), sink, where, &meta.name);
    }
}

inline void Machine::resolve_lua_callee(Value& callee, std::vector<Value>& args,
                                        const diagnostic_detail::Name& name, Span where,
                                        bool protected_boundary) {
    if (is_callable(callee)) return;
    std::vector<Value> receivers;
    while (!is_callable(callee)) {
        const Value handler = metamethod_raw(*this, callee, MetaEvent::call);
        if (handler.is_nil()) {
            std::string message = "attempt to call a " + meta_detail::type_name(*this, callee) +
                                  " value" + diagnostic_detail::variable_suffix(name);
            if (protected_boundary) throw LuaError(where, Value(std::move(message)), 0);
            fail(where, std::move(message));
        }
        if (receivers.size() >= metamethod_chain_limit)
            fail_limit(where, "'__call' chain too long; possible loop");
        receivers.push_back(callee);
        callee = handler;
    }
    args.insert(args.begin(), receivers.rbegin(), receivers.rend());
}

inline void Machine::step_call(const Instruction& in, CallFrame& frame, Span where) {
    Value callee = frame.read_slot(in.b);
    std::vector<Value> args = call_arguments(frame, in.b + 1, in.aux, where);
    const auto& name = operand_names(frame).first;
    resolve_lua_callee(callee, args, name, where);
    ResultSink sink;
    sink.frame = &frame;
    sink.base = in.a;
    sink.count = in.c;
    try {
        push_call(callee, std::move(args), sink, where, &name);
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
    if (!close_frame(frame, 0, where)) return;
    std::vector<Value> results;
    if (is_open_count(in.b)) {
        results = call_arguments(frame, in.a, in.b, where);
    } else {
        if (in.a > frame.slots.size() || in.b > frame.slots.size() - in.a)
            fail(where, "return range out of range");
        for (std::uint32_t i = 0; i < in.b; ++i) results.push_back(frame.read_slot(in.a + i));
    }
    const ResultSink sink = frame.sink;
    {
        GcRootScope result_roots(heap_, results);
        frame.tracing_instruction = true;
        hook_event('r', "return", where, {}, false, {results.data(), in.a + 1u, results.size()});
    }
    unregister_frame_roots(frame);
    frames_.pop_back();
    deliver(sink, std::move(results));
}

inline void Machine::set_list(const Instruction& in, CallFrame& frame, Span where) {
    Value table_value = frame.read_slot(in.a);
    Table& table = table_for(table_value, where);
    auto values = call_arguments(frame, in.b, in.aux, where);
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
    case CCAMR_MM_ARROW: return MetaEvent::arrow;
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
    if (handler.is_nil())
        fail(where, event == MetaEvent::arrow ? "operator '->' requires an __arrow metamethod"
                                             : "metamethod is not present");
    std::vector<Value> args;
    args.push_back(lhs);
    if (in.op == CCAMR_OP_MM) args.push_back(frame.read_slot(in.c));
    // Lua runs a VM-invoked metamethod in the caller's own frame: it consumes no
    // stack level, so `debug.getinfo`/`error` level numbering must not insert a
    // C boundary here. (Yields are still refused by this seam; see docs/vm.md.)
    std::vector<Value> results = call_captured(handler, std::move(args), where, false, false);
    frame.write_slot(in.a, results.empty() ? Value() : results.front());
}

inline Value Machine::call(const Value& fn, std::span<const Value> args, Span where) {
    std::vector<Value> list(args.begin(), args.end());
    // Metamethod dispatch (`metamethod.hpp` reaches the VM through this entry)
    // is a call from the current frame, not a new C level: Lua invokes a
    // metamethod from the bytecode operation that needed it, so `debug.getinfo`
    // and `error`'s level numbers must not count one. Only a call made from
    // inside a native function body (for example `tostring` running
    // `__tostring`) crosses a real C boundary.
    const bool native_boundary = active_native_.prototype != nullptr && nested_depth_ == 0;
    std::vector<Value> results =
        call_captured(fn, std::move(list), where, false, native_boundary);
    return results.empty() ? Value() : results.front();
}

inline void Machine::call_finalizer(const Value& fn, const Value& object) {
    // Lua finalizer failures do not escape the collector. The protected
    // invocation also unwinds any frames opened by a failing finalizer.
    (void)protected_call(fn, {object}, Span{});
}

inline Table* Machine::as_table(const Value& value) { return table_of(value); }

inline Value* Machine::shared_metatable(const Value& value) {
    if (value.is_nil()) return &type_metatables_[nil_type];
    if (value.is_boolean()) return &type_metatables_[bool_type];
    if (value.is_number()) return &type_metatables_[number_type];
    if (value.is_string()) return &type_metatables_[string_type];
    if (value.as_light_userdata()) return &type_metatables_[light_type];
    if (is_function(value)) return &type_metatables_[function_type];
    if (is_thread(value)) return &type_metatables_[thread_type];
    return nullptr;
}

inline Value Machine::raw_metatable(const Value& value) {
    if (const auto* shared = shared_metatable(value)) return *shared;
    const Object* object = value.as_object();
    return object == nullptr ? Value() : object->metatable();
}

inline bool Machine::raw_set_metatable(const Value& value, const Value& metatable) {
    if (!metatable.is_nil() && !is_table(metatable)) return false;
    if (auto* shared = shared_metatable(value)) {
        *shared = metatable;
        heap_.upvalue_write_barrier(metatable);
        return true;
    }
    Object* object = value.as_object();
    if (object == nullptr) return false;
    object->set_metatable(metatable);
    return true;
}

inline bool Machine::is_callable(const Value& value) const { return is_function(value); }

inline Value Machine::create_coroutine(const Value& function, Span where) {
    if (!is_callable(function)) fail(where, "coroutine.create: function expected");
    auto co = std::make_unique<CoroutineState>();
    co->owner = this;
    co->hook.mask = current_hook().mask;
    co->hook.enabled = current_hook().enabled;
    co->hook.remaining = co->hook.count = current_hook().count;
    co->function = function;
    co->thread_value = heap_.make_thread(co.get());
    ThreadObject* thread = as_thread_object(co->thread_value);
    thread->trace = [](const CoroutineState& state, GcHeap& heap, ThreadObject::VisitValue visit) {
        visit(heap, state.function);
        visit(heap, state.last_error);
        visit(heap, state.yielding_native);
        for (const auto& frame : state.suspended) {
            visit(heap, frame->closure);
            visit(heap, frame->native_caller_function);
            for (const Value& v : frame->slots) visit(heap, v);
            for (const Value& v : frame->varargs) visit(heap, v);
            for (const Value& v : frame->open_values) visit(heap, v);
        }
        for (const auto& protection : state.protections) {
            visit(heap, protection.handler);
            visit(heap, protection.function);
            visit(heap, protection.error);
            for (const Value& v : protection.collected) visit(heap, v);
        }
    };
    thread->dispose = [](CoroutineState* state) { delete state; };
    co.release();
    return Value(thread);
}

inline bool Machine::close_suspended(CoroutineState& co, const Value& handler_error,
                                    Value& error_out) {
    bool ok = true;
    Value current = handler_error;
    GcRootScope error_root(heap_, &current, 1);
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
    GcRoot active_thread(heap_, co.thread_value);
    CoroutineState* saved_active = active_coroutine_;
    const bool saved_pending = pending_delivery_;
    const ResultSink saved_sink = pending_sink_;
    const std::size_t saved_nested = nested_depth_;
    const std::size_t base = frames_.size();
    frames_.reserve(base + co.suspended.size());
    try {
        for (auto& frame : co.suspended) register_frame_roots(*frame);
    } catch (...) {
        for (auto& frame : co.suspended) unregister_frame_roots(*frame);
        throw;
    }
    // Native re-entry depth is per coroutine too: a deep host call in the
    // parent must not consume the child's stack budget.
    nested_depth_ = 0;
    if (saved_active != nullptr) {
        saved_active->running = false;
        saved_active->normal = true;
    }
    for (auto& frame : co.suspended) frames_.push_back(std::move(frame));
    co.suspended.clear();
    for (auto& protection : co.protections) protection.base += base;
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
            if (!co.yielding_native.is_nil()) {
                GcRootScope result_roots(heap_, args);
                GcRoot callee_root(heap_, co.yielding_native);
                Value fn = std::exchange(co.yielding_native, Value());
                NativeScope scope(*this, *as_function_object(fn)->prototype, &co.yielding_name, fn);
                hook_event('r', "return", co.yield_span, {}, true, {args.data(), 1, args.size()});
            }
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
        for (auto& protection : co.protections) protection.base -= base;
        co.pending_delivery = pending_delivery_;
        co.pending_sink = pending_sink_;
        // `suspended` is bottom-to-top so that resuming restores the ordinary
        // call order; a yield inside a callee must not promote it above its
        // caller.
        while (frames_.size() > base) {
            unregister_frame_roots(*frames_.back());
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
            unregister_frame_roots(*frames_.back());
            co.suspended.insert(co.suspended.begin(), std::move(frames_.back()));
            frames_.pop_back();
        }
        co.failed = true;
        co.last_error = std::move(error_value);
        heap_.upvalue_write_barrier(co.last_error);
        co.running = false;
        co.dead = true;
        co.function = Value();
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
    co.function = Value();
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
    try {
        return resume_coroutine_inner(co, std::move(args), where);
    } catch (...) {
        if (!co.failed) throw;
        const auto closed = coroutine_close_results(co.thread_value, where);
        throw LuaError(where, closed[1], 1);
    }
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
    if (co->dead) return {Value(false), Value("cannot resume dead coroutine")};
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
    if (co->dead && !co->failed) return {Value(true)};
    GcRoot closing_thread(heap_, thread);
    Value error = co->last_error;
    // A handler may call resume or close on this thread. It must not be
    // allowed to move or clear the suspended frames being unwound.
    co->running = true;
    struct FinishClose {
        CoroutineState& thread;
        CoroutineState*& active;
        CoroutineState* previous;
        ~FinishClose() {
            --thread.native_callbacks;
            thread.running = false;
            active = previous;
            if (previous) {
                previous->running = true;
                previous->normal = false;
            }
        }
    } finish_close{*co, active_coroutine_, active_coroutine_};
    if (active_coroutine_) {
        active_coroutine_->running = false;
        active_coroutine_->normal = true;
    }
    active_coroutine_ = co;
    co->frame_base = frames_.size();
    ++co->native_callbacks;
    co->protections.clear();
    const bool closed = close_suspended(*co, error, error);
    const bool failed = co->failed || !closed;
    co->failed = false;
    co->last_error = Value();
    co->dead = true;
    co->started = true;
    co->pending_delivery = false;
    co->yielding_native = Value();
    co->normal = false;
    co->function = Value();
    if (object != nullptr) object->dead = true;
    if (failed) {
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

inline Value Machine::coroutine_isyieldable(const Value& thread) const {
    if (thread.is_nil()) {
        return Value(active_coroutine_ != nullptr && !active_coroutine_->is_main &&
                     active_coroutine_->native_callbacks == 0);
    }
    // Lua 5.4 `coroutine.isyieldable(co)` asks about that coroutine, not the
    // caller: a suspended, fresh or dead coroutine reports yieldable, the main
    // thread never does, and a running coroutine is blocked only while a native
    // callback sits beneath the yield point.
    ThreadObject* object = as_thread_object(thread);
    CoroutineState* co = object == nullptr
                             ? nullptr
                             : static_cast<CoroutineState*>(object->coroutine);
    if (co == nullptr) return Value(false);
    if (co->is_main) return Value(false);
    if (co == active_coroutine_) return Value(co->native_callbacks == 0);
    return Value(true);
}

inline Value Machine::create_wrapper(const Value& function, Span where) {
    if (!is_function(function)) {
        fail(where, std::string("bad argument #1 to 'coroutine.wrap' (function expected, got ") +
                        function.type() + ")");
    }
    GcRoot thread(heap_, create_coroutine(function, where));
    ThreadObject* object = as_thread_object(thread.value());
    CoroutineState* co = object == nullptr ? nullptr : static_cast<CoroutineState*>(object->coroutine);
    if (co == nullptr) fail(where, "coroutine.wrap: cannot create coroutine");
    Value value = heap_.make_function();
    FunctionObject* wrapper = as_function_object(value);
    prototypes_.push_back(FunctionPrototype{kNoParent, nullptr, nullptr});
    wrapper->prototype = &prototypes_.back();
    wrapper->wrapped_thread = object;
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

/// Run a chunk using the caller-owned state's options, installing the standard
/// library if it is not there yet.
inline Value run(State& state, std::string_view source) {
    return VM(state.limits()).execute(
        state, bytecode_detail::compile_source(source, state.limits(), state.options().check_types));
}

/// Run a chunk with caller-chosen state options. Host capability checks still
/// gate every host operation.
inline Value run(std::string_view source, StateOptions options) {
    State state(std::move(options));
    return run(state, source);
}

}  // namespace ccamr
