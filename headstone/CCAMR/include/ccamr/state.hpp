#pragma once
#include "diagnostic.hpp"
#include "value.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/// Read-only `std::span` for C++17 consumers.
///
/// The frozen cross-task signature `NativeFn` uses `std::span<const Value>`.
/// `std::span` is C++20, while this component targets C++17, so when the
/// standard library does not provide `<span>` a deliberately minimal,
/// read-only shim is supplied. Only the operations needed by call sites are
/// provided; it is not a general replacement for `std::span`. Consumers that
/// define `CCAMR_SPAN_AVAILABLE` have already arranged a span type and this
/// header does not touch `std`.
#ifndef CCAMR_SPAN_AVAILABLE
#  if __cplusplus >= 202002L
#    include <span>
#    define CCAMR_SPAN_AVAILABLE 1
#  endif
#endif
#ifndef CCAMR_SPAN_AVAILABLE
#include <cstddef>
#include <type_traits>
namespace std {
template <class T>
class span {
public:
    using element_type = T;
    using value_type = typename std::remove_cv<T>::type;
    using pointer = T*;
    using reference = T&;
    using iterator = T*;
    using size_type = std::size_t;
    using difference_type = std::ptrdiff_t;
    constexpr span() noexcept : data_(nullptr), size_(0) {}
    constexpr span(pointer data, size_type size) noexcept : data_(data), size_(size) {}
    template <class Container>
    constexpr span(Container& c) noexcept : data_(c.data()), size_(c.size()) {}
    template <class Container>
    constexpr span(const Container& c) noexcept : data_(c.data()), size_(c.size()) {}
    template <std::size_t N>
    constexpr span(element_type (&a)[N]) noexcept : data_(a), size_(N) {}
    constexpr pointer data() const noexcept { return data_; }
    constexpr size_type size() const noexcept { return size_; }
    constexpr size_type size_bytes() const noexcept { return size_ * sizeof(element_type); }
    constexpr bool empty() const noexcept { return size_ == 0; }
    constexpr iterator begin() const noexcept { return data_; }
    constexpr iterator end() const noexcept { return data_ + size_; }
    constexpr reference operator[](size_type i) const noexcept { return data_[i]; }
    constexpr reference front() const noexcept { return data_[0]; }
    constexpr reference back() const noexcept { return data_[size_ - 1]; }
private:
    pointer data_;
    size_type size_;
};
}
#endif

namespace ccamr {
struct Program;  // defined in bytecode.hpp; state.hpp deliberately does not include it
class GcHeap;    // defined in gc.hpp; a State borrows the heap of its current VM

/// Host facilities a caller allows. This record is the **single authority** for
/// host access: every `ccamr::stdlib::require_*` check reads it, and
/// `ccamr::stdlib::HostPolicy` is only a builder/projection onto it (see
/// docs/capabilities.md). The default-constructed record allows nothing, which
/// is why a default `State`/`ccamr::run` is sandboxed.
///
/// A capability is neither a sandbox nor a security boundary on its own.
struct HostCapabilities {
    // Frozen fields.
    bool io = false;
    bool filesystem = false;
    bool process = false;
    bool native_modules = false;
    bool network = false;
    // Additive fields (wave 2): the finer-grained host facilities the `os` and
    // `package` libraries enforce. They are part of the same authority record.
    bool env = false;
    bool clock = false;
    bool modules = false;
    /// Per-state ceilings for `io` and module source reads.
    std::size_t max_open_files = 8;
    std::size_t max_bytes = 1024 * 1024;
    /// Path prefixes (lexically normalised) allowed for reads/writes.
    std::vector<std::string> read_roots{};
    std::vector<std::string> write_roots{};

    /// Borrowed stdin for VM file reads and loadfile/dofile; requires io. Never closed by CCAMR.
    std::FILE* chunk_stdin = nullptr;

    bool any() const noexcept {
        return io || filesystem || process || native_modules || network || env || clock ||
               modules;
    }
};

enum class HostCapability {
    io,
    filesystem,
    process,
    native_modules,
    network,
    env,
    clock,
    modules
};

/// Default allocation ceiling for one `State` when the caller does not choose
/// one. Deliberately independent of `Limits`, which sizes syntax and stack
/// resources only.
inline constexpr std::size_t default_heap_budget = 16u * 1024u * 1024u;

/// Everything a caller chooses when creating a state.
struct StateOptions {
    Limits limits{};
    HostCapabilities capabilities{};
    std::size_t heap_budget = default_heap_budget;
    /// Check gradual type annotations when compiling Lua source.
    bool check_types = false;
};

/// Classification of a raised error. Kept outside `diagnostic.hpp` because it
/// is embedding policy, not frontend syntax.
enum class ErrorKind { runtime, compile, limit, unsupported, out_of_memory, invalid_argument };

inline const char* error_kind_name(ErrorKind kind) noexcept {
    switch (kind) {
    case ErrorKind::runtime: return "runtime";
    case ErrorKind::compile: return "compile";
    case ErrorKind::limit: return "limit";
    case ErrorKind::unsupported: return "unsupported";
    case ErrorKind::out_of_memory: return "out_of_memory";
    case ErrorKind::invalid_argument: return "invalid_argument";
    }
    return "runtime";
}

/// `Error` plus the embedding classification. Derived so plain
/// `catch (const Error&)` sites keep working.
class StateError : public Error {
public:
    StateError(ErrorKind kind, Span where, std::string message)
        : Error(where, std::move(message)), kind_(kind) {}
    ErrorKind kind() const noexcept { return kind_; }
private:
    ErrorKind kind_;
};

[[noreturn]] inline void raise(ErrorKind kind, Span where, std::string message) {
    throw StateError(kind, where, std::move(message));
}

/// A Lua-level error that carries an arbitrary Lua value, not only a string.
///
/// `error(value, level)` and `assert(cond, value)` throw this; the VM's
/// protected-call seam (`vm.hpp`) converts it back into the exact value that a
/// `pcall`/`xpcall` result must contain (a table, nil, number, boolean, ...).
/// `what()` is only a textual rendering for host diagnostics: strings and
/// numbers render as themselves, other values as
/// `(error object is a <type> value)`. `level` is the position level requested
/// by `error`; the VM applies the `source:line: ` prefix because only it knows
/// the frame chain. A plain `State` (no VM) therefore sees the un-prefixed
/// rendering, exactly as before protected calls existed.
class LuaError : public Error {
public:
    LuaError(Span where, Value value, std::int64_t level = 1)
        : Error(where, render(value)), value_(std::move(value)), level_(level) {}
    /// The Lua value the error carries, untouched.
    const Value& value() const noexcept { return value_; }
    /// Requested position level (`<= 0` means "no position").
    std::int64_t level() const noexcept { return level_; }
private:
    static std::string render(const Value& value) {
        std::string text;
        if (value_tostring(value, text)) return text;
        return std::string("(error object is a ") + value.type() + " value)";
    }
    Value value_{};
    std::int64_t level_ = 1;
};

class State;  // defined below; the native-function type needs it first

/// One Lua call's result list as returned by a native function: zero, one or
/// more values. Up to `inline_capacity` values live in the object (the common
/// case for `string.find`, `math.modf`, `next`, `pairs`); more spill to a
/// vector. Empty means "no results", which is distinct from one nil result.
class ValueList {
public:
    static constexpr std::size_t inline_capacity = 4;
    static constexpr std::size_t max_results = 1u << 20;

    ValueList() = default;
    ValueList(std::initializer_list<Value> init) {
        for (const Value& value : init) push_back(value);
    }
    explicit ValueList(std::vector<Value> values) {
        if (values.size() <= inline_capacity) {
            for (const Value& value : values) push_back(value);
            return;
        }
        spill_ = std::move(values);
        size_ = spill_.size();
    }

    void push_back(Value value) {
        if (size_ >= max_results) return;  // bounded; callers check size() first
        if (size_ < inline_capacity) {
            inline_[size_++] = std::move(value);
            return;
        }
        if (spill_.empty()) {
            spill_.reserve(size_ + 1);
            for (std::size_t i = 0; i < size_; ++i) spill_.push_back(std::move(inline_[i]));
        }
        spill_.push_back(std::move(value));
        size_ = spill_.size();
    }
    /// Pads with nil, never truncates below the current size.
    void resize(std::size_t count) {
        while (size_ < count) push_back(Value());
    }
    void clear() noexcept {
        inline_ = {};
        spill_.clear();
        size_ = 0;
    }

    bool empty() const noexcept { return size_ == 0; }
    std::size_t size() const noexcept { return size_; }
    bool spilled() const noexcept { return !spill_.empty(); }
    const Value& operator[](std::size_t index) const noexcept {
        return spilled() ? spill_[index] : inline_[index];
    }
    const Value* data() const noexcept { return spilled() ? spill_.data() : inline_.data(); }
    Value* data() noexcept { return spilled() ? spill_.data() : inline_.data(); }
    const Value* begin() const noexcept { return data(); }
    const Value* end() const noexcept { return data() + size_; }
    const Value& front() const noexcept { return (*this)[0]; }
    std::vector<Value> to_vector() const { return std::vector<Value>(begin(), end()); }

private:
    std::array<Value, inline_capacity> inline_{};
    std::vector<Value> spill_{};
    std::size_t size_ = 0;
};

/// Native functions see a borrowed argument view and must not retain it and
/// produce exactly one value. Kept for every existing call site, adapter and
/// C-ABI convenience wrapper.
using NativeFn = Value (*)(State&, std::span<const Value>, Span);

/// Multi-result native ABI: zero..N values, so a native can express Lua result
/// lists (`string.find` with captures, `math.modf`, `next`, `table.unpack`).
/// A multi entry with the same name wins over the single-value entry inside the
/// VM; the single-value adapter stays callable (`State::find_function`,
/// `run_protected`, the C surface) and keeps returning the first result.
using NativeMultiFn = ValueList (*)(State&, std::span<const Value>, Span);

/// Name -> native function table owned by a state. Iteration is ordered so
/// tests and diagnostics are deterministic.
struct LibraryRegistry {
    std::map<std::string, NativeFn> functions;
    /// Additive: names whose native returns a full result list.
    std::map<std::string, NativeMultiFn> multi_functions;

    bool add(std::string_view name, NativeFn fn) {
        if (name.empty() || fn == nullptr) return false;
        return functions.emplace(std::string(name), fn).second;
    }
    bool add_multi(std::string_view name, NativeMultiFn fn) {
        if (name.empty() || fn == nullptr) return false;
        return multi_functions.emplace(std::string(name), fn).second;
    }
    const NativeFn* find(std::string_view name) const {
        auto it = functions.find(std::string(name));
        return it == functions.end() ? nullptr : &it->second;
    }
    const NativeMultiFn* find_multi(std::string_view name) const {
        auto it = multi_functions.find(std::string(name));
        return it == multi_functions.end() ? nullptr : &it->second;
    }
    bool remove(std::string_view name) { return functions.erase(std::string(name)) != 0; }
    bool remove_multi(std::string_view name) {
        return multi_functions.erase(std::string(name)) != 0;
    }
    std::size_t size() const noexcept { return functions.size(); }
    std::size_t multi_size() const noexcept { return multi_functions.size(); }
    std::vector<std::string> names() const {
        std::vector<std::string> out;
        out.reserve(functions.size());
        for (const auto& entry : functions) out.push_back(entry.first);
        return out;
    }
    std::vector<std::string> multi_names() const {
        std::vector<std::string> out;
        out.reserve(multi_functions.size());
        for (const auto& entry : multi_functions) out.push_back(entry.first);
        return out;
    }
};

struct AllocationStats {
    std::size_t bytes_in_use = 0;
    std::size_t peak_bytes = 0;
    std::size_t allocations = 0;
    std::size_t releases = 0;
    std::size_t budget_bytes = default_heap_budget;
};

/// Reports accounting events to an optional caller hook. `released` is true
/// when `bytes` are returned to the budget.
using AllocHook = void (*)(void* user, std::size_t bytes, bool released);

/// Per-state allocation accounting. It charges logical sizes; it is not a
/// replacement allocator, and `Values`/strings still use the standard library.
class AllocationAccount {
public:
    AllocationAccount() = default;
    explicit AllocationAccount(std::size_t budget) : stats_{} { stats_.budget_bytes = budget; }

    void set_budget(std::size_t budget) noexcept { stats_.budget_bytes = budget; }
    std::size_t budget() const noexcept { return stats_.budget_bytes; }
    const AllocationStats& stats() const noexcept { return stats_; }
    void set_hook(AllocHook hook, void* user) noexcept { hook_ = hook; user_ = user; }

    /// True when `bytes` fit inside the remaining budget.
    bool fits(std::size_t bytes) const noexcept {
        return bytes <= stats_.budget_bytes - stats_.bytes_in_use;
    }
    /// Charges without throwing; returns false when the budget is exhausted.
    bool try_charge(std::size_t bytes) noexcept {
        if (!fits(bytes)) return false;
        stats_.bytes_in_use += bytes;
        ++stats_.allocations;
        if (stats_.bytes_in_use > stats_.peak_bytes) stats_.peak_bytes = stats_.bytes_in_use;
        if (hook_) hook_(user_, bytes, false);
        return true;
    }
    /// Charges or raises `out_of_memory`.
    void charge(std::size_t bytes, Span where) {
        if (!try_charge(bytes)) raise(ErrorKind::out_of_memory, where, "allocation budget exceeded");
    }
    void release(std::size_t bytes) noexcept {
        stats_.bytes_in_use = bytes <= stats_.bytes_in_use ? stats_.bytes_in_use - bytes : 0;
        ++stats_.releases;
        if (hook_) hook_(user_, bytes, true);
    }
private:
    AllocationStats stats_{};
    AllocHook hook_ = nullptr;
    void* user_ = nullptr;
};
/// Outcome of a protected operation. Never carries an exception across a
/// boundary: failures are recorded here and in the state's error slot.
struct ProtectedResult {
    bool ok = true;
    Value value{};
    ErrorKind kind = ErrorKind::runtime;
    std::string message{};
    Span where{};
};

/// The three VM seams. Declared here so every task can call them; defined
/// exactly once in `vm.hpp` (VM owner). `state.hpp` must not include `vm.hpp`.
/// `state_execute` returns a plain `Value`, so it transports only self-owning
/// values; a table/function/userdata/thread result decays to nil because the
/// machine's heap dies with the call. `vm.hpp` adds `state_execute_retained`
/// and `ExecResult` for results that must outlive the call.
Value state_execute(State&, const Program&);
Value coroutine_resume(State&, const Value& thread, const Value* args, std::size_t n);
Value coroutine_yield(State&, const Value* values, std::size_t n);

/// Caller-owned, fully isolated execution state. Two states never share
/// globals, registry entries, limits, capabilities or accounting.
class State {
public:
    State() = default;
    explicit State(StateOptions options) : options_(std::move(options)) { account_.set_budget(options_.heap_budget); }
    State(const State&) = delete;
    State& operator=(const State&) = delete;
    State(State&&) = delete;
    State& operator=(State&&) = delete;
    ~State() = default;

    // --- policy -------------------------------------------------------
    const StateOptions& options() const noexcept { return options_; }
    const Limits& limits() const noexcept { return options_.limits; }
    void set_limits(Limits limits) noexcept { options_.limits = limits; }
    const HostCapabilities& capabilities() const noexcept { return options_.capabilities; }
    /// Replaces the capability record, which is the single authority for host
    /// access (roots and ceilings included). Not `noexcept`: it copies path
    /// lists and can allocate.
    void set_capabilities(HostCapabilities capabilities) {
        options_.capabilities = std::move(capabilities);
    }
    bool permits(HostCapability capability) const noexcept {
        switch (capability) {
        case HostCapability::io: return options_.capabilities.io;
        case HostCapability::filesystem: return options_.capabilities.filesystem;
        case HostCapability::process: return options_.capabilities.process;
        case HostCapability::native_modules: return options_.capabilities.native_modules;
        case HostCapability::network: return options_.capabilities.network;
        case HostCapability::env: return options_.capabilities.env;
        case HostCapability::clock: return options_.capabilities.clock;
        case HostCapability::modules: return options_.capabilities.modules;
        }
        return false;
    }
    /// The collector currently executing on this state, or nullptr when no VM
    /// is attached. `gc_heap_of` (declared below) turns this into a reference
    /// or raises. The machine owns the heap, so the pointer is borrowed and is
    /// detached when the machine is destroyed.
    // Lazily intern only short strings observed by string.format("%p").
    const void* short_string_identity(const std::string& text, Span where) {
        if (short_string_identities_.size() >= limits().format_string_identities &&
            !short_string_identities_.count(text))
            throw Error(where, "string identity limit exceeded");
        return &*short_string_identities_.insert(text).first;
    }
    GcHeap* gc_heap() const noexcept { return gc_heap_; }
    void attach_gc_heap(GcHeap* heap) noexcept { gc_heap_ = heap; }
    void detach_gc_heap(GcHeap* heap) noexcept { if (gc_heap_ == heap) gc_heap_ = nullptr; }
    std::size_t heap_budget() const noexcept { return options_.heap_budget; }
    void set_heap_budget(std::size_t bytes) noexcept { options_.heap_budget = bytes; account_.set_budget(bytes); }
    AllocationAccount& account() noexcept { return account_; }
    const AllocationAccount& account() const noexcept { return account_; }

    // --- globals ------------------------------------------------------
    /// Handle of the globals table. Nil until the object model attaches a real
    /// table with `attach_globals`; the name/value view below works either way.
    Value globals() const noexcept { return globals_handle_; }
    void attach_globals(Value handle) noexcept { globals_handle_ = std::move(handle); }
    Value get_global(std::string_view name) const {
        auto it = globals_map_.find(std::string(name));
        return it == globals_map_.end() ? Value() : it->second;
    }
    bool has_global(std::string_view name) const { return globals_map_.count(std::string(name)) != 0; }
    /// Stores a global. Returns false (no throw) when the name is empty or the
    /// per-state global bound derived from `Limits::locals` is reached.
    bool set_global(std::string_view name, Value value) {
        if (name.empty() || name.size() > 1024) return false;
        auto it = globals_map_.find(std::string(name));
        if (it == globals_map_.end()) {
            if (globals_map_.size() >= options_.limits.locals) return false;
            if (!account_.try_charge(name.size() + sizeof(Value))) return false;
            globals_map_.emplace(std::string(name), std::move(value));
        } else {
            it->second = std::move(value);
        }
        return true;
    }
    bool clear_global(std::string_view name) {
        auto it = globals_map_.find(std::string(name));
        if (it == globals_map_.end()) return false;
        account_.release(it->first.size() + sizeof(Value));
        globals_map_.erase(it);
        return true;
    }
    std::size_t global_count() const noexcept { return globals_map_.size(); }
    /// Ordered snapshot of global names, for deterministic inspection.
    std::vector<std::string> global_names() const {
        std::vector<std::string> out;
        out.reserve(globals_map_.size());
        for (const auto& entry : globals_map_) out.push_back(entry.first);
        return out;
    }

    // --- per-state registry -------------------------------------------
    LibraryRegistry& libraries() noexcept { return libraries_; }
    const LibraryRegistry& libraries() const noexcept { return libraries_; }
    bool register_function(std::string_view name, NativeFn fn) { return libraries_.add(name, fn); }
    const NativeFn* find_function(std::string_view name) const { return libraries_.find(name); }
    /// Multi-result registry (additive). `find_multi_function` lets a library
    /// discover an optional multi-result seam by its documented name.
    bool register_multi_function(std::string_view name, NativeMultiFn fn) {
        return libraries_.add_multi(name, fn);
    }
    const NativeMultiFn* find_multi_function(std::string_view name) const {
        return libraries_.find_multi(name);
    }
    std::size_t multi_function_count() const noexcept { return libraries_.multi_size(); }

    bool register_value(std::string_view name, Value value) {
        if (name.empty() || name.size() > 1024) return false;
        auto it = values_.find(std::string(name));
        if (it != values_.end()) { it->second = std::move(value); return true; }
        if (!account_.try_charge(name.size() + sizeof(Value))) return false;
        values_.emplace(std::string(name), std::move(value));
        return true;
    }
    const Value* find_value(std::string_view name) const {
        auto it = values_.find(std::string(name));
        return it == values_.end() ? nullptr : &it->second;
    }
    bool unregister_value(std::string_view name) {
        auto it = values_.find(std::string(name));
        if (it == values_.end()) return false;
        account_.release(it->first.size() + sizeof(Value));
        values_.erase(it);
        return true;
    }
    std::size_t registry_size() const noexcept { return values_.size(); }

    // --- error policy -------------------------------------------------
    /// Records a failure in the state's single error slot. Called by protected
    /// operations; plain failures raise `StateError` instead.
    void record_error(ErrorKind kind, Span where, std::string message) {
        last_kind_ = kind;
        last_where_ = where;
        last_message_ = std::move(message);
    }
    void clear_error() noexcept { last_message_.clear(); last_where_ = {}; last_kind_ = ErrorKind::runtime; }
    const std::string& error_message() const noexcept { return last_message_; }
    Span error_span() const noexcept { return last_where_; }
    ErrorKind last_error_kind() const noexcept { return last_kind_; }
    bool has_error() const noexcept { return !last_message_.empty(); }

    // --- recursion / reentrancy ---------------------------------------
    /// Native functions may call back into the state. `Limits::stack` also
    /// bounds this in-process call nesting so a hostile callback cannot
    /// exhaust the C++ stack.
    std::size_t call_depth() const noexcept { return call_depth_; }
    bool enter_call() noexcept {
        if (call_depth_ >= options_.limits.stack) return false;
        ++call_depth_;
        return true;
    }
    void leave_call() noexcept { if (call_depth_ > 0) --call_depth_; }

private:
    StateOptions options_{};
    std::map<std::string, Value> globals_map_{};
    Value globals_handle_{};
    LibraryRegistry libraries_{};
    std::map<std::string, Value> values_{};
    AllocationAccount account_{};
    std::string last_message_{};
    Span last_where_{};
    ErrorKind last_kind_ = ErrorKind::runtime;
    std::size_t call_depth_ = 0;
    std::set<std::string> short_string_identities_;
    GcHeap* gc_heap_ = nullptr;
};

/// Names of the optional per-state seams a VM registers so that the pure
/// standard library can obtain function values and metamethod storage. A
/// missing seam is always an explicit `ErrorKind::unsupported`, never a guess.
/// Declared here (not in a library header) because every library header must
/// see them regardless of include order.
namespace native_seams {

/// `(name: string) -> function`: a Lua function value registered in the state,
/// including the hidden iterator entry points below.
inline constexpr const char* kNativeValue = "__ccamr.native.value";
/// `(state: table) -> function`: a fresh gmatch iterator capturing its state.
inline constexpr const char* kGmatchClosure = "__ccamr.native.gmatch";
/// `(object, event-name: string) -> value`: raw metafield lookup.
inline constexpr const char* kMetaGet = "__ccamr.metamethod.get";
/// `(object, key) -> value`: a table read honouring `__index` (`lua_geti`).
inline constexpr const char* kMetaIndex = "__ccamr.metamethod.index";
/// `(object) -> string`: `tostring`/`print` conversion with Lua metatables.
/// Returns nil when the state has no active VM.
inline constexpr const char* kMetaTostring = "__ccamr.metamethod.tostring";
/// `(object) -> metatable`: `getmetatable`, honouring `__metatable`.
inline constexpr const char* kMetaMetatable = "__ccamr.metamethod.metatable";
/// `(table, metatable) -> table`: `setmetatable`.
inline constexpr const char* kMetaSet = "__ccamr.metamethod.set";
/// Multi-result `(object) -> f, s, var` for `__pairs`; zero results when the
/// value has no `__pairs` metafield.
inline constexpr const char* kMetaPairs = "__ccamr.metamethod.pairs";
/// `(option: string, ...) -> value`: the collector's `collectgarbage`. The VM
/// registers it and forwards to `ccamr::gc_control`; a state without a VM has
/// no seam and `collectgarbage` reports its own accounting / refuses.
inline constexpr const char* kGcControl = "__ccamr.gc.control";
/// `(fn, ...) -> results...`: calls a Lua function value from a pure library
/// (`string.gsub` function replacements, function-valued `table.sort`
/// comparators). The whole result list is preserved so a replacement can
/// return several values; errors propagate unchanged through the seam.
inline constexpr const char* kCallValue = "__ccamr.native.call";

/// Hidden iterator entry points. They are shared plain functions: the per-loop
/// state travels in the generic-`for` state variable, so no closure and no host
/// pointer survives a loop.
inline constexpr const char* kIterNext = "__ccamr.iter.next";
inline constexpr const char* kIterIpairs = "__ccamr.iter.ipairs";
inline constexpr const char* kIterGmatch = "__ccamr.iter.gmatch";
inline constexpr const char* kIterUtf8 = "__ccamr.iter.utf8";
inline constexpr const char* kIterUtf8Lax = "__ccamr.iter.utf8lax";

[[noreturn]] inline void unsupported(Span where, std::string_view what,
                                    std::string_view why) {
    throw StateError(ErrorKind::unsupported, where,
                     std::string(what) + ": " + std::string(why));
}

/// Why an iterator cannot be produced without a VM: in Lua it *is* a closure,
/// and a pure library cannot fabricate a function value.
inline constexpr const char* no_vm_iterator =
    "an iterator is a Lua closure; this State has no attached VM to host one "
    "(no __ccamr.native.value seam)";

inline bool has_callable(const State& state) {
    return state.find_function(kNativeValue) != nullptr;
}

/// Resolves a callable function value from the state; explicit `unsupported`
/// when no VM is attached (an iterator cannot be fabricated without one).
inline Value callable(State& state, std::string_view name, Span where) {
    const NativeFn* lookup = state.find_function(kNativeValue);
    if (lookup == nullptr) unsupported(where, name, no_vm_iterator);
    const std::array<Value, 1> args{{Value(std::string(name))}};
    const Value value = (*lookup)(state, std::span<const Value>(args.data(), args.size()), where);
    if (std::string_view(value.type()) != "function")
        unsupported(where, name, "this State did not publish the iterator function");
    return value;
}

/// Raw metafield lookup (`luaL_getmetafield`); nil when nothing is attached.
inline Value metamethod_field(State& state, const Value& object, std::string_view event,
                              Span where) {
    const NativeFn* get = state.find_function(kMetaGet);
    if (get == nullptr) return Value();
    const std::array<Value, 2> args{{object, Value(std::string(event))}};
    return (*get)(state, std::span<const Value>(args.data(), args.size()), where);
}

/// Metamethod-aware read. Returns false when the state has no VM seam, so the
/// caller can fall back to a raw read.
inline bool index_read(State& state, const Value& object, const Value& key, Value& out,
                       Span where) {
    const NativeFn* get = state.find_function(kMetaIndex);
    if (get == nullptr) return false;
    const std::array<Value, 2> args{{object, key}};
    out = (*get)(state, std::span<const Value>(args.data(), args.size()), where);
    return true;
}

/// Calls a function value through the attached VM, preserving the full result
/// list. A state without a VM cannot hold a Lua function, so this is an
/// explicit `unsupported` rather than a silent empty call.
inline ValueList call_value(State& state, const Value& fn, std::span<const Value> args,
                            Span where) {
    const NativeMultiFn* call = state.find_multi_function(kCallValue);
    if (call == nullptr)
        unsupported(where, "native call",
                    "this State has no attached VM to call a function value "
                    "(no __ccamr.native.call seam)");
    std::vector<Value> full;
    full.reserve(args.size() + 1);
    full.push_back(fn);
    for (const Value& value : args) full.push_back(value);
    return (*call)(state, std::span<const Value>(full.data(), full.size()), where);
}

/// Calls `__pairs` when present, adjusted to exactly three results. False (and
/// `out` untouched) when the value has no `__pairs` metafield.
inline bool metamethod_pairs(State& state, const Value& object, ValueList& out, Span where) {
    const NativeMultiFn* call_pairs = state.find_multi_function(kMetaPairs);
    if (call_pairs == nullptr) return false;
    const std::array<Value, 1> args{{object}};
    out = (*call_pairs)(state, std::span<const Value>(args.data(), args.size()), where);
    if (out.empty()) return false;
    out.resize(3);
    return true;
}

/// `getmetatable(object)`; false when the state has no metatable seam.
inline bool get_metatable(State& state, const Value& object, Value& out, Span where) {
    const NativeFn* get = state.find_function(kMetaMetatable);
    if (get == nullptr) return false;
    const std::array<Value, 1> args{{object}};
    out = (*get)(state, std::span<const Value>(args.data(), args.size()), where);
    return true;
}

/// `setmetatable(object, metatable)`; false when the state has no seam.
inline bool set_metatable(State& state, const Value& object, const Value& metatable, Span where) {
    const NativeFn* set = state.find_function(kMetaSet);
    if (set == nullptr) return false;
    const std::array<Value, 2> args{{object, metatable}};
    (void)(*set)(state, std::span<const Value>(args.data(), args.size()), where);
    return true;
}

}  // namespace native_seams

/// `collectgarbage`'s integration point: the executing VM's heap. Declared
/// here (like the VM seams) and defined once in `vm.hpp`; raises
/// `ErrorKind::runtime` when the state has no attached VM.
GcHeap& gc_heap_of(State& state);

namespace stdlib {

/// Installs the complete standard library into `state`'s `LibraryRegistry`:
/// `base`, `math`, `string`, `utf8`, `table`, `io`, `os`, `package`,
/// `coroutine` and `debug`. Idempotent per state; returns the number of names
/// added by this call. Declared here and defined in `vm.hpp` (the same pattern
/// as the VM seams), and called automatically by `ccamr::run`/`State`-aware
/// execution. Embedders that want explicit control keep using each library's
/// own `register_library`.
std::size_t register_standard_libraries(State& state);

}  // namespace stdlib

/// Runs `fn` under a C++ try/catch so callers can honour a no-exception
/// boundary. Never throws; records failures on `state`.
inline ProtectedResult run_protected(State& state, NativeFn fn, const Value* args, std::size_t count, Span where) {
    ProtectedResult result;
    if (fn == nullptr) {
        result.ok = false;
        result.kind = ErrorKind::invalid_argument;
        result.message = "null native function";
        result.where = where;
        state.record_error(result.kind, result.where, result.message);
        return result;
    }
    if (!state.enter_call()) {
        result.ok = false;
        result.kind = ErrorKind::limit;
        result.message = "call nesting limit exceeded";
        result.where = where;
        state.record_error(result.kind, result.where, result.message);
        return result;
    }
    try {
        result.value = fn(state, std::span<const Value>(args, count), where);
    } catch (const StateError& error) {
        result.ok = false;
        result.kind = error.kind();
        result.message = error.what();
        result.where = error.where();
    } catch (const Error& error) {
        result.ok = false;
        result.kind = ErrorKind::runtime;
        result.message = error.what();
        result.where = error.where();
    } catch (const std::exception& error) {
        result.ok = false;
        result.kind = ErrorKind::runtime;
        result.message = error.what();
        result.where = where;
    } catch (...) {
        result.ok = false;
        result.kind = ErrorKind::runtime;
        result.message = "unknown native error";
        result.where = where;
    }
    state.leave_call();
    if (!result.ok) state.record_error(result.kind, result.where, result.message);
    return result;
}

/// Generic protected operation for callables returning `Value`.
template <class Callable>
ProtectedResult run_protected(State& state, Callable&& callable, Span where) {
    ProtectedResult result;
    if (!state.enter_call()) {
        result.ok = false;
        result.kind = ErrorKind::limit;
        result.message = "call nesting limit exceeded";
        result.where = where;
        state.record_error(result.kind, result.where, result.message);
        return result;
    }
    try {
        result.value = std::forward<Callable>(callable)();
    } catch (const StateError& error) {
        result.ok = false;
        result.kind = error.kind();
        result.message = error.what();
        result.where = error.where();
    } catch (const Error& error) {
        result.ok = false;
        result.kind = ErrorKind::runtime;
        result.message = error.what();
        result.where = error.where();
    } catch (const std::exception& error) {
        result.ok = false;
        result.kind = ErrorKind::runtime;
        result.message = error.what();
        result.where = where;
    } catch (...) {
        result.ok = false;
        result.kind = ErrorKind::runtime;
        result.message = "unknown error";
        result.where = where;
    }
    state.leave_call();
    if (!result.ok) state.record_error(result.kind, result.where, result.message);
    return result;
}
}
