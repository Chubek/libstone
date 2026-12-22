#ifndef XTL_DSL_H
#define XTL_DSL_H

#include "xtl_dialect.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct Xtl_Dsl Xtl_Dsl;

/* input is borrowed: the original source for the first stage, then the
 * preceding stage's result. source and tree are read-only and borrowed for
 * the call; the tree's capture spans refer to the original source. Each
 * stage starts with an empty interpreter result. On XTL_OK, place the next
 * object there; on failure, leave a diagnostic. The last output is Tcl code. */
typedef int (*Xtl_DslStageProc)(void *clientData, Xtl_Interp *interp,
                               Xtl_Obj *input, Xtl_Obj *source,
                               const Xtl_DialectTree *tree);

typedef struct {
    Xtl_DslStageProc proc;
    void *clientData;
} Xtl_DslStage;

typedef struct {
    const Xtl_Dialect *dialect;
    const Xtl_DslStage *stages;
    size_t stageCount;
} Xtl_DslSpec;

/* Precompile the dialect and copy a nonempty stage array. The spec, dialect
 * description, and array only need to live through this call. The caller
 * owns *out on success and keeps clientData valid through every active call,
 * even if a callback releases the DSL or deletes its registered command.
 * On failure, *out is NULL and interp holds a diagnostic. */
int Xtl_DslCreate(Xtl_Interp *interp, const Xtl_DslSpec *spec, Xtl_Dsl **out);
void Xtl_DslFree(Xtl_Dsl *dsl);

/* Parse source once, then run the stages in order. The caller retains its
 * ownership of source. On success, *out is the final interpreter result
 * with one owned reference; release it with Xtl_DecrRefCount. On failure,
 * *out is NULL and the diagnostic remains in interp. The first failing
 * stage's completion code is returned; interpreter deletion stops the
 * pipeline. The caller must not use a deleted interpreter after return. */
int Xtl_DslCompile(Xtl_Interp *interp, const Xtl_Dsl *dsl, Xtl_Obj *source,
                   Xtl_Obj **out);

/* Compile, then evaluate the generated Tcl in interp's current context.
 * Return the compilation failure or the evaluation's completion code. */
int Xtl_DslEval(Xtl_Interp *interp, const Xtl_Dsl *dsl, Xtl_Obj *source);

/* File variants read source from path and otherwise use the same result
 * ownership and diagnostics as the corresponding object operations. */
int Xtl_DslCompileFile(Xtl_Interp *interp, const Xtl_Dsl *dsl, const char *path,
                       Xtl_Obj **out);
int Xtl_DslEvalFile(Xtl_Interp *interp, const Xtl_Dsl *dsl, const char *path);

/* Register a Tcl command that takes one source argument and evaluates the
 * generated Tcl. The command owns the DSL; clientData remains borrowed. */
int Xtl_DslRegister(Xtl_Interp *interp, const char *command, const Xtl_DslSpec *spec);

#ifdef __cplusplus
}
#endif

#endif
