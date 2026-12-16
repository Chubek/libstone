#pragma once
/*
 * xtlmt_heap.h -- C-visible MemTKX backing allocator + GC hook for Xtl.
 *
 * Xtl is C17 and cannot include MemTKX's C++20 headers directly.
 * This header exposes an opaque heap plus malloc-like primitives implemented
 * in xtlmt_heap.cpp (compiled as C++20 against third_party/memtkx).
 *
 * Ownership rules (C caller perspective):
 *  - XtlMT_Malloc/Calloc/Realloc return newly owned memory (or NULL on
 *    system OOM). The heap records the allocation size internally, so
 *    XtlMT_Free needs only the pointer.
 *  - XtlMT_Free consumes the pointer. Passing NULL is a no-op.
 *  - Unknown pointers passed to XtlMT_Free/XtlMT_Realloc fall back to
 *    libc free/realloc (defensive; all bridge allocations are tracked,
 *    so this path should not trigger in normal use).
 *  - The global heap is created lazily on first use and torn down with
 *    atexit(). Set XTL_MT_HEAP_BYTES to override the default
 *    8 MiB arena, or XTL_MT_DISABLE=1 to bypass MemTKX and use
 *    libc directly (debugging/comparison only).
 *
 * GC layer: XtlMT_GcAlloc/Mark/Collect expose MemTKX's MarkSweepPlan.
 * Tcl object lifetime is still governed by Xtl refcounts (Tcl_Preserve/
 * Tcl_Release style); the plan is exercised by tests and is the hook for
 * future object-graph tracing (see docs/values-and-ownership.md).
 */
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct XtlMT_Heap XtlMT_Heap;

/* Global process heap (lazy, tear down at exit). Never returns NULL unless
 * system OOM; falls back to a pass-through libc mode on arena exhaustion
 * per allocation, never failing where libc would succeed. */
XtlMT_Heap *XtlMT_GlobalHeap(void);

/* malloc-like primitives backed by MemTKX's FreeListAllocator. */
void *XtlMT_Malloc(size_t size);
void *XtlMT_Calloc(size_t nmemb, size_t size);
void *XtlMT_Realloc(void *ptr, size_t newSize);
void XtlMT_Free(void *ptr);
char *XtlMT_StrDup(const char *s);
char *XtlMT_StrNDup(const char *s, size_t n);

/* Statistics. Any out-pointer may be NULL. */
void XtlMT_Stats(size_t *arenaUsed, size_t *arenaSize, size_t *liveAllocs,
                 size_t *fallbackBytes);

/* MarkSweep GC hook (MemTKX plan layer). Addresses are opaque.
 * XtlMT_GcMark registers a tracked allocation as a GC root (kept across
 * collections until XtlMT_GcUnmark); XtlMT_GcCollect sweeps everything
 * untracked-and-unrooted. Unknown pointers fail with -1. */
int XtlMT_GcAlloc(size_t size, size_t alignment, void **outPtr);
int XtlMT_GcMark(void *ptr);
int XtlMT_GcUnmark(void *ptr);
int XtlMT_GcCollect(size_t *freedObjects, size_t *freedBytes);

#ifdef __cplusplus
}
#endif

/*
 * dt_* allocation shorthand for Xtl sources. When XTL_HAS_MEMTKX is
 * set they route through the MemTKX-backed functions above (with libc
 * fallback for untracked pointers and arena exhaustion); otherwise they are
 * plain libc calls. Every Xtl translation unit must use dt_* (never raw
 * libc) for heap memory, because arena pointers must be released with
 * XtlMT_Free, never with libc free().
 */
#ifdef XTL_HAS_MEMTKX
#define dt_malloc XtlMT_Malloc
#define dt_calloc XtlMT_Calloc
#define dt_realloc XtlMT_Realloc
#define dt_free XtlMT_Free
#define dt_strdup XtlMT_StrDup
#define dt_strndup XtlMT_StrNDup
#else
#define dt_malloc malloc
#define dt_calloc calloc
#define dt_realloc realloc
#define dt_free free
#define dt_strdup strdup
#define dt_strndup strndup
#endif
