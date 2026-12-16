#pragma once
/* bytecode.h - the IL virtual machine (src/vm/execute.c).
 *
 * The VM executes verified IL units with tree-walk-identical value
 * semantics: the same variable store, the same command dispatch (CALL
 * replays Xtl_EvalOneCommand), and the same completion codes. Guards
 * recorded at lower time are checked on entry; a stale unit fails closed
 * so the JIT tier above can recompile.
 */
#include "../il/il.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Execute a unit to a completion code (XTL_OK/ERROR/RETURN/...).
 * On XTL_OK the interpreter result holds the unit value. */
int Xtl_VMExecute(Xtl_Interp *ip, const Xtl_ILUnit *unit);

#ifdef __cplusplus
}
#endif
