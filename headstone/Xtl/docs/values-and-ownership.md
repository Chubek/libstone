# Values & Ownership
`Xtl_Obj` is reference counted. Its string representation is NUL-terminated and tracks its byte length separately. `Xtl_*` constructors return one owned reference; `Xtl_SetObjResult` and variable storage each retain their own reference. Use the Tcl byte-array APIs for arbitrary binary data, including zero bytes. Some string and script APIs that take C strings are still limited by NUL termination.

The Tcl API uses the same objects, but its constructors and `Tcl_DuplicateObj` return values with a reference count of zero. Retain them with `Tcl_IncrRefCount`, pass them to an owning API such as `Tcl_SetObjResult`, or discard an unused value with `Tcl_BounceRefCount`. `Tcl_Preserve` and `Tcl_Release` are separate lifetime APIs.

`Tcl_ListObjGetElements` returns a borrowed array of borrowed values; `Tcl_ListObjIndex` and `Tcl_DictObjGet` also return borrowed values. Never free the returned array. Increment an element's reference count if it must outlive the collection or a later mutation. `Xtl_ListObjIndex` follows the native ownership convention: it gives the caller an owned reference to a returned element. `Tcl_SplitList` and `Tcl_Merge` return allocated buffers to release with `Tcl_Free`.

## MemTKX backing allocator
The internal `dt_*` allocation helpers in `src/runtime/xtlmt_heap.h` use MemTKX (`third_party/memtkx`) when enabled:
- `src/runtime/xtlmt_heap.cpp` owns a process-global heap: a `MemTKX::FreeListAllocator` over a private arena (default 8 MiB, `XTL_MT_HEAP_BYTES` overrides, `XTL_MT_DISABLE=1` bypasses to libc) with per-allocation libc fallback on exhaustion, plus a `MemTKX::MarkSweepPlan` for GC-tracked allocations.
- Allocation sizes are recorded in the bridge, so `XtlMT_Free` takes only the pointer. Untracked pointers fall back to libc `free`/`realloc` (defensive). Arena pointers must never be passed to libc `free` directly — always use `dt_*`.
- Ownership rules are unchanged: `dt_*` return newly owned memory exactly like libc; reference counts govern `Xtl_Obj` lifetime.

## GC hook
`XtlMT_GcAlloc`/`XtlMT_GcMark`/`XtlMT_GcUnmark`/`XtlMT_GcCollect` (and the public `Xtl_MemStats`/`Xtl_GcCollect` in `include/xtl.h`) expose the MarkSweep plan: marked allocations form a persistent root set, collection sweeps the rest. Object-graph tracing is future work; today the hook is exercised by `tests/test_xtlmt.c`. See `docs/architecture.md`.
