#pragma once
#include "tcl.h"
#include "../frontend/syntax.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include <tommath.h>

/* MemTKX-backed allocation shorthand (dt_malloc/dt_calloc/dt_realloc/
 * dt_free/dt_strdup/dt_strndup, see src/runtime/xtlmt_heap.h). All heap
 * memory in Xtl must use dt_* so arena pointers are never passed to
 * libc free(). */
#include "xtlmt_heap.h"

struct Xtl_Obj {
    int refCount;
    char *bytes;
    int length;
    int hasInt;
    int hasDouble;
    double doubleVal;
    int literal; /* value came from a braced word: commands must not pre-substitute */
    struct Xtl_ObjVector *listRep;
    struct Xtl_ObjVector *dictRep;
    unsigned char *byteArray;
    int byteArrayLength;
    int byteArrayDirty;
    int *unicode;
    int unicodeLength;
    long long wideValue;
    mp_int *bigValue;
    struct Xtl_CustomRep *customRep;
    int stringInvalid;
};

typedef struct Namespace Namespace;
typedef struct VarEntry VarEntry;
typedef struct VarTrace VarTrace;
typedef struct ProcDef ProcDef;
typedef struct CallFrame CallFrame;

struct CallFrame {
    VarEntry *vars;
    CallFrame *prev;
    ProcDef *proc;
    Namespace *procNs;
    char *invocation;
    int level;
};

struct VarEntry {
    char *name;
    Xtl_Obj *obj;
    Namespace *linkNs;
    char *linkName;
    CallFrame *linkFrame;
    int isArray;
    int declared;
    unsigned holds;
    unsigned traceDepth;
    VarEntry *elements;
    VarTrace *traces;
    VarEntry *next;
};

struct VarTrace {
    char *op;                 /* "write" or "unset" ("read" is rejected) */
    char *procName;           /* Tcl callback proc (NULL when cproc set) */
    Xtl_VarTraceProc cproc;  /* C callback (NULL when procName set) */
    void *clientData;
    VarTrace *next;
};

typedef struct CommandEntry {
    char *name;
    Xtl_CmdProc proc;
    void *clientData;
    Xtl_CmdDeleteProc delProc;
    unsigned long version;    /* bumped on every (re)definition */
    Namespace *ns;
    struct CommandEntry *next;
} CommandEntry;

typedef struct Xtl_Alias {
    char *name, *target;
    struct Xtl_Alias *next;
} Xtl_Alias;

struct Namespace {
    Tcl_Namespace publicInfo;
    char *name;
    Namespace *parent;
    Namespace *firstChild;
    Namespace *nextSibling;
    Namespace *retiredNext;
    int deleted;
    VarEntry *vars;
    CommandEntry *commands;
    Xtl_Alias *aliases;
};

typedef struct ChanEntry {
    char *name;
    FILE *fp;
    struct ChanEntry *next;
} ChanEntry;

typedef struct ProfileEntry {
    char *name;
    unsigned long count;
    struct ProfileEntry *next;
} ProfileEntry;

struct ProcDef {
    char *name;
    char *args;
    char *body;
    Namespace *ns;
    int refCount;
    unsigned long jitHits;
    struct Xtl_ProcJit *jit;
};

struct Xtl_Interp {
    Xtl_Obj *result;
    int returnCode;
    int errorLine;
    char errorMsg[2048];
    Namespace *globalNs;
    Namespace *curNs;
    Namespace *retiredNamespaces;
    CallFrame *frame;
    int evalDepth;
    struct Xtl_Coroutine *coroutine, *coroutines;
    Tcl_Size recursionLimit;
    int deleted;
    int allowExceptions;
    int returnLevel;
    struct Xtl_TclAssoc *tclAssocData;
    struct Xtl_TclPackages *tclPackages;
    struct Xtl_FfiState *ffiState;
    Xtl_Obj *returnOptions;
    Xtl_Obj *scriptFile;
    int cmdCount;
    int varErrKind;
    ChanEntry *channels;
    ProcDef *procs;
    int exitCode;
    int exitRequested;
    char *errorInfoMsg;
    char *errorCodeMsg;
    int errorInfoFresh;
    /* JIT substrate (docs/il.md): guard epochs, versions, profiling. */
    unsigned long guardEpoch;   /* bumped on any command (re)definition */
    unsigned long varEpoch;     /* bumped on any global-variable write */
    int profileOn;
    unsigned long jitThreshold, jitCompiled, jitNativeRuns, jitIlRuns;
    struct ProfileEntry *profile;  /* per-command execution counts */
    Xtl_HotProc hotProc;     /* fires when a count reaches hotThreshold */
    unsigned long hotThreshold;
    void *hotData;
};

/* helpers */
Xtl_Obj *Xtl_NewObjWithBytes(const char *b, int len);
Xtl_Obj *Xtl_ObjPrintf(const char *fmt, ...);
void Xtl_SetResultStr(Xtl_Interp *ip, const char *s);
Xtl_Obj *Xtl_ResultInt(long v);
Xtl_Obj *Xtl_ResultDouble(double v);
int Xtl_SetError(Xtl_Interp *ip, const char *fmt, ...);
int Xtl_WrongArgs(Xtl_Interp *ip, const char *usage);
int Xtl_GetBoolFromObj(Xtl_Interp *ip, Xtl_Obj *o, int *out);
int Xtl_EvalBegin(Xtl_Interp *ip);
int Xtl_EvalEnd(Xtl_Interp *ip, int code);
int Xtl_EvalText(Xtl_Interp *ip, const char *text, size_t len, int line);
void Xtl_LogError(Xtl_Interp *ip, const char *text, size_t len, int line);
void Xtl_TclDeleteAssocData(Xtl_Interp *ip);
void Xtl_TclPackageInit(Xtl_Interp *ip);
void Xtl_TclPackageFree(Xtl_Interp *ip);
void Xtl_FreeRetiredNamespaces(Xtl_Interp *ip);
void Xtl_BeginError(Xtl_Interp *ip, const char *msg);
void Xtl_AppendErrorContext(Xtl_Interp *ip, const char *cmdText);
void Xtl_ClearErrorState(Xtl_Interp *ip);
int Xtl_FormatDouble(char *buf, size_t bufsz, double v);

/* Lowering entry point (src/compiler/lower.c): scripts to IL units. */
Xtl_ILUnit *Xtl_LowerScript(Xtl_Interp *ip, const Xtl_Script *sc,
                                  const char *source, char *errbuf,
                                  size_t errn);

/* variable helpers */
int Xtl_ParseVarName(const char *name, char **part1, char **part2);
VarEntry *Xtl_FindVarEntry(Xtl_Interp *ip, const char *name, int create, VarEntry **baseOut);
VarEntry *Xtl_EnsureBaseEntry(Xtl_Interp *ip, const char *name);
void Xtl_RunVarTraces(Xtl_Interp *ip, VarEntry *ve, VarEntry *base, const char *op, const char *elemName);
int Xtl_NsInit(Xtl_Interp *ip);
Namespace *Xtl_NsResolve(Xtl_Interp *ip, const char *path, int create);
Namespace *Xtl_NsNew(Namespace *parent, const char *name);
Namespace *Xtl_NsSplitCommand(Xtl_Interp *ip, const char *name, int create, char **simpleName);
void Xtl_NsFree(Namespace *ns);
void Xtl_FreeVarEntry(VarEntry *ve);
CommandEntry *Xtl_FindCommandEntry(Xtl_Interp *ip, const char *name);
CommandEntry *Xtl_NsFindCommand(Namespace *ns, const char *simple);
CommandEntry *Xtl_NsCreateCommand(Namespace *ns, const char *name, Xtl_CmdProc proc, void *cd, Xtl_CmdDeleteProc del);
int Xtl_CommandLookup(Xtl_Interp *ip, const char *name, CommandEntry **out);
int Xtl_AliasInit(Xtl_Interp *ip);
int Xtl_CoroutineInit(Xtl_Interp *ip);
int Xtl_ProcJitInit(Xtl_Interp *ip);
int Xtl_JitProcBody(Xtl_Interp *ip, ProcDef *pd);
void Xtl_ProcJitFree(ProcDef *pd);
int Xtl_CoroutineInfo(Xtl_Interp *ip);
int Xtl_CoroutineCancelled(Xtl_Interp *ip);
void Xtl_CoroutineShutdown(Xtl_Interp *ip);
int Xtl_AliasExpand(Xtl_Interp *ip, const char *name, char **expanded);
CommandEntry *Xtl_CreateCommandEntry(Xtl_Interp *ip, const char *name,
                                    Xtl_CmdProc proc, void *cd, Xtl_CmdDeleteProc del);
int Xtl_DeleteCommandEntry(Xtl_Interp *ip, CommandEntry *entry);
void Xtl_DestroyCommandEntry(CommandEntry **slot);
int Xtl_InvokeObjv(Xtl_Interp *ip, int objc, Xtl_Obj *const *objv);
int Xtl_SubstCmd(void *clientData, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv);
CallFrame *Xtl_ResolveLevel(Xtl_Interp *ip, const char *levelSpec);
int Xtl_EvalFrame(Xtl_Interp *ip, ProcDef *pd, int objc, Xtl_Obj *const *objv);
void Xtl_PushFrame(Xtl_Interp *ip);
void Xtl_PopFrame(Xtl_Interp *ip);

/* list helpers */
int Xtl_SplitList(Xtl_Interp *ip, const char *s, int len, Xtl_Obj ***elems, int *count);
Xtl_Obj *Xtl_NewListObj(void);
int Xtl_ListAppendObj(Xtl_Obj *list, Xtl_Obj *elem);
Xtl_Obj *Xtl_ListFromObjs(int objc, Xtl_Obj *const *objv);
int Xtl_ListObjLength(Xtl_Interp *ip, Xtl_Obj *list, int *lenPtr);
int Xtl_ListObjIndex(Xtl_Interp *ip, Xtl_Obj *list, int idx, Xtl_Obj **out);
int Xtl_ListObjAppendElement(Xtl_Interp *ip, Xtl_Obj *list, Xtl_Obj *elem);
int Xtl_ParseTclIndex(const char *s, int len, int strLen, int *out, int *ok);
int Xtl_GlobMatch(const char *pat, const char *str, int nocase);
int Xtl_ExprEvalObj(Xtl_Interp *ip, Xtl_Obj *expr, Xtl_Obj **result);
int Xtl_AddIntegers(Xtl_Interp *ip, Xtl_Obj *a, Xtl_Obj *b, Xtl_Obj **result);
int Xtl_IsBuiltinExpr(Xtl_Interp *ip);
int Xtl_SourceFile(Xtl_Interp *ip, const char *path);
int Xtl_RegisterMathFunctions(Xtl_Interp *ip);
int Xtl_SubstCmd(void *clientData, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv);
int Xtl_EvalScript(Xtl_Interp *ip, Xtl_Script *script);
/* Execute one parsed command (the EvalScript loop body, shared with the
 * IL virtual machine's CALL operation). Returns a completion code. */
int Xtl_EvalOneCommand(Xtl_Interp *ip, const Xtl_Command *cmd);
Xtl_Obj *Xtl_SubstWord(Xtl_Interp *ip, const Xtl_Word *w);
/* Substitute one word to freshly allocated text (caller frees with
 * dt_free semantics via Xtl_FreeParseError); for IL CALL operands. */
int Xtl_SubstWordCopy(Xtl_Interp *ip, const Xtl_Word *w,
                         char **out, int *outLen);
/* Bump the variable epoch for global writes (called by SetVar2Ex). */
void Xtl_BumpVarEpoch(Xtl_Interp *ip);
/* Record one command execution for the profiler (called by EvalScript). */
void Xtl_ProfileRecord(Xtl_Interp *ip, const char *name);

/* builtins */
void Xtl_RegisterBuiltins(Xtl_Interp *ip);
int Xtl_CommandInit(Xtl_Interp *ip);
int Xtl_RenameCommand(Xtl_Interp *ip, const char *oldName,
                         const char *newName);
int Xtl_TraceInit(Xtl_Interp *ip);
int Xtl_EventCmdInit(Xtl_Interp *ip);
/* Find a proc's definition (NULL for C commands / unknown names). */
struct ProcDef *Xtl_FindProc(Xtl_Interp *ip, const char *name);
int Xtl_StringInit(Xtl_Interp *ip);
int Xtl_ListInit(Xtl_Interp *ip);
int Xtl_DictInit(Xtl_Interp *ip);
void Xtl_ControlInit(Xtl_Interp *ip);
int Xtl_VarCmdInit(Xtl_Interp *ip);
int Xtl_ProcCmdInit(Xtl_Interp *ip);
int Xtl_IoCmdInit(Xtl_Interp *ip);
int Xtl_StrUtilInit(Xtl_Interp *ip);
