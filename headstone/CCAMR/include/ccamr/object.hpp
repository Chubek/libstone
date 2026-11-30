#pragma once
/// @file object.hpp
/// @implstring Lua 5.4 heap object model. Every collectable Lua value is an
/// `Object` with a kind tag, a raw metatable, and GC bookkeeping; the concrete
/// subclasses are `TableObject` (embeds Barbara's `Table`), `FunctionObject`
/// (borrowed prototype plus upvalue slots), `UserdataObject` (inline byte
/// storage) and `ThreadObject` (borrowed pointer to a forward-declared
/// coroutine state). Objects are owned by `GcHeap` in gc.hpp; this header has
/// no global state and never frees anything. Metatables are raw values: table
/// objects keep theirs in `Table`, all other kinds in `Object`. Metamethod
/// dispatch, weak-mode reading and finalizer calls are not performed here.
///
/// `Value::type()` reaches the kind through the `object_detail::ObjectPrefix`
/// that is this struct's first member (see value.hpp); object.hpp only has to
/// keep that prefix first and the tag values in sync.
#include "diagnostic.hpp"
#include "table.hpp"
#include "value.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace ccamr {

/// Concrete heap object kinds. The numeric values are an implementation detail
/// but are pinned here for determinism across translation units.
enum class ObjectKind : std::uint8_t {
    table = 0,
    function = 1,
    userdata = 2,
    thread = 3,
};

inline const char* object_kind_name(ObjectKind kind) noexcept {
    switch (kind) {
        case ObjectKind::table: return "table";
        case ObjectKind::function: return "function";
        case ObjectKind::userdata: return "userdata";
        case ObjectKind::thread: return "thread";
    }
    return "userdata";
}

/// Opaque coroutine execution state, owned by the VM/coroutine subsystem
/// (declared again or completed in vm.hpp). The object model only points at it.
struct CoroutineState;

/// Opaque bytecode prototype, owned by the IR/bytecode subsystem. A function
/// object borrows it; the GcHeap never frees it.
struct FunctionPrototype;

class GcHeap;  // defined in gc.hpp; objects keep a non-owning back-pointer

/// Base of every collectable object. GC fields are private and only `GcHeap`
/// may mutate them (friend); the read-only accessors are for diagnostics.
struct Object {
    Object(const Object&) = delete;
    Object& operator=(const Object&) = delete;
    ~Object() = default;  // non-virtual: GcHeap destroys by kind tag

    ObjectKind kind() const noexcept { return static_cast<ObjectKind>(prefix_.kind); }
    const char* kind_name() const noexcept { return object_kind_name(kind()); }

    /// Raw metatable. For a table this forwards to `Table::metatable()`; every
    /// other kind stores it in the base object.
    Value metatable() const noexcept;
    void set_metatable(Value metatable) noexcept;

    /// Raw table view; nullptr for every non-table kind.
    Table* raw_table() noexcept;
    const Table* raw_table() const noexcept;

    /// Owning heap, or nullptr for a provisional object not allocated by a
    /// `GcHeap`. Non-owning: an object never outlives its heap.
    GcHeap* heap() const noexcept { return heap_; }

    /// Read-only GC bookkeeping (mutated only by GcHeap).
    bool marked() const noexcept { return marked_; }
    bool grey() const noexcept { return grey_; }
    bool finalized() const noexcept { return finalized_; }
    /// True once a metatable containing `__gc` was installed (Lua 5.4 set-time
    /// rule). Stays true even if the metatable is later replaced or cleared.
    bool finalizable() const noexcept { return finalizable_; }
    /// The `__gc` function captured when the metatable was installed (nil when
    /// the object was never armed). Lua stores the finalizer in the object at
    /// set time, so removing/replacing `__gc` later does not change this value.
    const Value& finalizer() const noexcept { return finalizer_; }
    std::uint64_t sequence() const noexcept { return sequence_; }
    std::size_t accounted_bytes() const noexcept { return bytes_; }

 protected:
    explicit Object(ObjectKind kind) noexcept {
        prefix_.magic = object_detail::object_prefix_magic;
        prefix_.kind = static_cast<std::uint8_t>(kind);
    }

 private:
    friend class GcHeap;

    /// Must stay the first member: value.hpp reads it through a `void*` cast.
    object_detail::ObjectPrefix prefix_{};

    GcHeap* heap_ = nullptr;       ///< owning heap (non-owning back-pointer)
    Value metatable_{};
    bool marked_ = false;          ///< tri-colour black: children scanned
    bool grey_ = false;            ///< queued on the GC mark stack
    bool weak_listed_ = false;     ///< already on the ephemeron worklist
    bool finalizable_ = false;     ///< `__gc` seen at set_metatable time
    Value finalizer_{};            ///< captured `__gc` function (set-time)
    bool finalized_ = false;       ///< `__gc` already queued (at most once)
    bool finalizer_queued_ = false;///< waiting in the finalizer queue
    std::uint64_t sequence_ = 0;   ///< allocation order, for deterministic sweep
    std::size_t bytes_ = 0;        ///< charged bytes (header + payload)
};

static_assert(std::is_standard_layout_v<Object>,
              "value.hpp reads the kind tag through Object's first member");
static_assert(static_cast<std::uint8_t>(ObjectKind::table) == 0 &&
                  static_cast<std::uint8_t>(ObjectKind::thread) == 3,
              "ObjectKind tags are frozen to the names in value.hpp");

/// Lua table object. The embedded `Table` owns keys, values and its metatable.
struct TableObject final : Object {
    TableObject() noexcept : Object(ObjectKind::table) {}
    explicit TableObject(TableLimits limits) : Object(ObjectKind::table), table(limits) {}

    Table table{};
    std::size_t memory_bytes() const noexcept { return sizeof(*this) + table.memory_bytes(); }
};

/// Lua closure object. `prototype` is borrowed from the loaded chunk; upvalue
/// slots are owned values (shared upvalue cells arrive with the VM).
struct FunctionObject final : Object {
    FunctionObject() noexcept : Object(ObjectKind::function) {}

    const FunctionPrototype* prototype = nullptr;
    std::vector<Value> upvalues{};
    std::size_t memory_bytes() const noexcept {
        std::size_t n = sizeof(*this) + upvalues.capacity() * sizeof(Value);
        for (const Value& v : upvalues) n += table_detail::value_bytes(v);
        return n;
    }
};

/// Lua userdata object with inline byte storage. `storage` comes from the
/// standard allocator, so it is aligned for `std::max_align_t`; over-aligned
/// payloads are not supported (documented limitation).
struct UserdataObject final : Object {
    /// Optional host cleanup hook, called by the destructor with `data()`.
    /// It exists so an inline payload that owns an OS resource (for example the
    /// `io` file handle) is still released when a heap is torn down without a
    /// collection, which would otherwise skip `__gc`. It must not throw and
    /// must tolerate being called after an explicit close.
    using CleanupFn = void (*)(void*);

    UserdataObject() noexcept : Object(ObjectKind::userdata) {}
    explicit UserdataObject(std::size_t size) : Object(ObjectKind::userdata), storage(size) {}
    ~UserdataObject() {
        if (cleanup != nullptr && !storage.empty()) cleanup(storage.data());
    }

    std::vector<std::byte> storage{};
    const char* userdata_kind = nullptr;  ///< optional host tag, not owned
    CleanupFn cleanup = nullptr;          ///< optional destructor hook (not owned)

    std::size_t size() const noexcept { return storage.size(); }
    void* data() noexcept { return storage.empty() ? nullptr : storage.data(); }
    const void* data() const noexcept { return storage.empty() ? nullptr : storage.data(); }

    template <class T>
    T* as() noexcept {
        return sizeof(T) <= storage.size() ? reinterpret_cast<T*>(storage.data()) : nullptr;
    }
    template <class T>
    const T* as() const noexcept {
        return sizeof(T) <= storage.size() ? reinterpret_cast<const T*>(storage.data()) : nullptr;
    }

    std::size_t memory_bytes() const noexcept { return sizeof(*this) + storage.capacity(); }
};

/// Lua thread object. The coroutine state is borrowed and must outlive the
/// object; the GcHeap does not own or delete it.
struct ThreadObject final : Object {
    ThreadObject() noexcept : Object(ObjectKind::thread) {}
    explicit ThreadObject(CoroutineState* state) noexcept
        : Object(ObjectKind::thread), coroutine(state) {}

    CoroutineState* coroutine = nullptr;
    bool started = false;
    bool dead = false;

    std::size_t memory_bytes() const noexcept { return sizeof(*this); }
};

// ---------------------------------------------------------------------------
// Kind dispatch and Value views
// ---------------------------------------------------------------------------

inline Table* Object::raw_table() noexcept {
    return kind() == ObjectKind::table ? &static_cast<TableObject*>(this)->table : nullptr;
}
inline const Table* Object::raw_table() const noexcept {
    return kind() == ObjectKind::table ? &static_cast<const TableObject*>(this)->table : nullptr;
}
inline Value Object::metatable() const noexcept {
    if (kind() == ObjectKind::table) return static_cast<const TableObject*>(this)->table.metatable();
    return metatable_;
}
namespace object_detail {

/// Lua 5.4's `__gc` *set-time* rule: an object is marked for finalization when
/// a metatable containing a non-nil `__gc` field is installed, not when the
/// collector later reads the current metatable. Only tables and full userdata
/// are ever marked (Lua finalizes exactly those kinds). This helper lives here
/// so `set_metatable` can arm the flag without including gc.hpp. It performs no
/// allocation (`Table::raw_get(std::string_view)`), so it is `noexcept`-safe.
inline bool finalizes_kind(ObjectKind kind) noexcept {
    return kind == ObjectKind::table || kind == ObjectKind::userdata;
}

/// The raw `__gc` function of a metatable, or nil. Allocation-free.
inline Value metatable_gc_function(const Value& metatable) noexcept {
    const Object* object = metatable.as_object();
    if (object == nullptr || object->kind() != ObjectKind::table) return Value();
    return static_cast<const TableObject*>(object)->table.raw_get(std::string_view("__gc"));
}

inline bool metatable_arms_finalizer(ObjectKind kind, const Value& metatable) noexcept {
    if (!finalizes_kind(kind)) return false;
    return !metatable_gc_function(metatable).is_nil();
}

}  // namespace object_detail

inline void Object::set_metatable(Value metatable) noexcept {
    // The set-time rule is evaluated *before* installing: the flag and the
    // captured finalizer are sticky, so clearing `__gc` afterwards neither arms
    // nor disarms finalization (Lua stores the finalizer in the object).
    if (!finalizable_ && object_detail::finalizes_kind(kind())) {
        Value gc = object_detail::metatable_gc_function(metatable);
        if (!gc.is_nil()) {
            finalizable_ = true;
            finalizer_ = std::move(gc);
        }
    }
    if (kind() == ObjectKind::table) {
        static_cast<TableObject*>(this)->table.set_metatable(std::move(metatable));
    } else {
        metatable_ = std::move(metatable);
    }
}

/// Lua type name of a value that may or may not be an object.
inline Value object_value(Object* object) noexcept { return Value(object); }

inline bool is_table(const Value& value) noexcept {
    return value.as_object() != nullptr && value.as_object()->kind() == ObjectKind::table;
}
inline bool is_function(const Value& value) noexcept {
    return value.as_object() != nullptr && value.as_object()->kind() == ObjectKind::function;
}
inline bool is_userdata(const Value& value) noexcept {
    return value.as_object() != nullptr && value.as_object()->kind() == ObjectKind::userdata;
}
inline bool is_thread(const Value& value) noexcept {
    return value.as_object() != nullptr && value.as_object()->kind() == ObjectKind::thread;
}

inline TableObject* as_table_object(const Value& value) noexcept {
    return is_table(value) ? static_cast<TableObject*>(value.as_object()) : nullptr;
}
inline FunctionObject* as_function_object(const Value& value) noexcept {
    return is_function(value) ? static_cast<FunctionObject*>(value.as_object()) : nullptr;
}
inline UserdataObject* as_userdata_object(const Value& value) noexcept {
    return is_userdata(value) ? static_cast<UserdataObject*>(value.as_object()) : nullptr;
}
inline ThreadObject* as_thread_object(const Value& value) noexcept {
    return is_thread(value) ? static_cast<ThreadObject*>(value.as_object()) : nullptr;
}

/// Raw `Table*` view, matching `MetamethodHost::as_table`.
inline Table* table_of(const Value& value) noexcept {
    TableObject* object = as_table_object(value);
    return object == nullptr ? nullptr : &object->table;
}

}  // namespace ccamr
