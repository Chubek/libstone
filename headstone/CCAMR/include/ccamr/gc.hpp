#pragma once
/// @file gc.hpp
/// @implstring Deterministic, single-threaded tracing collector for the CCAMR
/// object model. `GcHeap` owns every `Object`; roots are registered `Value`
/// slots and `GcRootScope` slot ranges (no global state, no threads). The
/// collector supports incremental tri-colour mark/sweep and generational
/// collection with nursery sweeps and periodic full collections.
/// Table stores install an *automatic* write barrier (see `TableBarrier` in
/// table.hpp), so the VM cannot forget it. Weak tables
/// implement `__mode` = "k", "v", "kv" with Lua 5.4's ephemeron rule for weak
/// keys. Setting a metatable with `__gc` registers the object for finalization;
/// the collector resolves the current `__gc` when it runs.
///
/// Strings: `Value` owns its own `std::string`, so an ordinary Lua string is a
/// payload, not a traceable object. The heap offers an *optional* intern pool
/// with an explicit policy (`StringInternPolicy`) that can be swept in bounded
/// steps; it is not the storage of Lua strings.
///
/// Every allocation, root walk, mark step, weak scan and sweep step is bounded
/// by `GcLimits`; exceeding a bound raises `ccamr::Error` with
/// `ErrorCategory::limit`. The object budget is independent of `Limits`, which
/// sizes syntax and stack resources (the frozen `Limits` type is not edited
/// here).
#include "diagnostic.hpp"
#include "metamethod.hpp"
#include "object.hpp"
#include "table.hpp"
#include "value.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace ccamr {

class GcHeap;

/// Resource bounds for one heap. Chosen independently of `Limits`, whose
/// numeric fields are frozen to the wave-1 owner of diagnostic.hpp.
struct GcLimits {
    /// Maximum number of live objects.
    std::size_t max_objects = 1u << 20;
    /// Approximate maximum retained bytes (headers, table slots, upvalue slots,
    /// userdata storage, interned strings).
    std::size_t max_bytes = 64u << 20;
    /// Maximum values inspected / objects scanned during one collection.
    std::size_t max_mark_work = 8u << 20;
    /// Maximum objects waiting in the finalizer queue.
    std::size_t max_finalizers = 4096;
    /// Maximum interned string count and bytes (heap-owned pool).
    std::size_t max_interned = 1u << 16;
    std::size_t max_interned_bytes = 1u << 20;
    /// Bytes allocated since the last completed collection that make
    /// `safepoint()` start a collection.
    std::size_t allocation_threshold = 64u << 10;
    /// Maximum simultaneously live `GcRootScope` slot ranges. One VM frame
    /// registers four (slots, varargs, closure, open list), so this must cover
    /// `Limits::stack` plus suspended coroutine frames.
    std::size_t max_root_ranges = 1u << 16;
    /// Maximum simultaneously live `GcWeakHandle` objects per heap.
    std::size_t max_weak_handles = 1u << 12;
    /// Objects swept per `step()` when the caller passes no work hint.
    std::size_t sweep_batch = 256;
};

/// Tuning for the *automatic* (safepoint-driven) collection policy. The three
/// knobs correspond to Lua 5.4's `collectgarbage("incremental", pause,
/// stepmul, stepsize)`. The first two are percentages; `stepsize` is the
/// base-2 exponent of the allocation interval in bytes.
///
/// * `pause` (default 200): a new cycle starts once allocation since the last
///   completed cycle reaches `pause - 100` percent of the live bytes recorded
///   at that completion (`GcHeap::collection_trigger_bytes()`), never below
///   `GcLimits::allocation_threshold` and never below the step interval.
/// * `stepmul` (default 100): one safepoint pays for `stepmul` percent of one
///   grey-object scan per KiB allocated since the last cycle started. It is a
///   work budget, not a speed promise, and it is clamped to the heap's own
///   `GcLimits::max_mark_work` budget by the state machine.
/// * `stepsize` (default 13, 8 KiB): the minimum bytes of allocation between two
///   automatic safepoint steps while a cycle is already running.
///
/// Zero in the Lua mode command leaves the parameter unchanged. A zero
/// step exponent passed to the C++ setter lets each safepoint advance a cycle.
struct GcTuning {
    int pause = 200;
    int stepmul = 100;
    int stepsize = 13;
};

enum class GcMode : std::uint8_t { incremental, generational };

/// Collection phase. `idle` means no collection in progress and the heap is
/// quiescent: a new `step` starts a fresh collection from the root set.
/// `marking` traces the graph, `finalizing` drains resurrection from queued
/// `__gc` objects and settles ephemerons, `sweeping` destroys the unmarked
/// objects in bounded batches.
enum class GcPhase : std::uint8_t { idle = 0, marking = 1, finalizing = 2, sweeping = 3 };

/// Counters, for tests and diagnostics. All values are deterministic.
struct GcStats {
    std::size_t collections = 0;          ///< completed collections
    std::size_t objects_freed = 0;        ///< total objects destroyed
    std::size_t bytes_freed = 0;          ///< total bytes released
    std::size_t finalizers_run = 0;       ///< total `__gc` calls attempted
    std::size_t weak_entries_cleared = 0; ///< weak entries removed
    std::size_t mark_work = 0;            ///< work spent in the last collection
    std::size_t sweep_work = 0;           ///< objects visited by the last sweep
    std::size_t strings_collected = 0;    ///< interned strings swept (policy)
    std::size_t minor_collections = 0;
};

/// Interning policy for the heap-owned string pool (see `GcHeap::intern`).
/// `disabled`: `intern` returns nullptr and the pool stays empty.
/// `retained`: identical bytes return one stable pointer for the heap's life
///           (the historical behaviour; nothing is collected).
/// `collected`: unpinned pool entries may be freed by the bounded sweep of a
///           collection. Pointers returned by a previous `intern` call are then
///           invalid: only `GcStringPin` guarantees the pointer's lifetime.
/// The default is `retained`, so existing embedders keep stable pointers.
enum class StringInternPolicy : std::uint8_t { disabled = 0, retained = 1, collected = 2 };

namespace gc_detail {

inline WeakMode weak_mode_of(const Object* object) noexcept {
    WeakMode mode;
    if (object == nullptr || object->kind() != ObjectKind::table) return mode;
    const Table* metatable = table_of(object->metatable());
    if (metatable == nullptr) return mode;
    const Value* field = metatable->raw_field("__mode");
    const std::string* text = field == nullptr ? nullptr : field->as_string();
    if (text == nullptr || text->size() > 40) return mode;  // Lua 5.4.9's short strings
    for (char c : *text) {
        if (c == '\0') break;
        if (c == 'k') mode.keys = true;
        if (c == 'v') mode.values = true;
    }
    return mode;
}

/// Diagnostic helper: does the object's *current* metatable have `__gc`? The
/// collector does not use this to decide finalization (Lua's set-time rule is
/// captured in `Object::finalizable()`); it is here for hosts that
/// want to inspect a metatable.
inline bool has_gc_finalizer(const Object* object) {
    return object != nullptr && object_detail::metatable_gc_field(object->metatable()) != nullptr;
}

[[noreturn]] inline void limit_error(const char* what) {
    throw Error(Span{}, std::string("gc: ") + what, ErrorCategory::limit);
}

/// Destruction must be explicit: `Object` has no virtual destructor (its first
/// member is the kind prefix read by value.hpp), so delete through the tag.
inline void destroy_object(Object* object) noexcept {
    switch (object->kind()) {
        case ObjectKind::table: delete static_cast<TableObject*>(object); break;
        case ObjectKind::function: delete static_cast<FunctionObject*>(object); break;
        case ObjectKind::userdata: delete static_cast<UserdataObject*>(object); break;
        case ObjectKind::thread: delete static_cast<ThreadObject*>(object); break;
    }
}

}  // namespace gc_detail

/// Liveness token shared by a heap and the weak handles that point into it. It
/// is *not* an object reference count: it only lets a handle detect that its
/// heap is gone instead of dereferencing freed memory.
struct GcHeapToken {
    bool alive = true;
};

/// One isolated heap: owns objects, the root registry, weak/ephemeron
/// bookkeeping and the finalizer queue. Copying/moving is disabled so root
/// slot addresses stay stable.
class GcHeap {
public:
    explicit GcHeap(GcLimits limits = {}) : limits_(limits) {}
    GcHeap(const GcHeap&) = delete;
    GcHeap& operator=(const GcHeap&) = delete;
    GcHeap(GcHeap&&) = delete;
    GcHeap& operator=(GcHeap&&) = delete;
    ~GcHeap() {
        clear_objects();
        if (token_) token_->alive = false;
    }

    // --- limits and accounting ----------------------------------------
    const GcLimits& limits() const noexcept { return limits_; }
    void set_limits(GcLimits limits) { limits_ = limits; }
    std::size_t object_count() const noexcept { return live_objects_; }
    /// Bytes charged at allocation or the last recount. Tables and strings
    /// can grow afterwards, so call `recount_bytes()` to update the estimate.
    std::size_t bytes_used() const noexcept { return bytes_used_; }
    /// Recompute `bytes_used()` from every live object's current
    /// `memory_bytes()` (headers, arrays, hash slots, upvalue slots, userdata
    /// storage and string payloads nested in tables/upvalues). The walk is
    /// allocation-free and deterministic; it is the exact figure behind
    /// `collectgarbage('count')`. Interned pool bytes are reported separately
    /// by `interned_bytes()`.
    std::size_t recount_bytes() noexcept {
        std::size_t total = 0;
        for (Object* object : objects_) {
            if (object == nullptr) continue;
            switch (object->kind()) {
                case ObjectKind::table:
                    object->bytes_ = static_cast<TableObject*>(object)->memory_bytes();
                    break;
                case ObjectKind::function:
                    object->bytes_ = static_cast<FunctionObject*>(object)->memory_bytes();
                    break;
                case ObjectKind::userdata:
                    object->bytes_ = static_cast<UserdataObject*>(object)->memory_bytes();
                    break;
                case ObjectKind::thread:
                    object->bytes_ = static_cast<ThreadObject*>(object)->memory_bytes();
                    break;
            }
            total += object->bytes_;
        }
        bytes_used_ = total;
        return total;
    }
    std::size_t bytes_budget() const noexcept { return limits_.max_bytes; }
    std::size_t object_budget() const noexcept { return limits_.max_objects; }
    const GcStats& stats() const noexcept { return stats_; }
    std::size_t bytes_since_collection() const noexcept { return bytes_since_collection_; }
    /// Deterministic allocation order of the live objects (oldest first).
    /// During an incremental sweep the dead slots are already gone, so this is
    /// exactly the live set as observed by the mutator.
    std::vector<Value> live_objects() const {
        std::vector<Value> out;
        out.reserve(live_objects_);
        for (const Object* object : objects_)
            if (object != nullptr) out.push_back(Value(const_cast<Object*>(object)));
        return out;
    }

    // --- automatic collection control ---------------------------------
    /// Lua's `gc stop`: suspend *automatic* collection (`safepoint`). Explicit
    /// `collect()`/`step()` still work, exactly like Lua.
    void set_stopped(bool stopped) noexcept { stopped_ = stopped; }
    bool stopped() const noexcept { return stopped_; }
    bool running() const noexcept { return !stopped_; }
    bool running_finalizers() const noexcept { return running_finalizers_; }
    GcMode mode() const noexcept { return mode_; }
    void set_mode(GcMode mode);
    void set_generational_tuning(int minor, int major) noexcept {
        if (minor != 0) minor_multiplier_ = static_cast<std::uint8_t>(minor);
        if (major != 0) major_multiplier_ = static_cast<std::uint8_t>(major / 4) * 4u;
    }
    /// Also account for temporary allocation pressure outside the owned heap
    /// (e.g. Lua strings, which are stored inline in Value).
    void account_allocation(std::size_t bytes) noexcept {
        const auto room = std::numeric_limits<std::size_t>::max() - bytes_since_collection_;
        bytes_since_collection_ += bytes > room ? room : bytes;
    }

    // --- automatic (safepoint) tuning ---------------------------------
    /// Live knobs for the automatic policy; see `GcTuning`.
    const GcTuning& tuning() const noexcept { return tuning_; }
    /// Install a tuning set. Negative values are clamped to zero.
    void set_tuning(GcTuning tuning) noexcept {
        tuning_.pause = tuning.pause < 0 ? 0 : tuning.pause;
        tuning_.stepmul = tuning.stepmul < 0 ? 0 : tuning.stepmul;
        tuning_.stepsize = tuning.stepsize < 0 ? 0 : tuning.stepsize;
    }
    /// Setters return the *previous* value, like Lua's `setpause`/`setstepmul`.
    int pause() const noexcept { return tuning_.pause; }
    int stepmul() const noexcept { return tuning_.stepmul; }
    int stepsize() const noexcept { return tuning_.stepsize; }
    int set_pause(int value) noexcept {
        const int previous = tuning_.pause;
        GcTuning next = tuning_;
        next.pause = value;
        set_tuning(next);
        return previous;
    }
    int set_stepmul(int value) noexcept {
        const int previous = tuning_.stepmul;
        GcTuning next = tuning_;
        next.stepmul = value;
        set_tuning(next);
        return previous;
    }
    int set_stepsize(int value) noexcept {
        const int previous = tuning_.stepsize;
        GcTuning next = tuning_;
        next.stepsize = value;
        set_tuning(next);
        return previous;
    }
    /// Byte threshold at which `safepoint()` starts a new cycle: the largest of
    /// the configured `allocation_threshold`, the step interval and `pause - 100` percent
    /// of the live bytes recorded when the last cycle completed. Pure function
    /// of the heap's state, so tests can assert it exactly.
    std::size_t collection_trigger_bytes() const noexcept {
        std::size_t trigger = limits_.allocation_threshold;
        if (mode_ == GcMode::generational) {
            const std::size_t minor_bytes = percentage(bytes_at_last_collection_, minor_multiplier_);
            return minor_bytes > trigger ? minor_bytes : trigger;
        }
        const std::size_t step_bytes = step_interval_bytes();
        if (step_bytes > trigger) trigger = step_bytes;
        const unsigned extra = tuning_.pause > 100 ? static_cast<unsigned>(tuning_.pause - 100) : 0;
        const std::size_t pause_bytes = percentage(bytes_at_last_collection_, extra);
        if (pause_bytes > trigger) trigger = pause_bytes;
        return trigger;
    }
    /// Work budget one automatic safepoint spends: `stepmul` percent of one
    /// unit per KiB allocated since the last completed cycle, at least 1.
    std::size_t safepoint_work() const noexcept {
        const std::size_t kib = bytes_since_collection_ / 1024u;
        const std::size_t units = percentage(kib, static_cast<unsigned>(tuning_.stepmul));
        return units == 0 ? 1u : units;
    }
    /// Live bytes recorded when the last cycle completed (the `pause` base).
    std::size_t bytes_at_last_collection() const noexcept { return bytes_at_last_collection_; }

    // --- object allocation --------------------------------------------
    /// Allocate a table object. When the object or byte budget would be
    /// exceeded, raises `ErrorCategory::limit` and allocates nothing.
    TableObject* allocate_table(TableLimits table_limits = {}) {
        return allocate<TableObject>(table_limits);
    }
    FunctionObject* allocate_function() { return allocate<FunctionObject>(); }
    UserdataObject* allocate_userdata(std::size_t size) {
        return allocate<UserdataObject>(size);
    }
    ThreadObject* allocate_thread(CoroutineState* coroutine = nullptr) {
        return allocate<ThreadObject>(coroutine);
    }

    /// `Value` factories for the VM and standard library.
    Value make_table(TableLimits table_limits = {}) {
        return Value(allocate_table(table_limits));
    }
    Value make_function() { return Value(allocate_function()); }
    Value make_userdata(std::size_t size) { return Value(allocate_userdata(size)); }
    Value make_thread(CoroutineState* coroutine = nullptr) {
        return Value(allocate_thread(coroutine));
    }

    /// Allocation order of objects (deterministic, starts at 0).
    std::uint64_t next_sequence() const noexcept { return next_sequence_; }

    // --- root registry -------------------------------------------------
    /// Register a root slot. The pointer must stay valid and is read at every
    /// mark. Registering the same slot twice is a no-op.
    void register_root(Value* slot) {
        if (slot == nullptr) return;
        for (Value* registered : roots_)
            if (registered == slot) return;
        roots_.push_back(slot);
    }
    /// Removes one registration; returns false when the slot was not a root.
    bool unregister_root(Value* slot) noexcept {
        for (std::size_t i = 0; i < roots_.size(); ++i) {
            if (roots_[i] == slot) {
                roots_.erase(roots_.begin() + static_cast<std::ptrdiff_t>(i));
                return true;
            }
        }
        return false;
    }
    /// Register every slot in a contiguous `Value` range (stack frames,
    /// upvalue arrays, locale arrays).
    void register_roots(Value* first, std::size_t count) {
        for (std::size_t i = 0; i < count; ++i) register_root(first + i);
    }
    bool unregister_roots(Value* first, std::size_t count) noexcept {
        bool removed = false;
        for (std::size_t i = 0; i < count; ++i) removed = unregister_root(first + i) || removed;
        return removed;
    }
    void clear_roots() noexcept { roots_.clear(); }
    std::size_t root_count() const noexcept { return roots_.size(); }
    const Value* root_at(std::size_t index) const noexcept { return roots_[index]; }

    // --- rooted slot ranges (stack/frame/coroutine tracing) -------------
    /// Roots for a *contiguous* array of `Value` slots that the heap does not
    /// own, such as a VM frame's register file, a coroutine stack or a vararg
    /// array. Ranges are the intended VM integration: push once when a frame or
    /// coroutine stack is created, re-point or resize it as the stack moves, pop
    /// when it dies. The returned id is stable and may be released out of order
    /// (coroutines do), so this is never a raw push/pop stack. A range with
    /// `count == 0` is legal and traces nothing.
    ///
    /// The caller must keep `[first, first + count)` alive until `pop_root_range`.
    /// Exceeding `GcLimits::max_root_ranges` raises `ErrorCategory::limit`.
    using RootRangeId = std::size_t;
    RootRangeId push_root_range(const Value* first, std::size_t count);
    /// Re-point an existing range (e.g. a frame's slot vector reallocated).
    void set_root_range(RootRangeId id, const Value* first, std::size_t count) noexcept;
    /// Pop (release) a range; the id becomes invalid. Unknown ids are ignored.
    bool pop_root_range(RootRangeId id) noexcept;
    std::size_t root_range_count() const noexcept { return active_root_ranges_; }
    std::size_t rooted_slots() const noexcept { return rooted_slots_; }
    /// Liveness token for `GcWeakHandle`; see `GcHeapToken`.
    const std::shared_ptr<GcHeapToken>& token() const noexcept { return token_; }

    // --- weak handles (C++ anchors) ------------------------------------
    /// Register/unregister a weak handle slot. Internal seam for
    /// `GcWeakHandle`; a slot is nulled when the object it names is swept and
    /// when the heap dies. No reference counts are involved anywhere.
    bool register_weak_slot(Object** slot);
    void unregister_weak_slot(Object** slot) noexcept;
    std::size_t weak_handle_count() const noexcept { return weak_slots_.size(); }

    // --- write barrier --------------------------------------------------
    /// Shade `child` when `parent` is already marked (black). Table stores call
    /// this automatically through the heap-installed `TableBarrier`; upvalue
    /// and registry stores still call it explicitly. A no-op when no collection
    /// is in progress. Table writes use a rescan so their weak edges are
    /// evaluated with the correct modes before sweeping.
    void write_barrier(const Value& parent, const Value& child) {
        if (phase_ != GcPhase::marking && phase_ != GcPhase::finalizing) return;
        const Object* parent_object = parent.as_object();
        if (parent_object == nullptr || !parent_object->marked_) return;
        shade(child);
    }

    /// An upvalue cell may be shared by a marked closure other than the
    /// closure used for the write. Shade conservatively without an owner test.
    void upvalue_write_barrier(const Value& child) {
        if (phase_ == GcPhase::marking || phase_ == GcPhase::finalizing) shade(child);
    }

    // --- collection -----------------------------------------------------
    GcPhase phase() const noexcept { return phase_; }
    bool collecting() const noexcept { return phase_ != GcPhase::idle; }
    bool sweeping() const noexcept { return phase_ == GcPhase::sweeping; }
    std::size_t grey_count() const noexcept { return grey_.size(); }
    std::size_t ephemeron_count() const noexcept { return ephemerons_.size(); }
    std::size_t pending_finalizer_count() const noexcept { return finalizers_.size(); }
    bool has_pending_finalizers() const noexcept { return !finalizers_.empty(); }
    std::size_t sweep_cursor() const noexcept { return sweep_index_; }

    /// Attach the metamethod host used to invoke `__gc`. When null (the
    /// default), `collect()` still queues finalizers but leaves them pending
    /// for `run_finalizers(host)`.
    void set_metamethod_host(MetamethodHost* host) noexcept { host_ = host; }
    MetamethodHost* metamethod_host() const noexcept { return host_; }

    /// Full collection. May end with pending finalizers; they run automatically
    /// when a metamethod host is attached.
    void collect();
    /// Incremental collection. `work` bounds the grey objects scanned and the
    /// objects swept by *this* call; `GcLimits::max_mark_work` bounds the whole
    /// collection. Returns true while the collection is still running
    /// (marking, finalizing or sweeping), false when it is complete. `work == 0`
    /// only starts/advances the state machine without scanning.
    bool step(std::size_t work);
    /// Lua step request in KiB. A generational step normally performs a
    /// nursery collection without reporting an incremental cycle boundary.
    bool control_step(int kib);
    /// Continue an existing collection to completion without running
    /// finalizers. Returns true when a collection was running.
    bool finish();
    /// Run queued finalizers in reverse enqueue order. Returns the number run.
    std::size_t run_finalizers(MetamethodHost& host);
    /// Terminal operation for a VM that is about to destroy this heap.
    void finalize_at_close(MetamethodHost& host) noexcept;
    std::size_t run_finalizers() {
        return host_ == nullptr ? 0 : run_finalizers(*host_);
    }
    /// VM safepoint: continues an active collection, or starts one when enough
    /// bytes were allocated since the last completed one. Never starts a
    /// collection while `stopped()`. Returns true when work was done.
    bool safepoint();

    // --- string pool (optional interning with bounded collection) -------
    /// Set the pool policy; changing to `disabled` drops the whole pool (and so
    /// invalidates every pointer `intern` returned).
    void set_string_intern_policy(StringInternPolicy policy);
    StringInternPolicy string_intern_policy() const noexcept { return intern_policy_; }
    /// Intern `bytes` under the current policy:
    ///  * `disabled`  -> nullptr;
    ///  * `retained`  -> stable pointer, deduplicated, never collected;
    ///  * `collected` -> stable pointer while pinned (see `GcStringPin`) or
    ///                   until the next sweep collects it; unavailable when it
    ///                   would exceed `max_interned`/`max_interned_bytes`.
    /// A `Value` never stores a pointer into the pool: it owns its own
    /// `std::string`, so collecting a pool entry cannot corrupt a Lua value.
    const std::string* intern(std::string_view bytes);
    /// Pin/unpin an interned entry. Pins are counts on the *pool entry* (not on
    /// objects): no reference counting of garbage-collected objects is implied.
    /// Both take the pointer returned by `intern` and return false when it is
    /// not a live pool entry.
    bool pin_interned(const std::string* text) noexcept;
    bool unpin_interned(const std::string* text) noexcept;
    std::size_t interned_count() const noexcept { return interned_live_; }
    std::size_t interned_bytes() const noexcept { return interned_bytes_; }
    std::size_t interned_pins() const noexcept { return interned_pins_; }

 private:
    static std::size_t percentage(std::size_t bytes, unsigned multiplier) noexcept {
        const auto max = std::numeric_limits<std::size_t>::max();
        const auto whole = bytes / 100u;
        const auto tail = static_cast<std::uint64_t>(bytes % 100u) * multiplier / 100u;
        if (multiplier != 0 && whole > (max - tail) / multiplier) return max;
        return whole * multiplier + static_cast<std::size_t>(tail);
    }
    std::size_t step_interval_bytes() const noexcept {
        if (tuning_.stepsize == 0) return 0;
        if (tuning_.stepsize >= std::numeric_limits<std::size_t>::digits)
            return std::numeric_limits<std::size_t>::max();
        return std::size_t{1} << tuning_.stepsize;
    }
    template <class T, class... Args>
    T* allocate(Args&&... args) {
        std::unique_ptr<T> owned;
        try {
            owned = std::make_unique<T>(std::forward<Args>(args)...);
        } catch (const std::bad_alloc&) {
            gc_detail::limit_error("out of memory allocating object");
        }
        const std::size_t bytes = owned->memory_bytes();
        if (live_objects_ + 1 > limits_.max_objects)
            gc_detail::limit_error("object budget exhausted");
        if (bytes_used_ > limits_.max_bytes || bytes > limits_.max_bytes - bytes_used_)
            gc_detail::limit_error("heap byte budget exhausted");
        objects_.push_back(owned.get());  // may throw; unique_ptr still owns
        T* raw = owned.release();
        raw->bytes_ = bytes;
        raw->sequence_ = next_sequence_++;
        raw->heap_ = this;
        raw->metatable_hook_ = &GcHeap::table_metatable_hook;
        // Allocate-black during a collection: a brand-new object cannot be
        // reachable from an untraced edge yet, and the write barrier shades its
        // children as they are added. This keeps a sweep that is already running
        // from destroying an object the mutator just created.
        if (phase_ != GcPhase::idle) {
            raw->marked_ = true;
            raw->needs_remark_ = true;
        }
        install_table_barrier(raw);
        bytes_used_ += bytes;
        account_allocation(bytes);
        ++live_objects_;
        return raw;
    }

    /// Table stores must not need a hand-written barrier, so each heap-owned
    /// table gets a hook whose context is the owning `Object*`. A standalone
    /// `Table` (never passed through a heap) keeps an inactive hook.
    template <class T>
    void install_table_barrier(T* raw) noexcept {
        if constexpr (std::is_same_v<T, TableObject>) {
            raw->table.set_barrier(TableBarrier{raw, &GcHeap::table_barrier_hook});
            raw->table.set_metatable_hook(
                Table::MetatableHook{raw, &GcHeap::table_metatable_hook});
        }
    }
    static void table_barrier_hook(void* context, const Value& child) noexcept;
    /// Applied when a heap-owned table's metatable is installed through `Table`
    /// (or `Object::set_metatable`): Lua's sticky `__gc` set-time rule.
    static void table_metatable_hook(void* context, const Value& metatable) noexcept;

    void clear_objects() noexcept;
    void begin_marking();
    void mark_roots();
    void generational_step(bool allow_major);
    void remark();
    void spend_mark_work();
    /// Called when marking is exhausted: queue finalizers, then settle their
    /// resurrection graph and ephemerons before weak clearing.
    void begin_finalizing();
    /// Clear `__mode` entries and start the incremental sweep.
    void begin_sweeping();
    /// Sweep up to `work` objects; returns true when the sweep is complete.
    bool sweep_objects(std::size_t work);
    void finish_sweep();
    void finish_collection();
    void shade(const Value& value);
    void drain_grey(std::size_t limit);
    void process_object(Object* object);
    void process_table(TableObject* table);
    bool process_ephemerons();
    bool mark_value(const Value& value);
    bool is_alive(const Value& value) const noexcept;
    bool is_dead(const Value& value) const noexcept;
    void clear_weak_table(TableObject* table, bool values_only);
    void clear_all_weak_tables(bool values_only);
    void queue_finalizers();
    /// Null every weak-handle slot that names `object` (called on sweep).
    void expire_weak_slots(const Object* object) noexcept;
    /// Free up to `work` unpinned interned strings under the `collected` policy.
    std::size_t sweep_interned(std::size_t work);
    void clear_interned() noexcept;

    GcLimits limits_{};
    GcStats stats_{};
    std::vector<Object*> objects_{};
    std::vector<Value*> roots_{};
    /// Rooted slot ranges; slots are reused so ids stay dense and deterministic.
    struct RootRange {
        const Value* first = nullptr;
        std::size_t count = 0;
        bool active = false;
    };
    std::vector<RootRange> root_ranges_{};
    std::vector<Object**> weak_slots_{};
    std::vector<Object*> grey_{};
    std::vector<Object*> ephemerons_{};
    std::vector<Object*> finalizers_{};
    /// Interned strings: unique_ptr keeps the `std::string` address stable while
    /// the slot itself may be dropped by the sweep.
    struct InternedEntry {
        std::string text;
        std::size_t pins = 0;
    };
    std::vector<std::unique_ptr<InternedEntry>> interned_storage_{};
    std::map<std::string, std::size_t> interned_{};
    std::size_t interned_live_ = 0;
    std::size_t interned_bytes_ = 0;
    std::size_t interned_pins_ = 0;
    std::size_t interned_sweep_cursor_ = 0;
    StringInternPolicy intern_policy_ = StringInternPolicy::retained;
    std::size_t bytes_used_ = 0;
    std::size_t bytes_since_collection_ = 0;
    std::size_t bytes_at_last_collection_ = 0;
    std::size_t bytes_at_last_step_ = 0;
    std::size_t bytes_at_last_major_ = 0;
    std::size_t mature_count_ = 0;
    std::size_t survivor_count_ = 0;
    std::size_t collection_first_ = 0;
    unsigned minor_multiplier_ = 20;
    unsigned major_multiplier_ = 100;
    GcMode mode_ = GcMode::incremental;
    bool minor_collection_ = false;
    GcTuning tuning_{};
    bool safepoint_cycle_start_ = false;
    std::size_t work_used_ = 0;
    std::size_t live_objects_ = 0;
    std::size_t active_root_ranges_ = 0;
    std::size_t rooted_slots_ = 0;
    std::size_t sweep_index_ = 0;
    std::size_t sweep_end_ = 0;
    std::size_t sweep_visited_ = 0;
    std::uint64_t next_sequence_ = 0;
    std::uint64_t next_finalizer_order_ = 0;
    std::shared_ptr<GcHeapToken> token_ = std::make_shared<GcHeapToken>();
    GcPhase phase_ = GcPhase::idle;
    bool stopped_ = false;
    bool running_finalizers_ = false;
    bool closing_ = false;
    MetamethodHost* host_ = nullptr;
};

/// RAII root: keeps one `Value` registered for the lifetime of the guard.
class GcRoot {
public:
    GcRoot(GcHeap& heap, Value value = Value())
        : heap_(&heap), value_(std::move(value)) {
        heap_->register_root(&value_);
    }
    GcRoot(const GcRoot&) = delete;
    GcRoot& operator=(const GcRoot&) = delete;
    GcRoot(GcRoot&& other) noexcept
        : heap_(other.heap_), value_(std::move(other.value_)) {
        if (heap_ != nullptr) {
            heap_->unregister_root(&other.value_);
            heap_->register_root(&value_);
        }
        other.heap_ = nullptr;
    }
    GcRoot& operator=(GcRoot&& other) noexcept {
        if (this != &other) {
            if (heap_ != nullptr) heap_->unregister_root(&value_);
            heap_ = other.heap_;
            value_ = std::move(other.value_);
            if (heap_ != nullptr) {
                heap_->unregister_root(&other.value_);
                heap_->register_root(&value_);
            }
            other.heap_ = nullptr;
        }
        return *this;
    }
    ~GcRoot() {
        if (heap_ != nullptr) heap_->unregister_root(&value_);
    }

    Value& value() noexcept { return value_; }
    const Value& value() const noexcept { return value_; }
    void set(Value value) { value_ = std::move(value); }
    GcHeap* heap() const noexcept { return heap_; }

private:
    GcHeap* heap_ = nullptr;
    Value value_{};
};

// ---------------------------------------------------------------------------
// Collector implementation
// ---------------------------------------------------------------------------

inline void GcHeap::clear_objects() noexcept {
    for (Object* object : objects_) {
        if (object == nullptr) continue;
        object->heap_ = nullptr;
        gc_detail::destroy_object(object);
    }
    objects_.clear();
    grey_.clear();
    ephemerons_.clear();
    finalizers_.clear();
    roots_.clear();
    // A handle that outlives its heap must read as expired, never dangle.
    for (Object** slot : weak_slots_)
        if (slot != nullptr) *slot = nullptr;
    weak_slots_.clear();
    root_ranges_.clear();
    active_root_ranges_ = 0;
    rooted_slots_ = 0;
    clear_interned();
    bytes_used_ = 0;
    live_objects_ = 0;
}

inline void GcHeap::begin_marking() {
    phase_ = GcPhase::marking;
    grey_.clear();
    ephemerons_.clear();
    work_used_ = 0;
    sweep_index_ = 0;
    sweep_end_ = 0;
    sweep_visited_ = 0;
    collection_first_ = minor_collection_ ? mature_count_ : 0;
    // Mature tables that have not changed since a full collection contain
    // only mature references. Revisit remembered tables, anything whose
    // metatable could change its weakness, and public non-table objects whose
    // upvalue storage can be mutated directly by embedders.
    for (std::size_t i = 0; i < collection_first_; ++i) {
        Object* object = objects_[i];
        if (object->kind() == ObjectKind::table && !object->needs_remark_ &&
            object->metatable().is_nil()) {
            object->marked_ = true;
        } else {
            shade(Value(object));
        }
    }
    mark_roots();
}

inline void GcHeap::spend_mark_work() {
    if (++work_used_ > limits_.max_mark_work)
        gc_detail::limit_error("mark work budget exceeded");
}

inline void GcHeap::mark_roots() {
    for (Value* root : roots_)
        if (root != nullptr) {
            spend_mark_work();
            shade(*root);
        }
    for (const RootRange& range : root_ranges_) {
        if (!range.active || range.first == nullptr) continue;
        for (std::size_t i = 0; i < range.count; ++i) {
            spend_mark_work();
            shade(range.first[i]);
        }
    }
    // Pending finalizers are implicit roots: their object and graph must stay
    // alive until the finalizer has run.
    for (Object* pending : finalizers_) shade(Value(pending));
}

inline void GcHeap::shade(const Value& value) {
    Object* object = value.as_object();
    if (object == nullptr || object->heap_ != this || object->marked_ || object->grey_) return;
    grey_.push_back(object);
    object->grey_ = true;
}

inline bool GcHeap::mark_value(const Value& value) {
    Object* object = value.as_object();
    if (object == nullptr || object->heap_ != this || object->marked_ || object->grey_) return false;
    spend_mark_work();
    shade(value);
    return true;
}

inline bool GcHeap::is_alive(const Value& value) const noexcept {
    const Object* object = value.as_object();
    return object == nullptr || object->heap_ != this || object->marked_ || object->grey_;
}
inline bool GcHeap::is_dead(const Value& value) const noexcept {
    return !is_alive(value);
}

inline void GcHeap::process_table(TableObject* table_object) {
    const WeakMode mode = gc_detail::weak_mode_of(table_object);
    Table& table = table_object->table;
    if (mode.any() && !table_object->weak_listed_) {
        table_object->weak_listed_ = true;
        ephemerons_.push_back(table_object);
    }
    if (!mode.values) {
        for (const Value& value : table.array_) {
            spend_mark_work();
            shade(value);
        }
    }
    for (TableEntry& entry : table.hash_) {
        spend_mark_work();
        if (entry.value.is_nil()) {
            entry.discard_dead_key_payload();
            continue;
        }
        if (!mode.keys) shade(entry.key);
        // Weak keys make values ephemeron-conditioned: they are marked only by
        // process_ephemerons() once their key is proven alive.
        if (!mode.values && (!mode.keys || is_alive(entry.key))) shade(entry.value);
    }
    // Drop dead long-string cursors when no copy can be passed back to next.
    // Surviving entries retain their relative traversal order.
    const auto end = std::remove_if(table.hash_.begin(), table.hash_.end(),
        [](const TableEntry& entry) { return entry.key.is_nil() && entry.deleted_string.expired(); });
    if (end != table.hash_.end()) {
        table.hash_.erase(end, table.hash_.end());
        if (table.hash_.size() <= table.hash_.capacity() / 4)
            table.hash_.shrink_to_fit();
    }
}

inline void GcHeap::process_object(Object* object) {
    object->marked_ = true;
    object->grey_ = false;
    if (!minor_collection_) object->needs_remark_ = false;
    spend_mark_work();
    shade(object->metatable());
    switch (object->kind()) {
        case ObjectKind::table: process_table(static_cast<TableObject*>(object)); break;
        case ObjectKind::function: {
            const FunctionObject* function = static_cast<FunctionObject*>(object);
            if (function->wrapped_thread) shade(Value(function->wrapped_thread));
            for (const Value& upvalue : function->upvalues) {
                spend_mark_work();
                shade(upvalue);
            }
            for (const auto& cell : function->shared_upvalues) {
                spend_mark_work();
                if (cell) shade(cell->get());
            }
            break;
        }
        case ObjectKind::thread: {
            const auto* thread = static_cast<ThreadObject*>(object);
            if (thread->trace) thread->trace(*thread->coroutine, *this,
                [](GcHeap& heap, const Value& value) {
                    heap.spend_mark_work();
                    heap.shade(value);
                });
            break;
        }
        case ObjectKind::userdata: break;
    }
}

inline void GcHeap::drain_grey(std::size_t limit) {
    std::size_t processed = 0;
    while (!grey_.empty() && processed < limit) {
        Object* object = grey_.back();
        grey_.pop_back();
        if (object->marked_) continue;
        process_object(object);
        ++processed;
    }
}

inline bool GcHeap::process_ephemerons() {
    bool any = false;
    bool changed = true;
    while (changed) {
        changed = false;
        const std::size_t count = ephemerons_.size();
        for (std::size_t i = 0; i < count; ++i) {
            TableObject* table_object = static_cast<TableObject*>(ephemerons_[i]);
            const WeakMode mode = gc_detail::weak_mode_of(table_object);
            if (!mode.keys || mode.values) continue;
            for (const TableEntry& entry : table_object->table.hash_) {
                spend_mark_work();
                if (entry.value.is_nil() || !is_alive(entry.key)) continue;
                if (mark_value(entry.value)) {
                    changed = true;
                    any = true;
                }
            }
        }
        if (!grey_.empty()) {
            if (work_used_ >= limits_.max_mark_work)
                gc_detail::limit_error("mark work budget exceeded");
            drain_grey(limits_.max_mark_work - work_used_);
            changed = true;
            any = true;
        }
    }
    return any;
}

inline void GcHeap::queue_finalizers() {
    // Lua 5.4's set-time rule: only objects whose metatable armed `__gc` when it
    // was installed are candidates, and only unmarked (dead) ones. The queue is
    // drained LIFO later, outside the collection.
    const std::size_t previous = finalizers_.size();
    for (std::size_t i = collection_first_; i < objects_.size(); ++i) {
        Object* object = objects_[i];
        if (object->marked_ || object->finalizer_queued_) continue;
        if (!object->finalizable_) continue;
        if (finalizers_.size() >= limits_.max_finalizers)
            gc_detail::limit_error("finalizer queue full");
        finalizers_.push_back(object);
        object->finalized_ = true;
        object->finalizer_queued_ = true;
    }
    std::sort(finalizers_.begin() + static_cast<std::ptrdiff_t>(previous), finalizers_.end(),
              [](const Object* lhs, const Object* rhs) {
                  return lhs->finalizer_order_ < rhs->finalizer_order_;
              });
    // Choose all of this cycle's finalizers before tracing the graph they can
    // access. Otherwise one candidate could incorrectly keep another alive.
    for (Object* object : finalizers_) shade(Value(object));
}

inline void GcHeap::clear_weak_table(TableObject* table_object, bool values_only) {
    const WeakMode mode = gc_detail::weak_mode_of(table_object);
    Table& table = table_object->table;
    if (mode.values) {
        for (std::size_t i = 0; i < table.array_.size(); ++i) {
            spend_mark_work();
            if (!is_dead(table.array_[i])) continue;
            table.set_array_slot(i, Value());
            ++stats_.weak_entries_cleared;
        }
    }
    const bool clear_keys = mode.keys && !values_only;
    if (!mode.values && !clear_keys) return;
    for (TableEntry& entry : table.hash_) {
        spend_mark_work();
        if (entry.value.is_nil()) continue;
        if (!(clear_keys && is_dead(entry.key)) && !(mode.values && is_dead(entry.value)))
            continue;
        entry.value = Value();
        entry.discard_dead_key_payload();
        --table.count_;
        ++stats_.weak_entries_cleared;
    }
}

inline void GcHeap::clear_all_weak_tables(bool values_only) {
    for (Object* object : ephemerons_)
        clear_weak_table(static_cast<TableObject*>(object), values_only);
}

inline void GcHeap::remark() {
    mark_roots();
    for (Object* object : objects_) {
        if (!object->marked_) continue;
        // A weak table may have become strong through a write to its
        // metatable, so rescan it even if the table itself was not changed.
        if (object->needs_remark_ || object->weak_listed_ ||
            object->kind() == ObjectKind::function || object->kind() == ObjectKind::thread)
            process_object(object);
    }
    drain_grey(std::numeric_limits<std::size_t>::max());
    process_ephemerons();
}

inline void GcHeap::begin_finalizing() {
    phase_ = GcPhase::finalizing;
}

inline void GcHeap::begin_sweeping() {
    // The mutator cannot run between this remark and the start of sweeping.
    // Lua clears weak values before rescuing finalizables, and clears weak
    // keys after: a finalizer can still look itself up as a weak key.
    if (minor_collection_) process_ephemerons();
    else remark();
    clear_all_weak_tables(true);
    queue_finalizers();
    drain_grey(std::numeric_limits<std::size_t>::max());
    process_ephemerons();
    clear_all_weak_tables(false);
    phase_ = GcPhase::sweeping;
    sweep_index_ = collection_first_;
    sweep_end_ = objects_.size();
    sweep_visited_ = 0;
    stats_.sweep_work = 0;
}

inline void GcHeap::expire_weak_slots(const Object* object) noexcept {
    for (Object** slot : weak_slots_)
        if (slot != nullptr && *slot == object) *slot = nullptr;
}

inline bool GcHeap::sweep_objects(std::size_t work) {
    std::size_t done = 0;
    while (sweep_index_ < sweep_end_ && done < work) {
        const std::size_t index = sweep_index_++;
        Object* object = objects_[index];
        ++done;
        if (object == nullptr) continue;
        ++stats_.sweep_work;
        if (object->marked_) continue;
        // Unmarked: destroy it, expire weak handles that name it, and leave a
        // null slot that `object_count()`/`live_objects()` already exclude.
        const std::size_t bytes = object->bytes_;
        expire_weak_slots(object);
        object->heap_ = nullptr;
        gc_detail::destroy_object(object);
        objects_[index] = nullptr;
        bytes_used_ -= bytes;
        --live_objects_;
        ++stats_.objects_freed;
        stats_.bytes_freed += bytes;
    }
    sweep_visited_ += done;
    return sweep_index_ >= sweep_end_;
}

inline void GcHeap::finish_sweep() {
    // The string pool has its own budget and never owns `Value` payloads.
    if (intern_policy_ == StringInternPolicy::collected)
        (void)sweep_interned(limits_.max_mark_work);
    // Compact in allocation order (deterministic) and reset survivor marks.
    std::size_t out = 0;
    std::size_t promoted = 0;
    for (std::size_t i = 0; i < objects_.size(); ++i) {
        Object* object = objects_[i];
        if (object == nullptr) continue;
        object->marked_ = false;
        object->grey_ = false;
        object->weak_listed_ = false;
        // A newly promoted table may refer to a nursery object that is
        // surviving for the first time. Keep it remembered until a major.
        if (!minor_collection_) object->needs_remark_ = false;
        else if (i >= mature_count_ && i < survivor_count_)
            object->needs_remark_ = true;
        if (i < survivor_count_) ++promoted;
        objects_[out++] = object;
    }
    objects_.resize(out);
    sweep_index_ = 0;
    sweep_end_ = 0;
    ++stats_.collections;
    if (minor_collection_) {
        ++stats_.minor_collections;
        mature_count_ = promoted;
    } else {
        mature_count_ = out;
        bytes_at_last_major_ = recount_bytes();
    }
    survivor_count_ = out;
    stats_.mark_work = work_used_;
    bytes_at_last_collection_ = bytes_used_;
    bytes_since_collection_ = 0;
    bytes_at_last_step_ = 0;
    safepoint_cycle_start_ = false;
    work_used_ = 0;
    phase_ = GcPhase::idle;
    minor_collection_ = false;
}

inline void GcHeap::finish_collection() {
    while (collecting()) step(64);
}

inline void GcHeap::collect() {
    if (running_finalizers_) return;
    // An explicit full collection must start from a fresh snapshot, even
    // when an incremental cycle already marked objects that are now dead.
    if (collecting()) finish_collection();
    step(0);
    finish_collection();
    if (host_ != nullptr) run_finalizers(*host_);
}

inline void GcHeap::set_mode(GcMode mode) {
    if (mode_ == mode) return;
    if (mode == GcMode::generational) collect();
    else finish();
    mode_ = mode;
}

inline void GcHeap::generational_step(bool allow_major) {
    if (collecting()) finish_collection();
    const std::size_t current = bytes_used_;
    const bool major = allow_major && current > bytes_at_last_major_ &&
        current - bytes_at_last_major_ > percentage(bytes_at_last_major_, major_multiplier_);
    minor_collection_ = !major;
    step(0);
    finish_collection();
    run_finalizers();
}

inline bool GcHeap::control_step(int kib) {
    if (running_finalizers_) return false;
    if (kib < 0) return false;
    if (kib > 0) {
        const auto max = std::numeric_limits<std::size_t>::max();
        const auto amount = static_cast<std::size_t>(kib);
        account_allocation(amount > max / 1024u ? max : amount * 1024u);
    }
    if (mode_ == GcMode::generational) {
        if (kib > 0 && !collecting() && bytes_since_collection_ < collection_trigger_bytes())
            return false;
        generational_step(kib != 0);
        return false;
    }
    // A basic step buys one interval of credit. Positive hints first pay
    // off the pause (or the previous step's credit); only the excess adds
    // work. Reuse the safepoint checkpoint so real allocations count too.
    const std::size_t interval = step_interval_bytes();
    std::size_t work_bytes = interval;
    if (kib > 0) {
        const std::size_t allocated = bytes_since_collection_ - bytes_at_last_step_;
        const std::size_t threshold = collecting() ? interval : collection_trigger_bytes();
        if (allocated <= threshold) return false;
        const std::size_t debt = allocated - threshold;
        work_bytes += std::min(debt, std::numeric_limits<std::size_t>::max() - interval);
    }
    bytes_at_last_step_ = bytes_since_collection_;
    // Marking and sweeping count objects, while Lua charges bytes. Use the
    // current average allocation size (including payload), not the header.
    const std::size_t unit = live_objects_ == 0 ? sizeof(Object) :
        std::max(sizeof(Object), bytes_used_ / live_objects_);
    const std::size_t minimum = kib == 0 ? std::max(std::size_t{1}, limits_.sweep_batch) : 1;
    const std::size_t budget = std::max(minimum,
        percentage(work_bytes, static_cast<unsigned>(tuning_.stepmul) | 1u) / unit);
    if (step(budget)) {
        if (phase_ == GcPhase::finalizing) step(budget);
        if (phase_ == GcPhase::sweeping) step(budget);
    }
    if (collecting()) return false;
    run_finalizers();
    return true;
}

inline bool GcHeap::step(std::size_t work) try {
    if (running_finalizers_) return false;
    if (phase_ == GcPhase::idle) {
        begin_marking();
        if (work == 0) return true;  // "start only"; later calls make progress
    }
    // A zero budget outside the start case would make no progress at all, so the
    // state machine always advances at least one unit once a cycle is running.
    const std::size_t budget = work == 0 ? 1 : work;
    switch (phase_) {
        case GcPhase::idle:
            return false;
        case GcPhase::marking:
            drain_grey(budget);
            if (grey_.empty()) begin_finalizing();
            break;
        case GcPhase::finalizing:
            begin_sweeping();
            break;
        case GcPhase::sweeping:
            if (sweep_objects(budget)) finish_sweep();
            break;
    }
    return phase_ != GcPhase::idle;
} catch (...) {
    // No objects have been freed before sweep. Discard partial marking so
    // a caller can increase a work limit and retry with a complete root walk.
    if (phase_ == GcPhase::marking || phase_ == GcPhase::finalizing) {
        for (Object* object : objects_) {
            object->grey_ = false;
            object->marked_ = false;
            object->weak_listed_ = false;
        }
        grey_.clear();
        ephemerons_.clear();
        minor_collection_ = false;
        phase_ = GcPhase::idle;
    }
    throw;
}

inline bool GcHeap::finish() {
    if (phase_ == GcPhase::idle) return false;
    finish_collection();
    return true;
}

inline bool GcHeap::safepoint() {
    if (stopped_ || running_finalizers_) return false;
    if (mode_ == GcMode::generational) {
        if (bytes_since_collection_ < collection_trigger_bytes()) return false;
        generational_step(true);
        return true;
    }
    // One safepoint advances an already running cycle by at most
    // `safepoint_work()` units after the configured allocation interval.
    const std::size_t step_bytes = step_interval_bytes();
    const std::size_t since_step = bytes_since_collection_ - bytes_at_last_step_;
    if (phase_ != GcPhase::idle) {
        if (since_step < step_bytes && !safepoint_cycle_start_) return false;
        safepoint_cycle_start_ = false;
        bytes_at_last_step_ = bytes_since_collection_;
        (void)step(safepoint_work());
        if (!collecting()) run_finalizers();
        return true;
    }
    if (bytes_since_collection_ < collection_trigger_bytes()) return false;
    // Start the cycle incrementally: the mutator keeps running and later
    // safepoints (or an explicit `step`/`collect`) finish the work. This is why
    // `stepmul` is a budget rather than a pause length.
    bytes_at_last_step_ = bytes_since_collection_;
    safepoint_cycle_start_ = true;
    (void)step(safepoint_work());
    if (!collecting()) run_finalizers();
    return true;
}

inline void GcHeap::finalize_at_close(MetamethodHost& host) noexcept {
    if (closing_) return;
    closing_ = true;
    running_finalizers_ = true;
    phase_ = GcPhase::idle;
    // Collection will never resume. Reuse its ownership array to snapshot
    // registrations without allocating a second, potentially unbounded queue.
    const auto end = std::partition(objects_.begin(), objects_.end(), [](Object* o) {
        return o && o->finalizable_ && !o->finalizer_queued_;
    });
    const auto count = static_cast<std::size_t>(end - objects_.begin());
    std::sort(objects_.begin(), end, [](Object* a, Object* b) {
        return a->finalizer_order_ > b->finalizer_order_;
    });
    auto invoke = [&](Object* object) {
        object->finalizable_ = false;
        object->finalizer_queued_ = false;
        object->finalized_ = true;
        try {
            const Value fn = object->finalizer();
            if (!fn.is_nil()) {
                ++stats_.finalizers_run;
                host.call_finalizer(fn, Value(object));
            }
        } catch (...) {
            // A host failure cannot interrupt destruction or skip later calls.
        }
    };
    while (!finalizers_.empty()) {
        Object* object = finalizers_.back();
        finalizers_.pop_back();
        invoke(object);
    }
    // Index instead of iterating: a callback can allocate and move the array.
    for (std::size_t i = 0; i < count; ++i) invoke(objects_[i]);
}

inline std::size_t GcHeap::run_finalizers(MetamethodHost& host) {
    if (phase_ != GcPhase::idle || running_finalizers_) return 0;
    running_finalizers_ = true;
    struct ResetFlag {
        bool& flag;
        ~ResetFlag() { flag = false; }
    } reset{running_finalizers_};
    std::size_t count = 0;
    while (!finalizers_.empty()) {
        Object* object = finalizers_.back();
        finalizers_.pop_back();
        object->finalizer_queued_ = false;
        object->finalizable_ = false;
        const Value fn = object->finalizer();
        if (fn.is_nil()) continue;
        ++stats_.finalizers_run;
        ++count;
        host.call_finalizer(fn, Value(object));
    }
    return count;
}

inline void GcHeap::clear_interned() noexcept {
    interned_.clear();
    interned_storage_.clear();
    interned_live_ = 0;
    interned_bytes_ = 0;
    interned_pins_ = 0;
    interned_sweep_cursor_ = 0;
}

inline void GcHeap::set_string_intern_policy(StringInternPolicy policy) {
    if (policy == intern_policy_) return;
    if (policy == StringInternPolicy::disabled) clear_interned();
    intern_policy_ = policy;
    if (policy != StringInternPolicy::collected) interned_sweep_cursor_ = 0;
}

inline const std::string* GcHeap::intern(std::string_view bytes) {
    if (intern_policy_ == StringInternPolicy::disabled) return nullptr;
    const auto found = interned_.find(std::string(bytes));
    if (found != interned_.end()) {
        const InternedEntry& entry = *interned_storage_[found->second];
        return &entry.text;
    }
    if (interned_live_ >= limits_.max_interned) return nullptr;
    if (interned_bytes_ > limits_.max_interned_bytes) return nullptr;
    if (bytes.size() > limits_.max_interned_bytes - interned_bytes_) return nullptr;
    auto entry = std::make_unique<InternedEntry>();
    entry->text.assign(bytes.data(), bytes.size());
    interned_.emplace(entry->text, interned_storage_.size());
    interned_storage_.push_back(std::move(entry));
    ++interned_live_;
    interned_bytes_ += bytes.size();
    return &interned_storage_.back()->text;
}

inline bool GcHeap::pin_interned(const std::string* text) noexcept {
    if (text == nullptr) return false;
    for (const auto& entry : interned_storage_) {
        if (entry == nullptr || &entry->text != text) continue;
        ++entry->pins;
        ++interned_pins_;
        return true;
    }
    return false;
}

inline bool GcHeap::unpin_interned(const std::string* text) noexcept {
    if (text == nullptr) return false;
    for (const auto& entry : interned_storage_) {
        if (entry == nullptr || &entry->text != text) continue;
        if (entry->pins == 0) return false;
        --entry->pins;
        --interned_pins_;
        return true;
    }
    return false;
}

inline std::size_t GcHeap::sweep_interned(std::size_t work) {
    if (intern_policy_ != StringInternPolicy::collected) return 0;
    std::size_t dropped = 0;
    std::size_t visited = 0;
    while (interned_sweep_cursor_ < interned_storage_.size() && visited < work) {
        const std::size_t index = interned_sweep_cursor_++;
        ++visited;
        const auto& entry = interned_storage_[index];
        if (entry == nullptr || entry->pins != 0) continue;
        const std::size_t bytes = entry->text.size();
        interned_.erase(entry->text);
        interned_storage_[index].reset();
        --interned_live_;
        interned_bytes_ -= bytes;
        ++dropped;
        ++stats_.strings_collected;
    }
    if (interned_sweep_cursor_ >= interned_storage_.size()) {
        // Compact once the whole pool has been visited: deterministic order.
        std::size_t out = 0;
        std::vector<std::size_t> remap(interned_storage_.size(), 0);
        for (std::size_t i = 0; i < interned_storage_.size(); ++i) {
            if (!interned_storage_[i]) continue;
            remap[i] = out;
            interned_storage_[out++] = std::move(interned_storage_[i]);
        }
        interned_storage_.resize(out);
        for (auto& pair : interned_) pair.second = remap[pair.second];
        interned_sweep_cursor_ = 0;
    }
    return dropped;
}

// ---------------------------------------------------------------------------
// Rooted slot ranges, weak handles and the automatic table barrier
// ---------------------------------------------------------------------------

inline GcHeap::RootRangeId GcHeap::push_root_range(const Value* first, std::size_t count) {
    for (std::size_t i = 0; i < root_ranges_.size(); ++i) {
        RootRange& range = root_ranges_[i];
        if (range.active) continue;
        range = RootRange{first, count, true};
        ++active_root_ranges_;
        rooted_slots_ += count;
        return i;
    }
    if (root_ranges_.size() >= limits_.max_root_ranges)
        gc_detail::limit_error("root range budget exhausted");
    root_ranges_.push_back(RootRange{first, count, true});
    ++active_root_ranges_;
    rooted_slots_ += count;
    return root_ranges_.size() - 1;
}

inline void GcHeap::set_root_range(RootRangeId id, const Value* first,
                                   std::size_t count) noexcept {
    if (id >= root_ranges_.size() || !root_ranges_[id].active) return;
    rooted_slots_ -= root_ranges_[id].count;
    root_ranges_[id].first = first;
    root_ranges_[id].count = count;
    rooted_slots_ += count;
}

inline bool GcHeap::pop_root_range(RootRangeId id) noexcept {
    if (id >= root_ranges_.size() || !root_ranges_[id].active) return false;
    rooted_slots_ -= root_ranges_[id].count;
    root_ranges_[id] = RootRange{};
    --active_root_ranges_;
    return true;
}

inline bool GcHeap::register_weak_slot(Object** slot) {
    if (slot == nullptr) return false;
    for (Object** registered : weak_slots_)
        if (registered == slot) return true;
    if (weak_slots_.size() >= limits_.max_weak_handles)
        gc_detail::limit_error("weak handle budget exhausted");
    weak_slots_.push_back(slot);
    return true;
}

inline void GcHeap::unregister_weak_slot(Object** slot) noexcept {
    for (std::size_t i = 0; i < weak_slots_.size(); ++i) {
        if (weak_slots_[i] != slot) continue;
        weak_slots_.erase(weak_slots_.begin() + static_cast<std::ptrdiff_t>(i));
        return;
    }
}

inline void GcHeap::table_metatable_hook(void* context, const Value& metatable) noexcept {
    Object* object = static_cast<Object*>(context);
    object->needs_remark_ = true;
    if (object->heap_->closing_ || object->finalizable_ ||
        !object_detail::metatable_arms_finalizer(object->kind(), metatable))
        return;
    object->finalizable_ = true;
    object->finalizer_order_ = object->heap_->next_finalizer_order_++;
}

inline void GcHeap::table_barrier_hook(void* context, const Value&) noexcept {
    // A rescan preserves the distinction between strong and weak edges and
    // keeps the store's barrier allocation-free.
    Object* parent = static_cast<Object*>(context);
    parent->needs_remark_ = true;
}

/// RAII rooted *range*: the integration seam for VM frames, vararg arrays and
/// coroutine stacks. The scope registers one or more contiguous `Value` arrays;
/// nested ranges are released in reverse order on destruction, and `pop()` may
/// release the newest range early. The range never copies the slots, so the
/// installer must keep the memory alive while the scope exists (the VM re-points
/// it with `set()` when a stack vector reallocates).
///
/// ```cpp
/// std::vector<Value> stack = ...;
/// GcRootScope roots(heap, stack.data(), stack.size());
/// stack.push_back(heap.make_table());
/// roots.resize(stack.size());   // new slot is now traced
/// ```
class GcRootScope {
public:
    explicit GcRootScope(GcHeap& heap) noexcept : heap_(&heap) {}
    GcRootScope(GcHeap& heap, const Value* first, std::size_t count) : heap_(&heap) {
        push(first, count);
    }
    GcRootScope(GcHeap& heap, const std::vector<Value>& slots)
        : GcRootScope(heap, slots.data(), slots.size()) {}

    GcRootScope(const GcRootScope&) = delete;
    GcRootScope& operator=(const GcRootScope&) = delete;
    GcRootScope(GcRootScope&& other) noexcept
        : heap_(other.heap_), ranges_(std::move(other.ranges_)) {
        other.heap_ = nullptr;
        other.ranges_.clear();
    }
    GcRootScope& operator=(GcRootScope&& other) noexcept {
        if (this == &other) return *this;
        release_all();
        heap_ = other.heap_;
        ranges_ = std::move(other.ranges_);
        other.heap_ = nullptr;
        other.ranges_.clear();
        return *this;
    }
    ~GcRootScope() { release_all(); }

    /// Register another range (a stack of frames). Returns its id; the scope
    /// also releases it on destruction.
    GcHeap::RootRangeId push(const Value* first, std::size_t count) {
        if (heap_ == nullptr) return GcHeap::RootRangeId(-1);
        const GcHeap::RootRangeId id = heap_->push_root_range(first, count);
        try {
            ranges_.push_back(Range{id, first, count});
        } catch (...) {
            heap_->pop_root_range(id);
            throw;
        }
        return id;
    }
    /// Re-point the most recently pushed range (frame stack reallocated) and
    /// optionally change its length.
    void set(const Value* first, std::size_t count) noexcept {
        if (heap_ == nullptr || ranges_.empty()) return;
        Range& range = ranges_.back();
        range.first = first;
        range.count = count;
        heap_->set_root_range(range.id, first, count);
    }
    /// Re-point the newest range at a vector's slots (the safe form: it picks up
    /// a reallocated buffer). `push`/`set` with a raw pointer require the caller
    /// to re-point after any reallocation.
    void set(const std::vector<Value>& slots) noexcept {
        set(slots.data(), slots.size());
    }
    /// Change the length of the newest range without re-pointing. Only valid
    /// while the underlying buffer has not moved (e.g. reserved capacity).
    void resize(std::size_t count) noexcept {
        if (ranges_.empty()) return;
        set(ranges_.back().first, count);
    }
    /// Release any range by id (out-of-order release is supported).
    bool pop(GcHeap::RootRangeId id) noexcept {
        for (std::size_t i = 0; i < ranges_.size(); ++i) {
            if (ranges_[i].id != id) continue;
            ranges_.erase(ranges_.begin() + static_cast<std::ptrdiff_t>(i));
            return heap_ != nullptr ? heap_->pop_root_range(id) : false;
        }
        return false;
    }
    /// Release the newest range.
    bool pop() noexcept {
        if (heap_ == nullptr || ranges_.empty()) return false;
        const GcHeap::RootRangeId id = ranges_.back().id;
        ranges_.pop_back();
        return heap_->pop_root_range(id);
    }
    std::size_t depth() const noexcept { return ranges_.size(); }
    std::size_t rooted_slots() const noexcept {
        std::size_t n = 0;
        for (const Range& range : ranges_) n += range.count;
        return n;
    }
    GcHeap* heap() const noexcept { return heap_; }

private:
    struct Range {
        GcHeap::RootRangeId id = 0;
        const Value* first = nullptr;
        std::size_t count = 0;
    };
    void release_all() noexcept {
        if (heap_ == nullptr) return;
        for (const Range& range : ranges_) heap_->pop_root_range(range.id);
        ranges_.clear();
    }

    GcHeap* heap_ = nullptr;
    std::vector<Range> ranges_{};
};

/// RAII pin for one interned string. Under `StringInternPolicy::collected` it
/// is the only way to guarantee that the pointer stays valid across a
/// collection. Pins count pool entries, not garbage-collected objects.
class GcStringPin {
public:
    GcStringPin() = default;
    GcStringPin(GcHeap& heap, std::string_view bytes) : heap_(&heap) {
        text_ = heap_->intern(bytes);
        if (text_ != nullptr && !heap_->pin_interned(text_)) text_ = nullptr;
    }
    GcStringPin(const GcStringPin&) = delete;
    GcStringPin& operator=(const GcStringPin&) = delete;
    GcStringPin(GcStringPin&& other) noexcept : heap_(other.heap_), text_(other.text_) {
        other.heap_ = nullptr;
        other.text_ = nullptr;
    }
    GcStringPin& operator=(GcStringPin&& other) noexcept {
        if (this != &other) {
            release();
            heap_ = other.heap_;
            text_ = other.text_;
            other.heap_ = nullptr;
            other.text_ = nullptr;
        }
        return *this;
    }
    ~GcStringPin() { release(); }

    const std::string* get() const noexcept { return text_; }
    const std::string* operator->() const noexcept { return text_; }
    const std::string& operator*() const noexcept { return *text_; }
    explicit operator bool() const noexcept { return text_ != nullptr; }

private:
    void release() noexcept {
        if (heap_ != nullptr && text_ != nullptr) heap_->unpin_interned(text_);
        heap_ = nullptr;
        text_ = nullptr;
    }
    GcHeap* heap_ = nullptr;
    const std::string* text_ = nullptr;
};

/// Weak C++ handle: observes a heap object without keeping it alive and without
/// touching its reference count (there is none). `get()` returns nullptr once
/// the object has been swept or the heap has been destroyed, so a stale handle
/// can never dangle. Handles are registered with the heap (bounded by
/// `GcLimits::max_weak_handles`) and expired during the sweep.
class GcWeakHandle {
public:
    GcWeakHandle() = default;
    explicit GcWeakHandle(GcHeap& heap, const Value& value) { reset(heap, value); }
    GcWeakHandle(const GcWeakHandle&) = delete;
    GcWeakHandle& operator=(const GcWeakHandle&) = delete;
    GcWeakHandle(GcWeakHandle&& other) noexcept
        : heap_(other.heap_), token_(std::move(other.token_)), object_(other.object_) {
        if (live()) heap_->unregister_weak_slot(&other.object_);
        other.heap_ = nullptr;
        other.object_ = nullptr;
        if (live() && object_ != nullptr) heap_->register_weak_slot(&object_);
    }
    GcWeakHandle& operator=(GcWeakHandle&& other) noexcept {
        if (this != &other) {
            detach();
            heap_ = other.heap_;
            token_ = std::move(other.token_);
            object_ = other.object_;
            if (live()) heap_->unregister_weak_slot(&other.object_);
            other.heap_ = nullptr;
            other.object_ = nullptr;
            if (live() && object_ != nullptr) heap_->register_weak_slot(&object_);
        }
        return *this;
    }
    ~GcWeakHandle() { detach(); }

    void reset(GcHeap& heap, const Value& value) {
        detach();
        heap_ = &heap;
        token_ = heap.token();
        object_ = value.as_object();
        if (object_ != nullptr) heap_->register_weak_slot(&object_);
    }
    void reset() noexcept { detach(); }

    Object* get() const noexcept { return live() ? object_ : nullptr; }
    Value value() const noexcept { return Value(get()); }
    bool expired() const noexcept { return get() == nullptr; }
    explicit operator bool() const noexcept { return get() != nullptr; }
    GcHeap* heap() const noexcept { return live() ? heap_ : nullptr; }

private:
    bool live() const noexcept { return token_ != nullptr && token_->alive; }
    void detach() noexcept {
        // Unregister whenever the heap is still alive, even if the slot was
        // already expired (nulled) by a sweep: leaving it registered would keep
        // a pointer to this handle's storage in the heap.
        if (heap_ != nullptr && live()) heap_->unregister_weak_slot(&object_);
        heap_ = nullptr;
        token_.reset();
        object_ = nullptr;
    }

    GcHeap* heap_ = nullptr;
    std::shared_ptr<GcHeapToken> token_{};
    Object* object_ = nullptr;
};

/// Legacy exception type retained for C++ users of the control API.
class GcOptionError : public Error {
public:
    GcOptionError(Span where, std::string message)
        : Error(where, std::move(message), ErrorCategory::runtime) {}
};

namespace gc_detail {

/// Shared implementation of `collectgarbage`. `args` is any span-like range of
/// `Value` (data()/size()/operator[]).
template <class Args>
inline Value gc_control_heap(GcHeap& heap, std::string_view option, const Args& args,
                             Span where) {
    auto integer_argument = [&](std::size_t index) -> int {
        if (index >= args.size() || args[index].is_nil()) return 0;
        const Value& value = args[index];
        std::int64_t number = 0;
        if (!tointeger(value, number)) {
            std::string message = "bad argument #" + std::to_string(index + 2) +
                                  " to 'collectgarbage' (";
            if (!value_tonumber(value).is_none())
                message += "number has no integer representation";
            else
                message += std::string("number expected, got ") + value.type();
            throw Error(where, message + ")");
        }
        return static_cast<int>(number);
    };
    auto gc_param = [](int raw) { return static_cast<std::uint8_t>(raw / 4) * 4; };
    if (heap.running_finalizers()) {
        // Lua still validates the command and its numeric parameters.
        if (option == "incremental" || option == "generational" || option == "step" ||
            option == "setpause" || option == "setstepmul") {
            (void)integer_argument(0);
            if (option == "incremental" || option == "generational") (void)integer_argument(1);
            if (option == "incremental") (void)integer_argument(2);
            return Value();
        }
        if (option == "collect" || option == "count" || option == "isrunning" ||
            option == "stop" || option == "restart")
            return Value();
    }
    if (option == "collect") {
        heap.collect();
        return Value(static_cast<std::int64_t>(0));
    }
    if (option == "step") return Value(heap.control_step(integer_argument(0)));
    if (option == "count") {
        // Lua reports the live heap in KiB. Recount first so table arrays,
        // string payloads stored in tables and upvalue slots are current, and
        // include the optional intern pool (which is heap memory as well).
        const std::size_t bytes = heap.recount_bytes() + heap.interned_bytes();
        return Value(static_cast<double>(bytes) / 1024.0);
    }
    if (option == "isrunning") return Value(heap.running());
    if (option == "stop") {
        heap.set_stopped(true);
        return Value(static_cast<std::int64_t>(0));
    }
    if (option == "restart") {
        heap.set_stopped(false);
        return Value(static_cast<std::int64_t>(0));
    }
    if (option == "setpause")
        return Value(static_cast<std::int64_t>(heap.set_pause(gc_param(integer_argument(0)))));
    if (option == "setstepmul")
        return Value(static_cast<std::int64_t>(heap.set_stepmul(gc_param(integer_argument(0)))));
    const GcMode previous = heap.mode();
    if (option == "incremental") {
        const int pause = integer_argument(0);
        const int stepmul = integer_argument(1);
        const int stepsize = integer_argument(2);
        if (pause != 0) heap.set_pause(gc_param(pause));
        if (stepmul != 0) heap.set_stepmul(gc_param(stepmul));
        if (stepsize != 0) heap.set_stepsize(static_cast<std::uint8_t>(stepsize));
        heap.set_mode(GcMode::incremental);
    } else if (option == "generational") {
        const int minor = integer_argument(0);
        const int major = integer_argument(1);
        heap.set_generational_tuning(minor, major);
        heap.set_mode(GcMode::generational);
    } else {
        throw Error(where, "bad argument #1 to 'collectgarbage' (invalid option '" +
                               std::string(option) + "')");
    }
    return Value(previous == GcMode::incremental ? "incremental" : "generational");
}

}  // namespace gc_detail

/// `collectgarbage(option [, arg])` for an owning state. `StateT` must provide
/// an unqualified `gc_heap_of(state)` returning `GcHeap&` via ADL; `state.hpp`
/// declares it and `vm.hpp` defines it for `State` (the VM owns the heap), so
/// this header stays independent of the State layout. `args` is span-like and
/// holds any extra argument after the option.
template <class StateT, class Args>
inline Value gc_control(StateT& state, std::string_view option, const Args& args,
                        Span where) {
    return gc_detail::gc_control_heap(gc_heap_of(state), option, args, where);
}

// ---------------------------------------------------------------------------
// Frozen free-function seam
// ---------------------------------------------------------------------------

inline void gc_collect(GcHeap& heap) { heap.collect(); }
inline void gc_step(GcHeap& heap, std::size_t work) { (void)heap.step(work); }
inline void gc_register_root(GcHeap& heap, Value* slot) { heap.register_root(slot); }
inline bool gc_unregister_root(GcHeap& heap, Value* slot) { return heap.unregister_root(slot); }
/// Register/pop a contiguous rooted slot range (VM frames, coroutine stacks).
inline GcHeap::RootRangeId gc_register_root_range(GcHeap& heap, const Value* first,
                                                  std::size_t count) {
    return heap.push_root_range(first, count);
}
inline void gc_set_root_range(GcHeap& heap, GcHeap::RootRangeId id, const Value* first,
                              std::size_t count) {
    heap.set_root_range(id, first, count);
}
inline bool gc_unregister_root_range(GcHeap& heap, GcHeap::RootRangeId id) {
    return heap.pop_root_range(id);
}
/// Heap-level `collectgarbage`. The State overload in this header forwards here
/// through the `gc_heap_of(State&)` customization point.
template <class Args>
inline Value gc_control_heap(GcHeap& heap, std::string_view option, const Args& args,
                             Span where = {}) {
    return gc_detail::gc_control_heap(heap, option, args, where);
}
inline void gc_write_barrier(GcHeap& heap, const Value& parent, const Value& child) {
    heap.write_barrier(parent, child);
}
inline bool gc_safepoint(GcHeap& heap) { return heap.safepoint(); }

}  // namespace ccamr
