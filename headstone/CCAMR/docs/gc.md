# CCAMR object model and collector (`object.hpp`, `gc.hpp`, `table.hpp`)

Status: **reference-quality, single-threaded incremental mark/sweep collector for
the CCAMR object model.** It is not a claims-complete Lua 5.4 GC: one heap per
state, no generational/concurrent mode, Lua strings are `Value` payloads (only an
optional intern pool is collected), and unregistered C++ copies of `Value` are
not invalidated. Everything below is tested by `tests/gc_test.cpp`; nothing here
is a VMWeave or native-backend claim.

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
2. **Reachability is exactly: registered root slots + active root ranges +
   pending finalizers + automatic table barriers.** Anything else is garbage.
3. **No collection runs while the host is inside an allocation.** Allocation is
   atomic with respect to marking; a collection is only started by
   `collect`/`step`/`safepoint`.
4. **Objects allocated during a collection are black** ("allocate-black"): they
   survive the running cycle and their later children are shaded by the barrier.
   This is what makes an *incremental sweep* safe for a mutator that keeps
   allocating.
5. **Finalizers run at most once** per object, from the function value captured
   when the arming metatable was installed.
6. **`object_count()` is exact live count**, including mid-sweep: dead objects
   are unlinked from the heap as they are destroyed, so the count never counts
   garbage and never resurrects a value.
7. **Every walk is bounded** by `GcLimits`; exceeding a bound raises
   `ccamr::Error` with `ErrorCategory::limit` and leaves the heap consistent.

## Objects (`object.hpp`)

* kind tag (`ObjectKind::table`, `function`, `userdata`, `thread`);
* raw metatable `Value` (table objects keep it in their `Table`, other kinds in
  `Object`; `Object::metatable()` / `set_metatable()` unify both);
* GC bookkeeping: `marked_`, `grey_`, `weak_listed_`, sticky `finalizable_`,
  captured `finalizer_`, `finalized_`, `finalizer_queued_`, allocation
  `sequence_`, charged `bytes_`, and the `heap_` back-pointer;
* Lua's `__gc` **set-time rule**: `Object::set_metatable` and the heap-installed
  `Table::set_metatable` hook capture a non-nil `__gc` and set `finalizable_`
  permanently. Adding `__gc` to an already-installed metatable does *not* arm
  finalization; removing/replacing it afterwards does *not* disarm it. Only
  tables and full userdata are ever armed (Lua finalizes exactly those kinds).

The first member is `object_detail::ObjectPrefix` from `value.hpp`, so
`Value::type()` names a real heap object without including `object.hpp`.
`Object` is standard-layout and has no virtual destructor: `GcHeap` destroys
objects through the kind tag. Free helpers: `is_table/is_function/is_userdata/
is_thread`, `as_*_object`, `table_of`, `object_value`, `Object::raw_table()`.
`MetamethodHost::as_table` should return `table_of(value)`.

`TableObject` embeds Barbara's `Table`; `FunctionObject` owns
`std::vector<Value> upvalues` and borrows a `const FunctionPrototype*`;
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
  `table_move`, `table.sort`, setlist and array extension) shades a non-nil
  child before publishing it. A mutator cannot forget it, and a standalone
  `Table` has an inactive hook, so `table.hpp` stays usable without a heap.
* Table copies and moves deliberately drop the hook (a copy is not the heap
  object's storage and must not shade on behalf of the original parent). Only
  `GcHeap` installs it.
* Stores that do **not** go through a `Table` still need an explicit
  `gc_write_barrier(heap, parent, child)`: upvalue slot writes
  (`FunctionObject::upvalues`), registry/global slot writes and any host-owned
  table-like structure.
* The barrier is a conservative forward barrier: it is a no-op unless a
  collection is running and the parent is already black; it shades children of
  weak tables too, so a weak entry may survive one extra cycle. It can never
  lose an object.
* There is no back/old-to-young barrier because there is no generational heap.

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

* `step(work)` starts a fresh cycle from `idle` and then spends at most `work`
  grey-object scans / swept objects per call; `work == 0` on the very first call
  only starts the cycle (later calls always advance at least one unit).
* `marking` traces the graph. `finalizing` queues finalizers, then drains their
  resurrection graphs and settles the ephemeron fixpoint. `sweeping` destroys
  unmarked objects and hands out the freed slots; when the sweep reaches the end
  of the recorded object range the cycle completes (`collect`/`finish` loop
  until `idle`).
* Objects allocated mid-cycle are black and appended after the sweep cursor, so
  they neither get destroyed nor delay completion.
* `collect()` = `finish_collection()` from the current phase, then
  `run_finalizers()` when a `MetamethodHost` is attached.
* `safepoint()` continues a running cycle (`step(32)`) or starts a full
  collection when `bytes_since_collection >= allocation_threshold`; it does
  nothing while the collector is stopped.

**Automatic policy: `pause`, `stepmul`, `stepsize`.** The collector has one
mode — tri-colour mark/sweep advanced by an explicit work budget — but the
*automatic* trigger and per-safepoint budget are the three Lua 5.4 tuning
parameters (`GcTuning`, `GcHeap::tuning()`/`set_tuning()`):

* `pause` (default 200 %) — `safepoint()` starts a new cycle when allocation
  since the last completed cycle reaches `pause` % of the live bytes recorded at
  that completion. The threshold is never below `GcLimits::allocation_threshold`
  nor below `stepsize` KiB; `GcHeap::collection_trigger_bytes()` is the exact,
  allocation-free function of that state.
* `stepmul` (default 200 %) — one safepoint pays for `stepmul` % of one work
  unit (one grey scan or one swept object) per KiB allocated since the last
  cycle started, at least one unit (`GcHeap::safepoint_work()`). `stepmul == 0`
  still advances one unit per safepoint, so progress is guaranteed but bounded.
* `stepsize` (default 13 KiB) — the minimum allocation between two automatic
  steps of an already running cycle. The first safepoint that starts a cycle
  always advances, so a cycle cannot start and then stall on zero allocation.

`safepoint()` therefore *starts an incremental cycle* when the trigger is
reached; it no longer performs a stop-the-world `collect()`. Explicit
`collect`/`step` and `stop`/`restart` behave exactly as before: `stop` suspends
only the automatic policy. During `marking`, `step(work)` pops and scans at most
`work` grey objects; during `sweeping`, it visits at most `work` object slots,
so `stats().sweep_work` advances by at most `work` per call and at most `work`
additional objects become black. `tests/gc_test.cpp::test_gc_tuning()` asserts
the exact trigger formula, the per-safepoint budget, that one safepoint starts
but does not finish a 64-object cycle under `stepmul == 0`, that the cycle still
finishes after a bounded number of calls, and that `stop` suspends it;
`test_bounded_incremental_steps()` asserts the per-step scan/sweep bounds.

**What is still refused.** There is **no generational mode, no minor/major
split, no concurrent mutator and no back/old-to-young barrier**. `generational`,
`setminormul`, `setmajormul`, `setmajorinc` and `setminormajor` raise
`GcOptionError` with a precise message. `collectgarbage('incremental')` *without*
tuning arguments asks Lua to switch collection modes; since this collector has
exactly one mode, that request is refused with a precise message rather than
pretending the mode changed. The tuning form
`collectgarbage('incremental', pause, stepmul, stepsize)` (zero = leave alone),
plus the `setpause`, `setstepmul` and CCAMR-only `stepsize` options, are
implemented; they return the previous value of the corresponding knob (for
`incremental` the previous `pause`), which `docs/gc.md` documents as the CCAMR
convention because Lua leaves the `incremental` return value
implementation-defined.

## Algorithm

1. **Begin**: reset `marked_`/`grey_`/`weak_listed_` on every object, clear the
   grey stack and ephemeron list, shade every registered root slot, every active
   root range slot and every pending finalizer object.
2. **Mark**: pop a grey object, mark it black, shade its metatable. A table is
   traced by `__mode` (`k`/`v`/`kv`): strong side shaded, weak side not; `"k"`
   values are ephemeron-conditioned. Functions shade their upvalue slots.
   Userdata/threads shade only their metatable (coroutine stacks are the VM's
   job — register them as ranges).
3. **Ephemeron fixpoint** (Lua 5.4 weak-key rule): repeatedly, for every marked
   `"k"` table, mark the value of each entry whose key is alive (primitives
   always; objects when black *or* grey), drain the grey set, repeat until a pass
   marks nothing new. Handles chains where one ephemeron's value is another's
   key.
4. **Finalizers**: for each unmarked, not-yet-finalized object with the sticky
   `finalizable_` flag, enqueue it (bounded by `max_finalizers`) and mark it plus
   its graph (resurrection). The graph is settled immediately, so an object
   reachable only from a queued finalizer is deferred by one cycle.
5. **Weak clearing**: for every marked `__mode` table remove an entry when `k`
   and its key is dead, or `v` and its value is dead (`kv`: either). Dead means a
   collectable object that is neither black nor grey.
6. **Sweep** (incremental): destroy every unmarked object through its kind tag,
   expire weak handles that name it, and count freed objects/bytes.
   `stats().sweep_work` is the number of objects the last sweep visited.
7. **String pool sweep** (only under `StringInternPolicy::collected`): drop
   unpinned interned entries, bounded by the intern budget.
8. **Finalizer calls** happen outside the collection. `__gc` is the function
   captured at metatable-set time, called at most once, drained LIFO (reverse
   enqueue order — deterministic, unlike Lua). A finalizer may resurrect its
   object through a root; it then survives and is never finalized again. If a
   `__gc` throws, that call is consumed and the remaining queue stays pending.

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
| `"step" [, work]` | bounded step; `true` when the cycle finished |
| `"count"` | live bytes / 1024 as a float (Lua's contract) |
| `"isrunning"` | `true` unless stopped |
| `"stop"` / `"restart"` | suspend/resume *automatic* collection, returns `0` |
| anything else | `ccamr::Error` "invalid option '<x>'" |

`"generational"`, `"setminormul"`, `"setmajormul"`, `"setmajorinc"` and
`"setminormajor"` raise `ccamr::GcOptionError` (a `ccamr::Error` subclass)
stating that they are unsupported; `"incremental"` is supported in its tuning
form and refused as a mode switch (see above). The stdlib layer
should map `GcOptionError` to its `ErrorKind::unsupported` instead of pretending
the option was applied. `stop`/`restart` only affect `safepoint()`; explicit
`collect`/`step` still work, as in Lua.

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
finalizer order. Lua's manual promises no iteration or finalizer order; the LIFO
rule and deterministic weak clearing are additive CCAMR guarantees, not Lua
compatibility claims.

## Divergences from Lua's heap (known, deliberate)

* **No generational and no concurrent/incremental-*barrier* mode.** The
  collector is a tri-colour mark/sweep advanced by an incremental *step* budget
  for marking, finalizing and sweeping, tuned by `pause`/`stepmul`/`stepsize`;
  `generational` and the minor/major knobs are refused with a hard error.
* **Strings are not heap objects.** Lua's interning, string identity and string
  finalization do not exist; the optional pool above is a host facility, not Lua
  string storage.
* **Only registered roots/ranges are traced.** Unregistered `Value` copies are
  not invalidated and can dangle; there is no way to fix them up.
* **Weakness** applies only to table objects with `__mode` and only to object
  values/keys. A weak entry whose key/value is a string, number, boolean or nil
  never disappears. `__mode` is read from the table's own raw metatable.
* **Finalization:** `__gc` is armed only for tables and userdata (Lua's kinds).
  CCAMR drains finalizers in LIFO order, while Lua leaves the order unspecified.
  A `__gc` error aborts the drain (remaining finalizers stay queued) instead of
  Lua's warning-and-continue behaviour. Finalizers run in the host, not inside
  the collector; while one runs the heap is idle and may be collected again, but
  at-most-once is preserved.
* **Threads are not traced.** `ThreadObject` does not walk the coroutine stack;
  the VM must register each coroutine stack as a root range for as long as the
  thread is reachable.
* **No incremental weak-clearing** and no concurrent mutator; the mutator and the
  collector never run at the same time.
* **No object finalization for C++ hosts** (no per-object destructor hook); a
  `GcWeakHandle` observes collection but cannot run code at sweep time.
* **Heap layout is not stable ABI.** `Object`'s private layout, sequence numbers
  and `GcStats` are implementation details; only the documented accessors are
  supported.

## VM and State integration (next wave, owners: state/vm and host libraries)

* State: hold exactly one `GcHeap`, define `inline GcHeap& gc_heap_of(State&)`,
  expose `collectgarbage` through `gc_control`, and map `GcOptionError` to the
  stdlib `unsupported` error kind. Map `StateOptions::heap_budget` to
  `GcLimits::max_bytes`.
* VM: allocate tables/functions/userdata/threads through the heap; root frames,
  vararg arrays and coroutine stacks with `GcRootScope`/`push_root_range` and
  re-point after reallocation; **remove** manual `write_barrier` calls after
  `table.raw_set`/`metamethod_set` (they are harmless but redundant); keep an
  explicit barrier for upvalue/registry slot writes; call `safepoint()` at
  backward branches/calls; attach a `MetamethodHost` and let `collect()` drive
  finalizers, or call `run_finalizers(host)` for explicit control.
* Do not cache a raw `Object*`/`Table*` across a safepoint without rooting the
  owning value; use `GcWeakHandle` when a host wants to observe an object without
  keeping it alive.
