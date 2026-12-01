# CCAMR object model and collector (`object.hpp`, `gc.hpp`, `table.hpp`)

CCAMR uses a single-threaded collector with incremental mark/sweep and
generational collection. Lua strings are `Value` payloads; the optional
intern pool is a separate host facility. Tests include `tests/gc_test.cpp`
and the GC cases in the Lua differential corpus. They do not establish full
Lua 5.4 GC parity.

```sh
g++ -std=c++17 -Iinclude -Wall -Wextra -Wpedantic -Werror \
    tests/gc_test.cpp -o /tmp/gc_test && /tmp/gc_test
g++ -std=c++17 -Iinclude -Wall -Wextra -Wpedantic -Werror \
    -fsanitize=address,undefined -g tests/gc_test.cpp -o /tmp/gc_test_asan \
    && ASAN_OPTIONS=detect_leaks=1 /tmp/gc_test_asan
```

## Invariants

1. **One heap owns every object.** Objects are created only by `GcHeap`
   (`make_table/make_function/make_userdata/make_thread` or the `allocate_*`
   forms), which charges bytes, assigns an allocation sequence, links the
   object's non-owning heap back-pointer and installs the table hooks. A heap is
   not copyable or movable, so root slot addresses stay stable.
2. Registered roots, active root ranges and pending finalizers keep objects
   reachable. A minor collection additionally retains the old generation.
3. **No collection runs while the host is inside an allocation.** Allocation is
   atomic with respect to marking; a collection is only started by
   `collect`/`step`/`safepoint`.
4. **Objects allocated during a collection are black** ("allocate-black"): they
   survive the running cycle and their children are revisited before sweep.
   This is what makes an *incremental sweep* safe for a mutator that keeps
   allocating.
5. Finalizers resolve the current `__gc`. Re-registering an object after
   finalization requires installing a metatable that contains `__gc` again.
6. **`object_count()` is exact live count**, including mid-sweep: dead objects
   are unlinked from the heap as they are destroyed, so the count never counts
   garbage and never resurrects a value.
7. **Every walk is bounded** by `GcLimits`; exceeding a bound raises
   `ccamr::Error` with `ErrorCategory::limit` and leaves the heap consistent.

## Objects (`object.hpp`)

* kind tag (`ObjectKind::table`, `function`, `userdata`, `thread`);
* raw metatable `Value` (table objects keep it in their `Table`, other kinds in
  `Object`; `Object::metatable()` / `set_metatable()` unify both);
* GC bookkeeping: `marked_`, `grey_`, `weak_listed_`, `finalizable_`,
  `finalized_`, `finalizer_queued_`, allocation
  `sequence_`, charged `bytes_`, and the `heap_` back-pointer;
* Lua's `__gc` **set-time rule**: `Object::set_metatable` and the heap-installed
  `Table::set_metatable` hook register objects whose new metatables contain
  `__gc`. Adding `__gc` to an already-installed metatable does not register it.
  Removing `__gc` leaves it registered, but there is no callback if the field is
  nil at finalization. Only tables and full userdata are registered.

The first member is `object_detail::ObjectPrefix` from `value.hpp`, so
`Value::type()` names a real heap object without including `object.hpp`.
`Object` is standard-layout and has no virtual destructor: `GcHeap` destroys
objects through the kind tag. Free helpers: `is_table/is_function/is_userdata/
is_thread`, `as_*_object`, `table_of`, `object_value`, `Object::raw_table()`.
`MetamethodHost::as_table` should return `table_of(value)`.

`TableObject` embeds `Table`; `FunctionObject` traces its upvalues, including
the shared cells used by VM closures;
`UserdataObject` owns inline byte storage (standard alignment only);
`ThreadObject` borrows a `CoroutineState*` that the collector does **not** trace.

## Root and barrier contract

Frozen seam (existing names are unchanged):

```cpp
void gc_collect(GcHeap&);
void gc_step(GcHeap&, std::size_t work);
void gc_register_root(GcHeap&, Value* slot);
bool gc_unregister_root(GcHeap&, Value* slot);
void gc_write_barrier(GcHeap&, const Value& parent, const Value& child);
bool gc_safepoint(GcHeap&);
class GcRoot;                      // RAII one-slot root
```

Additive root/tracing API (announced to the state/VM and host-library owners):

```cpp
// Contiguous slot ranges: the intended way to root VM frames, register files,
// vararg arrays and coroutine stacks.
GcHeap::RootRangeId GcHeap::push_root_range(const Value* first, std::size_t count);
void  GcHeap::set_root_range(RootRangeId, const Value* first, std::size_t count);
bool  GcHeap::pop_root_range(RootRangeId);       // out-of-order release allowed
GcHeap::RootRangeId gc_register_root_range(GcHeap&, const Value*, std::size_t);
void  gc_set_root_range(GcHeap&, GcHeap::RootRangeId, const Value*, std::size_t);
bool  gc_unregister_root_range(GcHeap&, GcHeap::RootRangeId);

class GcRootScope {     // RAII stack of ranges; move-only
    GcRootScope(GcHeap&);
    GcRootScope(GcHeap&, const Value*, std::size_t);
    GcRootScope(GcHeap&, const std::vector<Value>&);
    RootRangeId push(const Value*, std::size_t);
    void set(const Value*, std::size_t);  void set(const std::vector<Value>&);
    void resize(std::size_t);             // only if the buffer did not move
    bool pop();  bool pop(RootRangeId);
    std::size_t depth() const;  std::size_t rooted_slots() const;
};
```

Ranges store a pointer, not a copy: after a `std::vector` reallocation the host
must call `set(...)` again. The range budget is `GcLimits::max_root_ranges`; ids
are reused, so a long-lived VM does not grow the registry.

Barrier contract:

* **Table stores are barriered automatically.** Each heap-owned table gets a
  `TableBarrier` hook installed by `GcHeap`; `Table::raw_set` (and therefore the
  metamethod-aware `metamethod_set`, `table_insert`, `table_remove`,
  `table_move`, `table.sort`, setlist and array extension) records that the
  table needs retracing. This preserves the distinction between strong and
  weak edges. A standalone
  `Table` has an inactive hook, so `table.hpp` stays usable without a heap.
* Table copies and moves deliberately drop the hook (a copy is not the heap
  object's storage and must not shade on behalf of the original parent). Only
  `GcHeap` installs it.
* Root ranges, marked closures and changed tables are revisited before an
  incremental sweep. `gc_write_barrier` remains available for explicitly
  tracing a strong edge from a marked object during propagation.

A `Value` held anywhere that is not one of the root forms above (a local, a
`std::vector<Value>` that was never registered, a map node) **is not a root** and
may dangle after a collection. The collector cannot zero such copies.

## Weak handles (C++ anchors)

```cpp
class GcWeakHandle {            // move-only, refcount-free
    GcWeakHandle(GcHeap&, const Value&);
    void reset(GcHeap&, const Value&);  void reset();
    Object* get() const;  Value value() const;  bool expired() const;
    GcHeap* heap() const;
};
```

A handle observes an object without keeping it alive and without touching any
reference count (objects have none). When the object is swept the heap nulls the
handle's slot, so `get()` returns `nullptr` instead of a dangling pointer. A
handle that outlives its heap also reports `expired()`: heaps carry a liveness
token (`GcHeapToken`) that is *not* an object reference count. Handles are
registered with the heap and bounded by `GcLimits::max_weak_handles`. Weak
handles do not keep objects alive and are not Lua weak tables.

## Phases and the incremental state machine

`GcPhase { idle, marking, finalizing, sweeping }`.

* `step(work)` limits propagation or sweep to `work` objects per call;
  finalizer preparation and weak clearing run together before sweep.
  `step(0)` starts a cycle if idle or advances an existing cycle by a minimum
  step. `collect()` starts a fresh full collection and drains its finalizers.
* Incremental mode uses allocation pressure and `GcLimits::allocation_threshold`
  to start work at safepoints. `pause` scales the start threshold, `stepmul`
  scales the work budget and `stepsize` sets the allocation interval as a
  base-2 exponent in bytes (default `13`, or 8 KiB).
* Generational mode sweeps young objects in minor collections. Survivors are
  promoted after two minors; a full collection promotes all survivors. The
  collector revisits remembered tables, tables with metatables and mutable
  non-table objects during minor collection. The minor multiplier scales the
  allocation threshold; the major multiplier scales retained growth since the
  last major before requesting another full collection.
* A newly constructed C++ `GcHeap` starts in incremental mode. The Lua VM
  starts in generational mode, as the Lua 5.4.9 standalone interpreter does.
  Stopping the collector suspends safepoints in either mode.

## Algorithm

1. **Begin**: reset `marked_`/`grey_`/`weak_listed_` on every object, clear the
   grey stack and ephemeron list, shade every registered root slot, every active
   root range slot and every pending finalizer object.
2. **Mark**: pop a grey object, mark it black, shade its metatable. A table is
   traced by `__mode` (`k`/`v`/`kv`): strong side shaded, weak side not; `"k"`
   values are ephemeron-conditioned. Functions shade their upvalue slots.
   Coroutine wrappers shade their thread. VM threads trace the entry function,
   suspended frames, protected calls and saved error; active frames use root ranges.
3. **Ephemeron fixpoint** (Lua 5.4 weak-key rule): repeatedly, for every marked
   `"k"` table, mark the value of each entry whose key is alive (primitives
   always; objects when black *or* grey), drain the grey set, repeat until a pass
   marks nothing new. Handles chains where one ephemeron's value is another's
   key.
4. **Finalizers and weak clearing**: clear dead weak values before selecting
   finalizers. Select every dead registered object in the collected generation
   before tracing their graphs, then clear dead weak keys and any remaining
   dead weak values. Thus a finalizer can still find its object as a weak key,
   while references to it as a weak value have already been cleared.
6. **Sweep** (incremental): destroy every unmarked object through its kind tag,
   expire weak handles that name it, and count freed objects/bytes.
   `stats().sweep_work` is the number of objects the last sweep visited.
7. **String pool sweep** (only under `StringInternPolicy::collected`): drop
   unpinned interned entries, bounded by the intern budget.
8. **Finalizer calls** use the current `__gc`, in reverse order of
   registration. A finalizer may resurrect its object through a root. Lua VM
   finalizer errors are contained; an embedding `MetamethodHost` can supply
   its own error policy.

## `collectgarbage` / `gc_control`

```cpp
template <class StateT, class Args>
Value gc_control(StateT& state, std::string_view option, const Args& args, Span where);
template <class Args>
Value gc_control_heap(GcHeap& heap, std::string_view option, const Args& args, Span where = {});
```

`Args` is any span-like range (`data()/size()/operator[]`), including the C++17
`std::span` shim from `state.hpp` and `std::vector<Value>`/`std::array<Value,N>`.
The `State` overload reaches the heap through the **ADL customization point**
`GcHeap& gc_heap_of(State&)` that `state.hpp` must define; `gc.hpp` never
includes `state.hpp`, so the header cycle stays one-way.

| option | result |
| --- | --- |
| `"collect"` | full collection, returns integer `0` |
| `"step" [, kib]` | request a step; reports an incremental cycle boundary |
| `"count"` | estimated CCAMR heap usage in KiB as a float |
| `"isrunning"` | `true` unless stopped |
| `"stop"` / `"restart"` | suspend/resume *automatic* collection, returns `0` |
| `"incremental" [, pause, stepmul, stepsize]` | switch mode and return the previous mode name |
| `"generational" [, minormul, majormul]` | switch mode and return the previous mode name |
| `"setpause"` / `"setstepmul"` `[, value]` | set a tuning parameter and return its previous value |
| anything else | `ccamr::Error` "invalid option '<x>'" |

Zero, nil and omitted mode parameters leave the corresponding setting intact.
`stop`/`restart` only affect `safepoint()`; explicit `collect` and `step` still
work. Lua calls to `collectgarbage` inside a finalizer return nil.

## Strings and the optional intern pool

A Lua string in CCAMR is `Value`'s own `std::string`: it is copied with the
value, has no object identity and is never traced. Consequently there is no
string collection in the Lua sense.

The heap offers an *optional* intern pool with an explicit policy:

```cpp
enum class StringInternPolicy { disabled, retained, collected };
void GcHeap::set_string_intern_policy(StringInternPolicy);
const std::string* GcHeap::intern(std::string_view);   // nullptr when disabled/full
bool GcHeap::pin_interned(const std::string*);
bool GcHeap::unpin_interned(const std::string*);
class GcStringPin;   // RAII pin: GcStringPin(heap, "name")
```

* `disabled` — `intern` returns `nullptr`, the pool is empty.
* `retained` (default) — identical bytes return one stable pointer for the heap's
  lifetime; nothing is collected.
* `collected` — the pool is swept in bounded steps during each collection. An
  unpinned entry may be freed and its pointer invalidated; a `GcStringPin` (pins
  are counts on pool entries, never on objects) guarantees the pointer and the
  bytes survive. Only enable this when no host retains a raw pointer without a
  pin.

Clearing the pool (policy change or heap destruction) invalidates every pointer
`intern` returned.

## Limits and accounting

`GcLimits` (independent of the frozen `diagnostic.hpp` `Limits`): `max_objects`,
`max_bytes`, `max_mark_work`, `max_finalizers`, `max_interned`,
`max_interned_bytes`, `allocation_threshold`, `max_root_ranges`,
`max_weak_handles`, `sweep_batch`. Allocation checks the object and byte budget
*before* publishing the object and raises `ErrorCategory::limit`, leaking and
publishing nothing. Mark/weak/ephemeron work is counted in values inspected and
objects scanned; `max_mark_work` bounds one collection. Weak clearing and
finalizer resurrection are bounded too; if the budget is exhausted the sweep is
aborted (objects stay allocated until the next successful collection) and a limit
error is raised, so a sweep never frees a child of a queued finalizer.
`bytes_used()` is the collector's charged allocation counter. Because a table
can grow and gain string payloads after it was allocated, `recount_bytes()`
recomputes the exact current total from every live object's `memory_bytes()`:
object headers, table array slots, hash slots, string payloads nested in tables
or upvalue vectors, upvalue slots and userdata storage. It is allocation-free,
deterministic and updates `bytes_used()`. `collectgarbage("count")` calls it and
then adds `interned_bytes()`, so the returned KiB figure is
`(live object memory + optional intern pool) / 1024` and is exactly consistent
with the heap counters. `tests/gc_test.cpp::test_exact_memory_accounting()`
forces a known table growth, a known userdata allocation and an intern-pool
allocation, and checks the 1/1024 KiB conversion exactly.

Note the distinction: `bytes_used()` is an allocation-time charge used to
enforce `max_bytes` on `allocate_*`; `recount_bytes()` is the exact live size
for reporting. `memory_bytes()` uses container `capacity()`, so the figure is a
retained-capacity estimate rather than the C++ allocator's exact bookkeeping.

## Determinism

Allocation order, sweep order (allocation order), ephemeron worklist order, weak
clearing order, string-pool sweep order and finalizer drain order are fixed by
the implementation, so identical scripts produce identical `GcStats` and
finalizer order.

## Divergences from Lua's heap (known, deliberate)

* Collector accounting and scheduling use CCAMR object sizes, thresholds and
  work units. Timing, precise `step` counts and Lua's internal ages, colours,
  allocation-debt policy and adaptive generational fallback are not matched.
* **Strings are not heap objects.** Lua's interning, string identity and string
  finalization do not exist; the optional pool above is a host facility, not Lua
  string storage.
* **Only registered roots/ranges are traced.** Unregistered `Value` copies are
  not invalidated and can dangle; there is no way to fix them up.
* `__mode` is read from the table's own raw metatable. Only collectable
  objects can disappear from a weak slot; strings, numbers and booleans are
  retained, as in Lua.
* VM teardown runs pending finalizers, then all remaining registrations in
  reverse registration order, including reachable objects. Registrations made
  during teardown are ignored. One-shot execution closes its VM before
  returning; retained execution closes it when the owning handle is released.
  Finalizer failures do not yet emit Lua warnings.
* **No incremental weak-clearing** and no concurrent mutator; the mutator and the
  collector never run at the same time.
* A `GcWeakHandle` observes collection without a notification callback.
* **Heap layout is not stable ABI.** `Object`'s private layout, sequence numbers
  and `GcStats` are implementation details; only the documented accessors are
  supported.

The VM registers frame slots, varargs and open results as root ranges.
Compiler-generated safepoints clear temporaries outside the live register
prefix so discarded values do not keep weak entries alive. Keep an owning
root when caching an object across a safepoint; use `GcWeakHandle` to observe
it without keeping it alive.
