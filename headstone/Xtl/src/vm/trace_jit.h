#pragma once

#include "../il/il.h"

#ifdef __cplusplus
extern "C" {
#endif

#define XTL_TRACE_HOT_THRESHOLD 8

typedef struct Xtl_TraceCache Xtl_TraceCache;

typedef struct {
    size_t compiled;
    size_t entered;
    size_t sideExits;
    size_t identities;
} Xtl_TraceStats;

/* The IL unit owns its optional cache. Mutating a unit invalidates its code. */
Xtl_TraceCache *Xtl_TraceCacheCreate(void);
void Xtl_TraceCacheClear(Xtl_TraceCache *cache);
void Xtl_TraceCacheDestroy(Xtl_TraceCache *cache);

/* Call after the VM's entry guards. The returned PC is the next instruction
 * to interpret, even if it is equal to the incoming PC. Completed operations
 * have already updated the VM's owned temps, last-result index, and current
 * source line, if supplied. */
size_t Xtl_TraceDispatch(const Xtl_ILUnit *unit, size_t pc,
                         Xtl_Obj **tmps, int *last, int *errorLine);

/* Record an interpreted conditional branch after successfully evaluating it. */
void Xtl_TraceObserveBranch(const Xtl_ILUnit *unit, size_t pc, size_t successor);

/* Internal diagnostics, also used to distinguish execution from fallback. */
int Xtl_TraceNativeAvailable(void);
Xtl_TraceStats Xtl_TraceCacheStats(const Xtl_TraceCache *cache);

#ifdef __cplusplus
}
#endif
