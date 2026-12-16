#include "pipeline.h"
#include "../vm/trace_jit.h"

int Xtl_ILOptimize(Xtl_ILUnit *unit, char *error, size_t errorSize) {
    if (Xtl_ILVerify(unit, error, errorSize) != 0) return -1;
    /* Linear liveness and constant propagation cannot rewrite branch units. */
    if (Xtl_ILHasBranches(unit)) return 0;
    Xtl_TraceCacheClear(unit->traceCache);
    Xtl_ILFoldConsts(unit);
    Xtl_ILMinimize(unit);
    Xtl_ILCanonicalize(unit);
    return Xtl_ILVerify(unit, error, errorSize);
}
