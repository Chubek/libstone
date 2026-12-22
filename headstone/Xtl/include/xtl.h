#ifndef XTL_H
#define XTL_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define XTL_OK       0
#define XTL_ERROR    1
#define XTL_RETURN   2
#define XTL_BREAK    3
#define XTL_CONTINUE 4

#define XTL_GLOBAL_ONLY    0x001
#define XTL_LEAVE_ERR_MSG  0x200

/* Compat aliases */
#define TCL_OK       XTL_OK
#define TCL_ERROR    XTL_ERROR
#define TCL_RETURN   XTL_RETURN
#define TCL_BREAK    XTL_BREAK
#define TCL_CONTINUE XTL_CONTINUE

typedef struct Xtl_Obj Xtl_Obj;
typedef struct Xtl_Interp Xtl_Interp;
typedef int (*Xtl_CmdProc)(void *clientData, Xtl_Interp *interp, int objc, Xtl_Obj *const *objv);
typedef void (*Xtl_CmdDeleteProc)(void *clientData);

/* Object */
Xtl_Obj *Xtl_NewStringObj(const char *bytes, int length);
Xtl_Obj *Xtl_NewIntObj(long v);
Xtl_Obj *Xtl_NewDoubleObj(double v);
Xtl_Obj *Xtl_DuplicateObj(Xtl_Obj *obj);
void Xtl_IncrRefCount(Xtl_Obj *obj);
void Xtl_DecrRefCount(Xtl_Obj *obj);
const char *Xtl_GetString(Xtl_Obj *obj);
const char *Xtl_GetStringFromObj(Xtl_Obj *obj, int *lenPtr);
int Xtl_GetIntFromObj(Xtl_Interp *interp, Xtl_Obj *obj, long *out);
int Xtl_GetDoubleFromObj(Xtl_Interp *interp, Xtl_Obj *obj, double *out);
int Xtl_ListObjLength(Xtl_Interp *interp, Xtl_Obj *list, int *lenPtr);
/* An in-range index returns one owned reference in *out. */
int Xtl_ListObjIndex(Xtl_Interp *interp, Xtl_Obj *list, int idx, Xtl_Obj **out);
int Xtl_ListObjAppendElement(Xtl_Interp *interp, Xtl_Obj *list, Xtl_Obj *elem);

/* Interp */
Xtl_Interp *Xtl_CreateInterp(void);
void Xtl_DeleteInterp(Xtl_Interp *interp);
int Xtl_Eval(Xtl_Interp *interp, const char *script);
int Xtl_EvalEx(Xtl_Interp *interp, const char *script, int len, int flags);
int Xtl_EvalObjEx(Xtl_Interp *interp, Xtl_Obj *obj, int flags);
Xtl_Obj *Xtl_GetObjResult(Xtl_Interp *interp);
void Xtl_SetObjResult(Xtl_Interp *interp, Xtl_Obj *obj);
void Xtl_ResetResult(Xtl_Interp *interp);
const char *Xtl_GetStringResult(Xtl_Interp *interp);
int Xtl_GetErrorLine(Xtl_Interp *interp);

/* Commands */
int Xtl_CreateObjCommand(Xtl_Interp *interp, const char *name,
                            Xtl_CmdProc proc, void *clientData,
                            Xtl_CmdDeleteProc delProc);
int Xtl_DeleteCommand(Xtl_Interp *interp, const char *name);

/* Variables */
int Xtl_SetVar2Ex(Xtl_Interp *interp, const char *part1, const char *part2,
                     Xtl_Obj *obj, int flags);
Xtl_Obj *Xtl_GetVar2Ex(Xtl_Interp *interp, const char *part1, const char *part2, int flags);
int Xtl_UnsetVar(Xtl_Interp *interp, const char *name, int flags);
#define Xtl_SetVar(interp,n,v,f) Xtl_SetVar2Ex(interp,n,NULL,v,f)
#define Xtl_GetVar(interp,n,f) Xtl_GetVar2Ex(interp,n,NULL,f)
#define Xtl_SetObjResult2(interp,o) Xtl_SetObjResult(interp,o)

/* Expr */
int Xtl_ExprLong(Xtl_Interp *interp, const char *expr, long *out);
int Xtl_ExprDouble(Xtl_Interp *interp, const char *expr, double *out);
int Xtl_ExprObj(Xtl_Interp *interp, Xtl_Obj *expr, Xtl_Obj **result);

/* Parsed-script introspection: the exact structures produced by
 * Xtl_ParseScript (src/frontend/parser.c), exposed read-only. Ownership
 * stays with the Xtl_Script: borrow pointers, free only with
 * Xtl_ScriptFree. Source spans ride along so errors and JIT guards can
 * name line/column (file is NULL for in-memory scripts). */
typedef struct {
    const char *file;
    int line;
    int column;
} Xtl_Loc;

typedef enum { WORD_BARE, WORD_QUOTED, WORD_BRACED } Xtl_WordKind;

typedef struct Xtl_WordSeg {
    Xtl_WordKind kind;
    char *text;   /* NUL-terminated copy of the segment source */
    size_t len;   /* byte length excluding the NUL */
    Xtl_Loc loc;
} Xtl_WordSeg;

typedef struct Xtl_Word {
    Xtl_WordSeg *segs;
    size_t nsegs;
    size_t cap;
    Xtl_Loc loc;
    int allBraced;  /* one braced segment: no substitution at runtime */
    int isExpand;   /* {*}-prefix expansion word */
} Xtl_Word;

typedef struct Xtl_Command {
    Xtl_Word *words;
    size_t nwords;
    size_t cap;
    Xtl_Loc loc;
} Xtl_Command;

typedef struct Xtl_Script {
    Xtl_Command *cmds;
    size_t ncmds;
    size_t cap;
} Xtl_Script;

void Xtl_ScriptInit(Xtl_Script *s);
void Xtl_ScriptFree(Xtl_Script *s);
/* Parse len bytes (pass (size_t)-1 for NUL-terminated). Returns 0 on
 * success, nonzero on syntax error with *errMsg set (release with
 * Xtl_FreeParseError, never libc free: arena pointers). */
int Xtl_ParseScript(const char *src, size_t len, Xtl_Script *out,
                       char **errMsg);
void Xtl_FreeParseError(char *errMsg);
/* Literal first word when the head is a single bare segment (the common
 * case for dispatch), else NULL (borrowed). */
const char *Xtl_CommandHead(const Xtl_Command *cmd);

/* Generated native bodies call pre-parsed commands; dynamic lookup and
 * Tcl substitutions retain the interpreter's normal semantics. */
typedef int (*Xtl_NativeBody)(Xtl_Interp *, void *);
int Xtl_RunNativeBody(Xtl_Interp *, Xtl_NativeBody, void *);
int Xtl_RunPreparedCommand(Xtl_Interp *, const Xtl_Command *);

/* Execution profiling (loop/hotness input for trace-based JIT tiers).
 * Counts live per interpreter while enabled; enabling never changes
 * semantics. The hot callback fires synchronously when a command's count
 * reaches the threshold and MUST NOT evaluate scripts reentrantly. */
void Xtl_ProfileEnable(Xtl_Interp *interp, int on);
void Xtl_ProfileReset(Xtl_Interp *interp);
unsigned long Xtl_ProfileCount(Xtl_Interp *interp, const char *command);
typedef void (*Xtl_HotProc)(Xtl_Interp *interp, const char *command,
                               unsigned long count, void *clientData);
void Xtl_ProfileHotCallback(Xtl_Interp *interp, Xtl_HotProc proc,
                               unsigned long threshold, void *clientData);

/* Guard epochs for JIT-compiled traces (docs/il.md).
 * Every command (re)definition bumps its per-command version and the global
 * epoch; every global-variable write bumps the variable epoch. A compiled
 * trace records the epochs it assumed; Xtl_UnitIsStale() reports drift.
 * Versions start at 1 (first definition); unknown commands report 0. */
unsigned long Xtl_GuardEpoch(Xtl_Interp *interp);
unsigned long Xtl_CommandVersion(Xtl_Interp *interp, const char *name);
unsigned long Xtl_VarEpoch(Xtl_Interp *interp);

/* Variable traces with C callbacks (write/unset ops; "read" is rejected —
 * read tracing is not implemented, and requesting it is an error rather
 * than a silent no-op). `ops` is any combination of "wu". */
typedef void (*Xtl_VarTraceProc)(void *clientData, Xtl_Interp *interp,
                                    const char *varName, const char *elem,
                                    const char *op);
int Xtl_TraceVarC(Xtl_Interp *interp, const char *varName,
                     const char *ops, Xtl_VarTraceProc proc,
                     void *clientData);
int Xtl_UntraceVarC(Xtl_Interp *interp, const char *varName,
                       const char *ops, Xtl_VarTraceProc proc,
                       void *clientData);

/* IL / VM (src/il, src/compiler/lower.c, src/vm; semantics in docs/il.md).
 * Xtl_EvalIL parses, lowers, verifies, and executes a script through
 * the IL; it is equivalent to Xtl_Eval wherever lowering succeeds and
 * reports a controlled "not in IL subset" error otherwise. Units compiled
 * with Xtl_CompileScript/CompileProc are invalidated by guard drift
 * (see Xtl_UnitIsStale); executing a stale unit is an error. */
typedef struct Xtl_ILUnit Xtl_ILUnit;
int Xtl_EvalIL(Xtl_Interp *interp, const char *script);
Xtl_ILUnit *Xtl_CompileScript(Xtl_Interp *interp, const char *script,
                                    char *errbuf, int errn);
Xtl_ILUnit *Xtl_CompileProc(Xtl_Interp *interp, const char *procName,
                                  char *errbuf, int errn);
int Xtl_ExecUnit(Xtl_Interp *interp, Xtl_ILUnit *unit);
int Xtl_UnitIsStale(Xtl_Interp *interp, const Xtl_ILUnit *unit);
/* Execute a proc unit with argument binding (frame discipline mirrors a
 * normal proc call; RETURN maps to OK). */
int Xtl_ExecProcUnit(Xtl_Interp *interp, Xtl_ILUnit *unit,
                        const char *procName, int objc,
                        Xtl_Obj *const *objv);
/* Dump a unit to text; returns the bytes needed (like snprintf), writing
 * at most bufsz (buf may be NULL to query the size). */
int Xtl_DumpUnit(const Xtl_ILUnit *unit, char *buf, int bufsz);
void Xtl_FreeUnit(Xtl_ILUnit *unit);

/* MemTKX-backed memory management & GC (src/runtime/xtlmt_heap.cpp).
 * Xtl_MemStats reports the MemTKX arena usage; any out-pointer may be
 * NULL. Xtl_GcCollect runs a MarkSweep collection over GC-tracked
 * allocations and returns 0 on success (-1 on error). Requires
 * XTL_USE_MEMTKX=ON at build time. */
void Xtl_MemStats(size_t *arenaUsed, size_t *arenaSize, size_t *liveAllocs);
int Xtl_GcCollect(size_t *freedObjects, size_t *freedBytes);

#ifdef __cplusplus
}
#endif
#endif
