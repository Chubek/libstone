// xtlmt_heap.cpp -- MemTKX backing allocator + MarkSweep GC hook for Xtl.
//
// Compiled as C++20. C17 translation units only see xtlmt_heap.h.
//
// Layers used from third_party/memtkx:
//  - FreeListAllocator over a private arena: malloc/free/realloc/calloc.
//    Exhaustion falls back to libc per allocation (recorded separately),
//    so behaviour never regresses vs. plain libc.
//  - MarkSweepPlan: GC-tracked allocations with mark/collect. Wired to tests
//    and Xtl_GcCollect(); Tcl object lifetime stays refcount-driven.
#include "xtlmt_heap.h"
#include "xtl.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <new>
#include <string>
#include <unordered_map>
#include <vector>

#include "memtkx/MemTKX.hpp"

namespace {

constexpr std::size_t kDefaultArenaBytes = static_cast<std::size_t>(8) * 1024 * 1024;

std::size_t ArenaBytesFromEnv() {
    const char *v = std::getenv("XTL_MT_HEAP_BYTES");
    if (!v || !*v) return kDefaultArenaBytes;
    char *end = nullptr;
    unsigned long long n = std::strtoull(v, &end, 10);
    if (end == v) return kDefaultArenaBytes;
    std::size_t suffix = 1;
    if (end && *end) {
        char c = static_cast<char>(std::tolower(static_cast<unsigned char>(*end)));
        if (c == 'k') suffix = 1024;
        else if (c == 'm') suffix = static_cast<std::size_t>(1024) * 1024;
        else if (c == 'g') suffix = static_cast<std::size_t>(1024) * 1024 * 1024;
        else return kDefaultArenaBytes;
    }
    unsigned long long total = n * suffix;
    if (total < 4096 || total > (16ULL * 1024 * 1024 * 1024)) return kDefaultArenaBytes;
    return static_cast<std::size_t>(total);
}

bool DisabledFromEnv() {
    const char *v = std::getenv("XTL_MT_DISABLE");
    return v && (*v == '1' || *v == 'y' || *v == 'Y');
}

}  // namespace

struct XtlMT_Heap {
    std::mutex mu;
    bool disabled;
    std::vector<std::byte> arena;  // fixed size after construction; never grows
    MemTKX::FreeListAllocator allocator;
    MemTKX::MarkSweepPlan gcPlan;
    std::unordered_map<MemTKX::Address, std::size_t> arenaSizes;
    std::unordered_map<void *, std::size_t> fallbackSizes;
    std::size_t fallbackBytes{0};
    std::vector<MemTKX::Address> gcRoots;  // persistent GC root set

    explicit XtlMT_Heap(std::size_t arenaBytes, bool dis)
        : disabled(dis),
          arena(dis ? 0 : arenaBytes),
          gcPlan(dis ? 4096 : arenaBytes > (1 << 20) ? (1 << 20) : 65536) {
        if (!disabled && !arena.empty()) {
            MemTKX::Address start = MemTKX::as_address(arena.data());
            allocator.reset(start, start + arena.size());
        }
    }

    // Non-copyable.
    XtlMT_Heap(const XtlMT_Heap &) = delete;
    XtlMT_Heap &operator=(const XtlMT_Heap &) = delete;
};

namespace {

XtlMT_Heap *g_heap = nullptr;
std::mutex g_initMu;

void XtlMT_ShutdownHeap() {
    std::lock_guard<std::mutex> lock(g_initMu);
    delete g_heap;
    g_heap = nullptr;
}

// Caller must hold h->mu.
void *MallocLocked(XtlMT_Heap *h, size_t size) {
    if (!h->disabled && !h->arena.empty()) {
        auto r = h->allocator.allocate(size, alignof(std::max_align_t));
        if (r.is_ok()) {
            MemTKX::Address addr = r.unwrap();
            h->arenaSizes.emplace(addr, size);
            return MemTKX::from_address<void>(addr);
        }
    }
    void *p = std::malloc(size);
    if (p) {
        h->fallbackSizes.emplace(p, size);
        h->fallbackBytes += size;
    }
    return p;
}

// Caller must hold h->mu.
void FreeLocked(XtlMT_Heap *h, void *ptr) {
    MemTKX::Address addr = MemTKX::as_address(ptr);
    auto itA = h->arenaSizes.find(addr);
    if (itA != h->arenaSizes.end()) {
        h->allocator.free(addr, itA->second);
        h->arenaSizes.erase(itA);
        return;
    }
    auto itF = h->fallbackSizes.find(ptr);
    if (itF != h->fallbackSizes.end()) {
        h->fallbackBytes -= itF->second;
        h->fallbackSizes.erase(itF);
        std::free(ptr);
        return;
    }
    std::free(ptr);  // defensive: untracked pointer
}

}  // namespace

extern "C" {

XtlMT_Heap *XtlMT_GlobalHeap(void) {
    std::lock_guard<std::mutex> lock(g_initMu);
    if (!g_heap) {
        bool dis = DisabledFromEnv();
        std::size_t bytes = dis ? 0 : ArenaBytesFromEnv();
        g_heap = new (std::nothrow) XtlMT_Heap(bytes, dis);
        if (g_heap) std::atexit(XtlMT_ShutdownHeap);
    }
    return g_heap;
}

void *XtlMT_Malloc(size_t size) {
    if (size == 0) return std::malloc(0);
    XtlMT_Heap *h = XtlMT_GlobalHeap();
    if (!h) return std::malloc(size);
    std::lock_guard<std::mutex> lock(h->mu);
    return MallocLocked(h, size);
}

void *XtlMT_Calloc(size_t nmemb, size_t size) {
    if (nmemb != 0 && size > 0 && nmemb > ((size_t)-1) / size) return nullptr;
    size_t total = nmemb * size;
    void *p = XtlMT_Malloc(total ? total : 1);
    if (p && total) std::memset(p, 0, total);
    return p;
}

void *XtlMT_Realloc(void *ptr, size_t newSize) {
    if (!ptr) return XtlMT_Malloc(newSize);
    if (newSize == 0) {
        XtlMT_Free(ptr);
        return XtlMT_Malloc(0);
    }
    XtlMT_Heap *h = XtlMT_GlobalHeap();
    if (!h) return std::realloc(ptr, newSize);
    std::lock_guard<std::mutex> lock(h->mu);
    MemTKX::Address addr = MemTKX::as_address(ptr);
    size_t oldSize = 0;
    bool known = false;
    auto itA = h->arenaSizes.find(addr);
    if (itA != h->arenaSizes.end()) {
        oldSize = itA->second;
        known = true;
    } else {
        auto itF = h->fallbackSizes.find(ptr);
        if (itF != h->fallbackSizes.end()) {
            oldSize = itF->second;
            known = true;
        }
    }
    if (!known) return std::realloc(ptr, newSize);  // defensive: untracked
    void *fresh = MallocLocked(h, newSize);
    if (!fresh) return nullptr;
    std::memcpy(fresh, ptr, std::min(oldSize, newSize));
    FreeLocked(h, ptr);
    return fresh;
}

void XtlMT_Free(void *ptr) {
    if (!ptr) return;
    XtlMT_Heap *h = XtlMT_GlobalHeap();
    if (!h) {
        std::free(ptr);
        return;
    }
    std::lock_guard<std::mutex> lock(h->mu);
    FreeLocked(h, ptr);
}

char *XtlMT_StrDup(const char *s) {
    if (!s) return nullptr;
    size_t n = std::strlen(s) + 1;
    char *p = static_cast<char *>(XtlMT_Malloc(n));
    if (p) std::memcpy(p, s, n);
    return p;
}

char *XtlMT_StrNDup(const char *s, size_t n) {
    if (!s) return nullptr;
    size_t len = 0;
    while (len < n && s[len]) ++len;
    char *p = static_cast<char *>(XtlMT_Malloc(len + 1));
    if (p) {
        std::memcpy(p, s, len);
        p[len] = '\0';
    }
    return p;
}

void XtlMT_Stats(size_t *arenaUsed, size_t *arenaSize, size_t *liveAllocs,
                 size_t *fallbackBytes) {
    XtlMT_Heap *h = XtlMT_GlobalHeap();
    if (!h) {
        if (arenaUsed) *arenaUsed = 0;
        if (arenaSize) *arenaSize = 0;
        if (liveAllocs) *liveAllocs = 0;
        if (fallbackBytes) *fallbackBytes = 0;
        return;
    }
    std::lock_guard<std::mutex> lock(h->mu);
    if (arenaSize) *arenaSize = h->arena.size();
    if (arenaUsed) {
        *arenaUsed = h->arena.empty() ? 0 : h->arena.size() - h->allocator.free_bytes();
    }
    if (liveAllocs) *liveAllocs = h->arenaSizes.size() + h->fallbackSizes.size();
    if (fallbackBytes) *fallbackBytes = h->fallbackBytes;
}

int XtlMT_GcAlloc(size_t size, size_t alignment, void **outPtr) {
    if (!outPtr || size == 0) return -1;
    if (alignment == 0 || (alignment & (alignment - 1)) != 0) return -1;
    XtlMT_Heap *h = XtlMT_GlobalHeap();
    if (!h) return -1;
    std::lock_guard<std::mutex> lock(h->mu);
    auto r = h->gcPlan.allocate(size, alignment);
    if (!r.is_ok()) return -1;
    *outPtr = MemTKX::from_address<void>(r.unwrap());
    return 0;
}

int XtlMT_GcMark(void *ptr) {
    if (!ptr) return -1;
    XtlMT_Heap *h = XtlMT_GlobalHeap();
    if (!h) return -1;
    std::lock_guard<std::mutex> lock(h->mu);
    MemTKX::Address addr = MemTKX::as_address(ptr);
    if (!h->gcPlan.mark(addr)) return -1;  // not a tracked allocation
    if (std::find(h->gcRoots.begin(), h->gcRoots.end(), addr) == h->gcRoots.end())
        h->gcRoots.push_back(addr);
    return 0;
}

int XtlMT_GcUnmark(void *ptr) {
    if (!ptr) return -1;
    XtlMT_Heap *h = XtlMT_GlobalHeap();
    if (!h) return -1;
    std::lock_guard<std::mutex> lock(h->mu);
    MemTKX::Address addr = MemTKX::as_address(ptr);
    auto it = std::find(h->gcRoots.begin(), h->gcRoots.end(), addr);
    if (it == h->gcRoots.end()) return -1;
    h->gcRoots.erase(it);
    return 0;
}

int XtlMT_GcCollect(size_t *freedObjects, size_t *freedBytes) {
    XtlMT_Heap *h = XtlMT_GlobalHeap();
    if (!h) return -1;
    std::lock_guard<std::mutex> lock(h->mu);
    MemTKX::TraceFn trace;  // null trace: no children
    auto r = h->gcPlan.collect(h->gcRoots, trace);
    if (!r.is_ok()) return -1;
    MemTKX::PlanStats stats = r.unwrap();
    if (freedObjects) *freedObjects = stats.freed_objects;
    if (freedBytes) *freedBytes = stats.freed_bytes;
    return 0;
}

// Public Xtl API (see include/xtl.h).
void Xtl_MemStats(size_t *arenaUsed, size_t *arenaSize, size_t *liveAllocs) {
    size_t fallbackBytes = 0;
    XtlMT_Stats(arenaUsed, arenaSize, liveAllocs, &fallbackBytes);
}

int Xtl_GcCollect(size_t *freedObjects, size_t *freedBytes) {
    return XtlMT_GcCollect(freedObjects, freedBytes);
}

}  // extern "C"
