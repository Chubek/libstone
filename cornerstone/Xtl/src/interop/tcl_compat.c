/* tcl_compat.c - Tcl 9 C compatibility layer over Xtl.
 *
 * ORIGINAL implementation: every Tcl_* entry here is a thin, documented
 * wrapper over the Xtl_* API (include/xtl.h). No third-party Tcl
 * code is used, included, or linked. Public contract: include/tcl.h.
 * Ownership follows docs/values-and-ownership.md (new objects start with
 * refCount 1; SetObjResult increfs).
 */
#include "tcl.h"

#include "scope.h"

#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct PreservedData {
    ClientData data;
    size_t count;
    Tcl_FreeProc *freeProc;
    struct PreservedData *next;
};

static _Thread_local struct PreservedData *preserved;

static void FreeClientData(ClientData data, Tcl_FreeProc *freeProc) {
    if (freeProc == TCL_DYNAMIC) free(data);
    else if (freeProc && freeProc != TCL_VOLATILE) freeProc(data);
}

void Tcl_Preserve(ClientData data) {
    for (struct PreservedData *record = preserved; record; record = record->next) {
        if (record->data == data) {
            record->count++;
            return;
        }
    }
    struct PreservedData *record = dt_malloc(sizeof(*record));
    if (!record) abort();
    *record = (struct PreservedData){data, 1, NULL, preserved};
    preserved = record;
}

void Tcl_Release(ClientData data) {
    for (struct PreservedData **slot = &preserved; *slot; slot = &(*slot)->next) {
        struct PreservedData *record = *slot;
        if (record->data != data) continue;
        if (--record->count == 0) {
            Tcl_FreeProc *freeProc = record->freeProc;
            *slot = record->next;
            dt_free(record);
            FreeClientData(data, freeProc);
        }
        return;
    }
}

void Tcl_EventuallyFree(ClientData data, Tcl_FreeProc *freeProc) {
    for (struct PreservedData *record = preserved; record; record = record->next) {
        if (record->data == data) {
            record->freeProc = freeProc;
            return;
        }
    }
    FreeClientData(data, freeProc);
}

/* ---------- interp ---------- */

Tcl_Interp *Tcl_CreateInterp(void) {
    return Xtl_CreateInterp();
}

void Tcl_DeleteInterp(Tcl_Interp *interp) {
    Xtl_DeleteInterp(interp);
}

int Tcl_Init(Tcl_Interp *interp) {
    return interp && !interp->deleted ? TCL_OK : TCL_ERROR;
}

int Tcl_InterpDeleted(Tcl_Interp *interp) {
    return interp && interp->deleted;
}

int Tcl_InterpActive(Tcl_Interp *interp) {
    return interp && interp->evalDepth > 0;
}

Tcl_Size Tcl_SetRecursionLimit(Tcl_Interp *interp, Tcl_Size depth) {
    if (!interp) return 0;
    Tcl_Size previous = interp->recursionLimit;
    if (depth > 0) interp->recursionLimit = depth;
    return previous;
}

/* ---------- eval ---------- */

struct EvalScope {
    Namespace *ns;
    CallFrame *frame;
    int outermost;
    int allowExceptions;
};

static struct EvalScope EnterEval(Tcl_Interp *interp, int flags) {
    Tcl_Preserve(interp);
    struct EvalScope previous = {interp->curNs, interp->frame,
                                 interp->evalDepth == 0, interp->allowExceptions};
    interp->allowExceptions = 0;
    if (flags & TCL_EVAL_GLOBAL) {
        interp->curNs = interp->globalNs;
        interp->frame = NULL;
    }
    return previous;
}

static int LeaveEval(Tcl_Interp *interp, struct EvalScope scope, int code, int flags) {
    interp->curNs = scope.ns;
    interp->frame = scope.frame;
    if (scope.outermost && !(flags & TCL_EVAL_NOERR)) {
        if (code == TCL_RETURN) code = Xtl_ConsumeReturn(interp);
        if (!scope.allowExceptions) {
            if (code == TCL_BREAK || code == TCL_CONTINUE) {
                code = Xtl_SetError(interp, "invoked \"%s\" outside of a loop",
                                    code == TCL_BREAK ? "break" : "continue");
            } else if (code != TCL_OK && code != TCL_ERROR && code != TCL_RETURN) {
                code = Xtl_SetError(interp, "command returned bad code: %d", code);
            }
        }
    }
    Tcl_Release(interp);
    return code;
}

void Tcl_AllowExceptions(Tcl_Interp *interp) {
    if (interp) interp->allowExceptions = 1;
}

int Tcl_EvalEx(Tcl_Interp *interp, const char *script, Tcl_Size numBytes, int flags) {
    if (!interp) return TCL_ERROR;
    if (!script) { script = ""; numBytes = 0; }
    size_t size = numBytes < 0 ? strlen(script) : (size_t)numBytes;
    if (size > INT_MAX) return Xtl_SetError(interp, "script exceeds Xtl's maximum size");
    struct EvalScope scope = EnterEval(interp, flags);
    int code = Xtl_EvalEx(interp, script, (int)size, flags);
    return LeaveEval(interp, scope, code, flags);
}

int Tcl_EvalObjEx(Tcl_Interp *interp, Tcl_Obj *objPtr, int flags) {
    if (!objPtr) return Tcl_EvalEx(interp, "", 0, flags);
    Xtl_IncrRefCount(objPtr);
    int size;
    const char *bytes = Xtl_GetStringFromObj(objPtr, &size);
    int code = Tcl_EvalEx(interp, bytes, size, flags);
    Xtl_DecrRefCount(objPtr);
    return code;
}

int Tcl_EvalObjv(Tcl_Interp *interp, Tcl_Size objc, Tcl_Obj *const *objv, int flags) {
    if (!interp) return TCL_ERROR;
    if (objc < 0 || objc > INT_MAX || (objc > 0 && !objv))
        return Xtl_SetError(interp, "invalid command argument count");
    for (Tcl_Size i = 0; i < objc; ++i)
        if (!objv[i]) return Xtl_SetError(interp, "NULL command argument");
    struct EvalScope scope = EnterEval(interp, flags);
    Tcl_Obj *previous = interp->result;
    Xtl_IncrRefCount(previous);
    int code = Xtl_EvalBegin(interp);
    if (code == TCL_OK) {
        code = Xtl_InvokeObjv(interp, (int)objc, objv);
        Xtl_EvalEnd(interp, code);
    }
    Xtl_DecrRefCount(previous);
    return LeaveEval(interp, scope, code, flags);
}

int Tcl_Eval(Tcl_Interp *interp, const char *script) {
    return Tcl_EvalEx(interp, script, TCL_AUTO_LENGTH, 0);
}

int Tcl_GlobalEval(Tcl_Interp *interp, const char *script) {
    return Tcl_EvalEx(interp, script, TCL_AUTO_LENGTH, TCL_EVAL_GLOBAL);
}

int Tcl_GlobalEvalObj(Tcl_Interp *interp, Tcl_Obj *objPtr) {
    return Tcl_EvalObjEx(interp, objPtr, TCL_EVAL_GLOBAL);
}

int Tcl_CommandComplete(const char *script) {
    return !script || Xtl_ScriptComplete(script, strlen(script));
}

int Tcl_EvalFile(Tcl_Interp *interp, const char *fileName) {
    if (!interp || !fileName) return TCL_ERROR;
    struct EvalScope scope = EnterEval(interp, 0);
    int code = Xtl_SourceFile(interp, fileName);
    return LeaveEval(interp, scope, code, 0);
}

int Tcl_VarEval(Tcl_Interp *interp, ...) {
    Tcl_Obj *script = Xtl_NewStringObj("", 0);
    if (!script) return Xtl_SetError(interp, "out of memory");
    va_list ap;
    va_start(ap, interp);
    const char *part;
    int code = TCL_OK;
    while ((part = va_arg(ap, const char *)) != NULL) {
        size_t length = strlen(part);
        size_t oldLength = (size_t)script->length;
        if (length <= (size_t)INT_MAX - oldLength)
            Tcl_AppendToObj(script, part, (Tcl_Size)length);
        if ((size_t)script->length != oldLength + length) {
            code = Xtl_SetError(interp, "script too large or out of memory");
            break;
        }
    }
    va_end(ap);
    if (code == TCL_OK) code = Tcl_EvalObjEx(interp, script, 0);
    Xtl_DecrRefCount(script);
    return code;
}

/* ---------- result ---------- */

Tcl_Obj *Tcl_GetObjResult(Tcl_Interp *interp) {
    return Xtl_GetObjResult(interp);
}

void Tcl_SetObjResult(Tcl_Interp *interp, Tcl_Obj *objPtr) {
    if (objPtr) Xtl_SetObjResult(interp, objPtr);
    else Xtl_ResetResult(interp);
}

void Tcl_ResetResult(Tcl_Interp *interp) {
    if (!interp) return;
    Xtl_ResetResult(interp);
    Xtl_ClearErrorState(interp);
    interp->errorMsg[0] = '\0';
    interp->errorLine = 1;
    interp->returnLevel = 0;
    interp->returnCode = TCL_OK;
    Xtl_DecrRefCount(interp->returnOptions);
    interp->returnOptions = NULL;
}

const char *Tcl_GetStringResult(Tcl_Interp *interp) {
    return Xtl_GetStringResult(interp);
}

int Tcl_GetErrorLine(Tcl_Interp *interp) {
    return Xtl_GetErrorLine(interp);
}

void Tcl_SetErrorLine(Tcl_Interp *interp, int lineNum) {
    if (interp) interp->errorLine = lineNum;
}

struct Tcl_InterpState_ {
    Tcl_Obj *result;
    Tcl_Obj *returnOptions;
    int status;
    int returnCode;
    int returnLevel;
    int errorLine;
    int errorInfoFresh;
    char *errorInfo;
    char *errorCode;
    char errorMsg[sizeof(((Tcl_Interp *)0)->errorMsg)];
};

Tcl_InterpState Tcl_SaveInterpState(Tcl_Interp *interp, int status) {
    if (!interp) return NULL;
    Tcl_InterpState state = dt_calloc(1, sizeof(*state));
    if (!state) return NULL;
    state->result = interp->result;
    state->returnOptions = interp->returnOptions;
    Xtl_IncrRefCount(state->result);
    Xtl_IncrRefCount(state->returnOptions);
    state->status = status;
    state->returnCode = interp->returnCode;
    state->returnLevel = interp->returnLevel;
    state->errorLine = interp->errorLine;
    state->errorInfoFresh = interp->errorInfoFresh;
    if (interp->errorInfoMsg) state->errorInfo = dt_strdup(interp->errorInfoMsg);
    if (interp->errorCodeMsg) state->errorCode = dt_strdup(interp->errorCodeMsg);
    memcpy(state->errorMsg, interp->errorMsg, sizeof(state->errorMsg));
    if ((interp->errorInfoMsg && !state->errorInfo) ||
        (interp->errorCodeMsg && !state->errorCode)) {
        Tcl_DiscardInterpState(state);
        return NULL;
    }
    return state;
}

void Tcl_DiscardInterpState(Tcl_InterpState state) {
    if (!state) return;
    Xtl_DecrRefCount(state->result);
    Xtl_DecrRefCount(state->returnOptions);
    dt_free(state->errorInfo);
    dt_free(state->errorCode);
    dt_free(state);
}

int Tcl_RestoreInterpState(Tcl_Interp *interp, Tcl_InterpState state) {
    if (!state) return TCL_ERROR;
    int status = state->status;
    if (interp) {
        Xtl_SetObjResult(interp, state->result);
        Xtl_DecrRefCount(interp->returnOptions);
        interp->returnOptions = state->returnOptions;
        state->returnOptions = NULL;
        Xtl_ClearErrorState(interp);
        interp->errorInfoMsg = state->errorInfo;
        interp->errorCodeMsg = state->errorCode;
        state->errorInfo = NULL;
        state->errorCode = NULL;
        interp->returnCode = state->returnCode;
        interp->returnLevel = state->returnLevel;
        interp->errorLine = state->errorLine;
        interp->errorInfoFresh = state->errorInfoFresh;
        memcpy(interp->errorMsg, state->errorMsg, sizeof(state->errorMsg));
    }
    Tcl_DiscardInterpState(state);
    return status;
}

void Tcl_TransferResult(Tcl_Interp *source, int code, Tcl_Interp *target) {
    if (!source || !target || source == target) return;
    Tcl_Obj *options = Xtl_CompletionOptions(source, code);
    Tcl_ResetResult(target);
    if (options) {
        Tcl_SetReturnOptions(target, options);
        Xtl_DecrRefCount(options);
    }
    Tcl_SetObjResult(target, Tcl_GetObjResult(source));
    Tcl_ResetResult(source);
}

/* ---------- variables ---------- */

Tcl_Obj *Tcl_SetVar2Ex(Tcl_Interp *interp, const char *part1, const char *part2,
                       Tcl_Obj *newValuePtr, int flags) {
    if (!interp || !part1 || !newValuePtr) return NULL;
    Xtl_IncrRefCount(newValuePtr);
    Tcl_Preserve(interp);
    Tcl_InterpState state = flags & TCL_LEAVE_ERR_MSG ? NULL : Tcl_SaveInterpState(interp, TCL_OK);
    Tcl_Obj *value = newValuePtr;
    Tcl_Obj *result = NULL;
    int code = TCL_ERROR;
    if (flags & (TCL_APPEND_VALUE | TCL_LIST_ELEMENT)) {
        Tcl_Obj *previous = NULL;
        if (flags & TCL_APPEND_VALUE)
            previous = Xtl_GetVarForAppend(interp, part1, part2, flags);
        value = previous ? Xtl_DuplicateObj(previous) : Xtl_NewStringObj("", 0);
        if (value && (flags & TCL_LIST_ELEMENT)) {
            if (Tcl_ListObjAppendElement(interp, value, newValuePtr) != TCL_OK) {
                Xtl_DecrRefCount(value);
                goto done;
            }
        } else if (value) {
            int length;
            const char *bytes = Xtl_GetStringFromObj(newValuePtr, &length);
            int oldLength = value->length;
            Tcl_AppendToObj(value, bytes, length);
            if ((size_t)value->length != (size_t)oldLength + (size_t)length) {
                Xtl_DecrRefCount(value);
                value = NULL;
            }
        }
    }
    if (value) {
        code = Xtl_SetVarResult(interp, part1, part2, value, flags, &result);
        if (value != newValuePtr) Xtl_DecrRefCount(value);
    } else if (flags & TCL_LEAVE_ERR_MSG) {
        Xtl_SetError(interp, "could not append to variable \"%s\"", part1);
    }
done:
    if (state && code != TCL_OK) Tcl_RestoreInterpState(interp, state);
    else Tcl_DiscardInterpState(state);
    Xtl_DecrRefCount(newValuePtr);
    if (interp->deleted) result = NULL;
    Tcl_Release(interp);
    return result;
}

Tcl_Obj *Tcl_GetVar2Ex(Tcl_Interp *interp, const char *part1, const char *part2,
                       int flags) {
    if (!interp) return NULL;
    Tcl_Preserve(interp);
    Tcl_InterpState state = flags & TCL_LEAVE_ERR_MSG ? NULL : Tcl_SaveInterpState(interp, TCL_OK);
    Tcl_Obj *value = Xtl_GetVar2Ex(interp, part1, part2, flags);
    if (state && !value) Tcl_RestoreInterpState(interp, state);
    else Tcl_DiscardInterpState(state);
    if (interp->deleted) value = NULL;
    Tcl_Release(interp);
    return value;
}

int Tcl_UnsetVar(Tcl_Interp *interp, const char *varName, int flags) {
    return Tcl_UnsetVar2(interp, varName, NULL, flags);
}

int Tcl_UnsetVar2(Tcl_Interp *interp, const char *part1, const char *part2, int flags) {
    if (!interp) return TCL_ERROR;
    Tcl_Preserve(interp);
    int code = Xtl_UnsetVar2(interp, part1, part2, flags);
    Tcl_Release(interp);
    return code;
}

const char *Tcl_GetVar2(Tcl_Interp *interp, const char *part1, const char *part2, int flags) {
    Tcl_Obj *value = Tcl_GetVar2Ex(interp, part1, part2, flags);
    return value ? Xtl_GetString(value) : NULL;
}

const char *Tcl_SetVar2(Tcl_Interp *interp, const char *part1, const char *part2,
                        const char *text, int flags) {
    Tcl_Obj *value = Xtl_NewStringObj(text, -1);
    if (!value) return NULL;
    Tcl_Obj *result = Tcl_SetVar2Ex(interp, part1, part2, value, flags);
    Xtl_DecrRefCount(value);
    return result ? Xtl_GetString(result) : NULL;
}

Tcl_Obj *Tcl_ObjSetVar2(Tcl_Interp *interp, Tcl_Obj *part1, Tcl_Obj *part2,
                        Tcl_Obj *value, int flags) {
    return Tcl_SetVar2Ex(interp, part1 ? Xtl_GetString(part1) : NULL,
                         part2 ? Xtl_GetString(part2) : NULL, value, flags);
}

Tcl_Obj *Tcl_ObjGetVar2(Tcl_Interp *interp, Tcl_Obj *part1, Tcl_Obj *part2, int flags) {
    return Tcl_GetVar2Ex(interp, part1 ? Xtl_GetString(part1) : NULL,
                         part2 ? Xtl_GetString(part2) : NULL, flags);
}

int Tcl_UpVar2(Tcl_Interp *interp, const char *frameName, const char *part1,
               const char *part2, const char *localName, int flags) {
    if (!interp || !part1 || !localName) return TCL_ERROR;
    CallFrame *target;
    if (Xtl_FindLevel(interp, frameName ? frameName : "1", &target) != TCL_OK)
        return TCL_ERROR;
    Namespace *targetNs = target ? target->procNs : interp->globalNs;
    if (target && !target->proc) target = NULL;
    CallFrame *savedFrame = interp->frame;
    Namespace *savedNs = interp->curNs;
    if (flags & (TCL_GLOBAL_ONLY | TCL_NAMESPACE_ONLY)) interp->frame = NULL;
    if (flags & TCL_GLOBAL_ONLY) interp->curNs = interp->globalNs;
    Xtl_Obj *name = part2 ? Xtl_ObjPrintf("%s(%s)", part1, part2) : NULL;
    int code;
    if (target && (!interp->frame || !interp->frame->proc)) {
        code = Xtl_SetError(interp, "bad variable name \"%s\": can't create namespace variable that refers to procedure variable",
                            localName);
    } else if (part2 && !name) {
        code = Xtl_SetError(interp, "out of memory");
    } else {
        code = Xtl_LinkVar(interp, target, targetNs, name ? Xtl_GetString(name) : part1, localName);
    }
    Xtl_DecrRefCount(name);
    interp->frame = savedFrame;
    interp->curNs = savedNs;
    return code;
}

int Tcl_UpVar(Tcl_Interp *interp, const char *frameName, const char *sourceName,
              const char *localName, int flags) {
    return Tcl_UpVar2(interp, frameName, sourceName, NULL, localName, flags);
}

/* ---------- commands ---------- */

static int InvokeString(const Tcl_CmdInfo *info, Tcl_Interp *interp, int objc,
                        Tcl_Obj *const *objv) {
    if (!info->proc) return Xtl_SetError(interp, "command has no implementation");
    const char **argv = dt_calloc((size_t)objc + 1, sizeof(*argv));
    if (!argv) return Xtl_SetError(interp, "out of memory");
    for (int i = 0; i < objc; i++) argv[i] = Xtl_GetString(objv[i]);
    int rc = info->proc(info->clientData, interp, objc, argv);
    dt_free(argv);
    return rc;
}

static int InvokeCompatCommand(void *data, Xtl_Interp *ip, int objc,
                               Xtl_Obj *const *objv) {
    Tcl_CmdInfo info = *(Tcl_CmdInfo *)data;
    if (info.objProc && info.isNativeObjectProc == 1)
        return info.objProc(info.objClientData, ip, objc, objv);
    if (info.objProc2) return info.objProc2(info.objClientData2, ip, objc, objv);
    if (info.objProc) return info.objProc(info.objClientData, ip, objc, objv);
    return InvokeString(&info, ip, objc, objv);
}

static int InvokeToken(void *data, Tcl_Interp *ip, int objc, Tcl_Obj *const *objv) {
    CommandEntry *token = data;
    return token->proc(token->clientData, ip, objc, objv);
}

static int InvokeTokenWide(void *data, Tcl_Interp *ip, Tcl_Size objc,
                           Tcl_Obj *const *objv) {
    if (objc < 0 || objc > INT_MAX) return Xtl_SetError(ip, "invalid command argument count");
    return InvokeToken(data, ip, (int)objc, objv);
}

static int InvokeTokenFromStrings(void *data, Tcl_Interp *ip, int argc,
                                  const char *argv[]) {
    if (argc < 0) return Xtl_SetError(ip, "invalid command argument count");
    Tcl_Obj **objv = dt_calloc((size_t)argc + 1, sizeof(*objv));
    if (!objv) return Xtl_SetError(ip, "out of memory");
    int count = 0;
    while (count < argc) {
        objv[count] = Xtl_NewStringObj(argv[count], -1);
        if (!objv[count]) break;
        count++;
    }
    int code = count == argc ? InvokeToken(data, ip, argc, objv) :
                               Xtl_SetError(ip, "out of memory");
    Xtl_ReleaseWords(objv, count);
    return code;
}

static void DeleteCompatCommand(void *data) {
    Tcl_CmdInfo *info = data;
    if (info->deleteProc) info->deleteProc(info->deleteData);
    dt_free(info);
}

static Tcl_Command CreateCompatCommand(Tcl_Interp *interp, const char *name,
                                       Tcl_CmdInfo info) {
    if (!interp || interp->deleted || !name) return NULL;
    char *simple;
    Namespace *saved = interp->curNs;
    interp->curNs = interp->globalNs;
    Namespace *ns = Xtl_NsSplitCommand(interp, name, 0, &simple);
    CommandEntry *old = ns ? Xtl_NsFindCommand(ns, simple) : NULL;
    if (old && old->proc == InvokeCompatCommand && info.isNativeObjectProc) {
        Tcl_CmdInfo *previous = old->clientData;
        if (!previous->isNativeObjectProc) {
            info.proc = previous->proc;
            info.clientData = previous->clientData;
            *previous = info;
            old->version++;
            interp->guardEpoch++;
            interp->curNs = saved;
            return old;
        }
    }
    Tcl_CmdInfo *stored = dt_malloc(sizeof(*stored));
    if (!stored) {
        interp->curNs = saved;
        return NULL;
    }
    *stored = info;
    Tcl_Preserve(interp);
    CommandEntry *token = Xtl_CreateCommandEntry(interp, name, InvokeCompatCommand,
                                                 stored, DeleteCompatCommand);
    if (!token) dt_free(stored);
    interp->curNs = saved;
    if (interp->deleted) token = NULL;
    Tcl_Release(interp);
    return token;
}

Tcl_Command Tcl_CreateObjCommand(Tcl_Interp *interp, const char *cmdName,
                                 Tcl_ObjCmdProc *proc, ClientData clientData,
                                 Tcl_CmdDeleteProc *deleteProc) {
    if (!proc) return NULL;
    return CreateCompatCommand(interp, cmdName, (Tcl_CmdInfo){
        .isNativeObjectProc = 1, .objProc = proc, .objClientData = clientData,
        .deleteProc = deleteProc, .deleteData = clientData
    });
}

Tcl_Command Tcl_CreateObjCommand2(Tcl_Interp *interp, const char *cmdName,
                                  Tcl_ObjCmdProc2 *proc, ClientData clientData,
                                  Tcl_CmdDeleteProc *deleteProc) {
    if (!proc) return NULL;
    return CreateCompatCommand(interp, cmdName, (Tcl_CmdInfo){
        .isNativeObjectProc = 2, .objProc2 = proc, .objClientData2 = clientData,
        .deleteProc = deleteProc, .deleteData = clientData
    });
}

Tcl_Command Tcl_CreateCommand(Tcl_Interp *interp, const char *cmdName,
                              Tcl_CmdProc *proc, ClientData clientData,
                              Tcl_CmdDeleteProc *deleteProc) {
    if (!proc) return NULL;
    return CreateCompatCommand(interp, cmdName, (Tcl_CmdInfo){
        .proc = proc, .clientData = clientData,
        .deleteProc = deleteProc, .deleteData = clientData
    });
}

int Tcl_DeleteCommand(Tcl_Interp *interp, const char *cmdName) {
    return Tcl_DeleteCommandFromToken(interp, Tcl_FindCommand(interp, cmdName, NULL, 0));
}

int Tcl_DeleteCommandFromToken(Tcl_Interp *interp, Tcl_Command token) {
    return Xtl_DeleteCommandEntry(interp, token) == XTL_OK ? 0 : -1;
}

Tcl_Command Tcl_FindCommand(Tcl_Interp *interp, const char *name,
                             Tcl_Namespace *contextNsPtr, int flags) {
    if (!interp || !name) return NULL;
    Namespace *saved = interp->curNs;
    if (flags & TCL_GLOBAL_ONLY) interp->curNs = interp->globalNs;
    else if (contextNsPtr) interp->curNs = (Namespace *)contextNsPtr;
    CommandEntry *entry = NULL;
    if (flags & TCL_NAMESPACE_ONLY) {
        char *simple;
        Namespace *ns = Xtl_NsSplitCommand(interp, name, 0, &simple);
        if (ns) entry = Xtl_NsFindCommand(ns, simple);
    } else {
        Xtl_CommandLookup(interp, name, &entry);
    }
    interp->curNs = saved;
    return entry;
}

Tcl_Command Tcl_GetCommandFromObj(Tcl_Interp *interp, Tcl_Obj *objPtr) {
    if (!interp || !objPtr) return NULL;
    const char *name = Xtl_GetString(objPtr);
    CommandEntry *entry = Tcl_FindCommand(interp, name, NULL, 0);
    if (!entry) Xtl_SetError(interp, "invalid command name \"%s\"", name);
    return entry;
}

const char *Tcl_GetCommandName(Tcl_Interp *interp, Tcl_Command token) {
    (void)interp;
    return token && token->ns ? token->name : "";
}

void Tcl_GetCommandFullName(Tcl_Interp *interp, Tcl_Command token, Tcl_Obj *objPtr) {
    if (!interp || !token || !token->ns || !objPtr) return;
    Tcl_AppendToObj(objPtr, token->ns->publicInfo.fullName, TCL_AUTO_LENGTH);
    if (token->ns->parent) Tcl_AppendToObj(objPtr, "::", 2);
    Tcl_AppendToObj(objPtr, token->name, TCL_AUTO_LENGTH);
}

int Tcl_GetCommandInfoFromToken(Tcl_Command token, Tcl_CmdInfo *infoPtr) {
    if (!token || !token->ns || !infoPtr) return 0;
    if (token->proc == InvokeCompatCommand) {
        *infoPtr = *(Tcl_CmdInfo *)token->clientData;
    } else {
        *infoPtr = (Tcl_CmdInfo){
            .isNativeObjectProc = 1, .objProc = token->proc,
            .objClientData = token->clientData, .deleteProc = token->delProc,
            .deleteData = token->clientData
        };
    }
    infoPtr->namespacePtr = &token->ns->publicInfo;
    if (!infoPtr->proc) {
        infoPtr->proc = InvokeTokenFromStrings;
        infoPtr->clientData = token;
    }
    if (!infoPtr->objProc) {
        infoPtr->objProc = InvokeToken;
        infoPtr->objClientData = token;
    }
    if (!infoPtr->objProc2) {
        infoPtr->objProc2 = InvokeTokenWide;
        infoPtr->objClientData2 = token;
    }
    return 1;
}

int Tcl_SetCommandInfoFromToken(Tcl_Command token, const Tcl_CmdInfo *infoPtr) {
    if (!token || !token->ns || !infoPtr) return 0;
    Tcl_CmdInfo *stored = token->clientData;
    int kind = 1;
    if (token->proc == InvokeCompatCommand) {
        kind = stored->isNativeObjectProc;
    } else {
        stored = dt_malloc(sizeof(*stored));
        if (!stored) return 0;
        token->proc = InvokeCompatCommand;
        token->delProc = DeleteCompatCommand;
        token->clientData = stored;
    }
    *stored = *infoPtr;
    stored->isNativeObjectProc = kind;
    stored->namespacePtr = NULL;
    if (stored->proc == InvokeTokenFromStrings && stored->clientData == token)
        stored->proc = NULL;
    if (stored->objProc == InvokeToken && stored->objClientData == token)
        stored->objProc = NULL;
    if (stored->objProc2 == InvokeTokenWide && stored->objClientData2 == token)
        stored->objProc2 = NULL;
    token->version++;
    return 1;
}

int Tcl_GetCommandInfo(Tcl_Interp *interp, const char *cmdName,
                       Tcl_CmdInfo *infoPtr) {
    return Tcl_GetCommandInfoFromToken(Tcl_FindCommand(interp, cmdName, NULL, 0), infoPtr);
}

int Tcl_SetCommandInfo(Tcl_Interp *interp, const char *cmdName, const Tcl_CmdInfo *infoPtr) {
    int changed = Tcl_SetCommandInfoFromToken(Tcl_FindCommand(interp, cmdName, NULL, 0), infoPtr);
    if (changed) ++interp->guardEpoch;
    return changed;
}

/* ---------- expressions ---------- */

int Tcl_ExprLong(Tcl_Interp *interp, const char *expr, long *out) {
    if (!interp) return TCL_ERROR;
    Tcl_Preserve(interp);
    int code = Xtl_ExprLong(interp, expr, out);
    Tcl_Release(interp);
    return code;
}

int Tcl_ExprDouble(Tcl_Interp *interp, const char *expr, double *out) {
    if (!interp) return TCL_ERROR;
    Tcl_Preserve(interp);
    int code = Xtl_ExprDouble(interp, expr, out);
    Tcl_Release(interp);
    return code;
}

int Tcl_ExprBoolean(Tcl_Interp *interp, const char *expr, int *out) {
    if (!interp) return TCL_ERROR;
    Tcl_Preserve(interp);
    int code = Xtl_ExprBoolean(interp, expr, out);
    Tcl_Release(interp);
    return code;
}

int Tcl_ExprObj(Tcl_Interp *interp, Tcl_Obj *expr, Tcl_Obj **result) {
    if (!interp || !expr || !result) return TCL_ERROR;
    Tcl_Preserve(interp);
    Xtl_IncrRefCount(expr);
    int rc = Xtl_ExprObj(interp, expr, result);
    Xtl_DecrRefCount(expr);
    Tcl_Release(interp);
    return rc;
}

int Tcl_ExprLongObj(Tcl_Interp *interp, Tcl_Obj *expr, long *out) {
    if (!expr) return TCL_ERROR;
    Xtl_IncrRefCount(expr);
    int rc = Tcl_ExprLong(interp, Xtl_GetString(expr), out);
    Xtl_DecrRefCount(expr);
    return rc;
}

int Tcl_ExprDoubleObj(Tcl_Interp *interp, Tcl_Obj *expr, double *out) {
    if (!expr) return TCL_ERROR;
    Xtl_IncrRefCount(expr);
    int rc = Tcl_ExprDouble(interp, Xtl_GetString(expr), out);
    Xtl_DecrRefCount(expr);
    return rc;
}

int Tcl_ExprBooleanObj(Tcl_Interp *interp, Tcl_Obj *expr, int *out) {
    if (!expr) return TCL_ERROR;
    Xtl_IncrRefCount(expr);
    int rc = Tcl_ExprBoolean(interp, Xtl_GetString(expr), out);
    Xtl_DecrRefCount(expr);
    return rc;
}

int Tcl_ExprString(Tcl_Interp *interp, const char *expr) {
    if (!interp || !expr) return TCL_ERROR;
    Tcl_Obj *script = Xtl_NewStringObj(expr, -1);
    if (!script) return Xtl_SetError(interp, "out of memory");
    Tcl_Preserve(interp);
    Tcl_Obj *result = NULL;
    int code = Tcl_ExprObj(interp, script, &result);
    if (code == TCL_OK) Xtl_SetObjResult(interp, result);
    Xtl_DecrRefCount(result);
    Xtl_DecrRefCount(script);
    Tcl_Release(interp);
    return code;
}

/* ---------- errors ---------- */

void Tcl_SetError(Tcl_Interp *interp, const char *fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    Xtl_SetError(interp, "%s", buf);
}

int Tcl_WrongArgs(Tcl_Interp *interp, const char *message) {
    return Xtl_WrongArgs(interp, message);
}

void Tcl_SetResult(Tcl_Interp *interp, const char *result, Tcl_FreeProc *freeProc) {
    if (interp) Xtl_SetResultStr(interp, result ? result : "");
    if (result) FreeClientData((void *)result, freeProc);
}

void Tcl_AppendResult(Tcl_Interp *interp, ...) {
    if (!interp) return;
    Tcl_Obj *updated = Xtl_DuplicateObj(interp->result);
    if (!updated) return;
    va_list ap;
    va_start(ap, interp);
    const char *part;
    while ((part = va_arg(ap, const char *)) != NULL)
        Tcl_AppendToObj(updated, part, TCL_AUTO_LENGTH);
    va_end(ap);
    Xtl_SetObjResult(interp, updated);
    Xtl_DecrRefCount(updated);
}

void Tcl_AppendElement(Tcl_Interp *interp, const char *element) {
    if (!interp || !element) return;
    Tcl_Obj *updated = Xtl_DuplicateObj(interp->result);
    if (!updated) return;
    if (Xtl_ListAppendString(updated, element) == XTL_OK)
        Xtl_SetObjResult(interp, updated);
    Xtl_DecrRefCount(updated);
}

void Tcl_WrongNumArgs(Tcl_Interp *interp, Tcl_Size objc, Tcl_Obj *const *objv,
                      const char *message) {
    if (!interp) return;
    Tcl_Obj *prefix = Xtl_NewListObj();
    if (!prefix) return;
    for (Tcl_Size i = 0; i < objc; i++) Xtl_ListAppendObj(prefix, objv[i]);
    Tcl_Obj *result = Xtl_ObjPrintf("wrong # args: should be \"%s%s%s\"",
                                   Xtl_GetString(prefix), objc && message ? " " : "",
                                   message ? message : "");
    if (result) Xtl_SetObjResult(interp, result);
    Xtl_DecrRefCount(result);
    Xtl_DecrRefCount(prefix);
    Tcl_SetErrorCode(interp, "TCL", "WRONGARGS", NULL);
}

void Tcl_AddObjErrorInfo(Tcl_Interp *interp, const char *message, Tcl_Size length) {
    if (!interp || !message) return;
    Xtl_BeginError(interp, Xtl_GetStringResult(interp));
    if (!interp->errorInfoMsg) return;
    size_t oldSize = strlen(interp->errorInfoMsg);
    size_t newSize = length < 0 ? strlen(message) : (size_t)length;
    if (newSize > SIZE_MAX - oldSize - 1) return;
    char *combined = dt_malloc(oldSize + newSize + 1);
    if (!combined) return;
    memcpy(combined, interp->errorInfoMsg, oldSize);
    memcpy(combined + oldSize, message, newSize);
    combined[oldSize + newSize] = '\0';
    dt_free(interp->errorInfoMsg);
    interp->errorInfoMsg = combined;
}

void Tcl_AddErrorInfo(Tcl_Interp *interp, const char *message) {
    Tcl_AddObjErrorInfo(interp, message, TCL_AUTO_LENGTH);
}

void Tcl_AppendObjToErrorInfo(Tcl_Interp *interp, Tcl_Obj *objPtr) {
    if (!objPtr) return;
    Xtl_IncrRefCount(objPtr);
    int length;
    const char *message = Xtl_GetStringFromObj(objPtr, &length);
    Tcl_AddObjErrorInfo(interp, message, length);
    Xtl_DecrRefCount(objPtr);
}

void Tcl_SetObjErrorCode(Tcl_Interp *interp, Tcl_Obj *objPtr) {
    if (!interp || !objPtr) return;
    Xtl_IncrRefCount(objPtr);
    char *bytes = dt_strdup(Xtl_GetString(objPtr));
    if (bytes) {
        dt_free(interp->errorCodeMsg);
        interp->errorCodeMsg = bytes;
    }
    Xtl_DecrRefCount(objPtr);
}

void Tcl_SetErrorCode(Tcl_Interp *interp, ...) {
    if (!interp) return;
    Tcl_Obj *code = Xtl_NewListObj();
    if (!code) return;
    va_list ap;
    va_start(ap, interp);
    const char *word;
    while ((word = va_arg(ap, const char *)) != NULL) Xtl_ListAppendString(code, word);
    va_end(ap);
    Tcl_SetObjErrorCode(interp, code);
    Xtl_DecrRefCount(code);
}

int Tcl_GetErrno(void) {
    return errno;
}

void Tcl_SetErrno(int value) {
    errno = value;
}

const char *Tcl_ErrnoMsg(int value) {
    return strerror(value);
}

const char *Tcl_ErrnoId(void) {
#if defined(__GLIBC__) && defined(__GLIBC_PREREQ)
#if __GLIBC_PREREQ(2, 32)
    const char *name = strerrorname_np(errno);
    return name ? name : "unknown";
#endif
#endif
    switch (errno) {
    case EACCES: return "EACCES";
    case EEXIST: return "EEXIST";
    case EINVAL: return "EINVAL";
    case EIO: return "EIO";
    case ENOENT: return "ENOENT";
    case ENOMEM: return "ENOMEM";
    case ENOSPC: return "ENOSPC";
    case ENOTDIR: return "ENOTDIR";
    case EPIPE: return "EPIPE";
    default: return "unknown";
    }
}

const char *Tcl_PosixError(Tcl_Interp *interp) {
    int value = errno;
    const char *id = Tcl_ErrnoId();
    const char *description = Tcl_ErrnoMsg(value);
    Tcl_SetErrorCode(interp, "POSIX", id, description, NULL);
    errno = value;
    return description;
}

void Tcl_LogCommandInfo(Tcl_Interp *interp, const char *script, const char *command,
                        Tcl_Size length) {
    if (!interp || !command) return;
    int line = 1;
    if (script) {
        for (const char *p = script; p < command; p++)
            if (*p == '\n') line++;
    }
    Xtl_LogError(interp, command, length < 0 ? strlen(command) : (size_t)length, line);
}

Tcl_Obj *Tcl_GetReturnOptions(Tcl_Interp *interp, int code) {
    if (!interp) return NULL;
    Tcl_Obj *options = Xtl_CompletionOptions(interp, code);
    if (options) options->refCount = 0;
    return options;
}

int Tcl_SetReturnOptions(Tcl_Interp *interp, Tcl_Obj *options) {
    if (!interp || !options) return TCL_ERROR;
    Xtl_IncrRefCount(options);
    Tcl_Obj **items = NULL;
    int count = 0;
    int length;
    const char *text = Xtl_GetStringFromObj(options, &length);
    int code = Xtl_SplitList(interp, text, length, &items, &count);
    if (code != XTL_OK || count % 2) {
        code = Xtl_SetError(interp, "expected dict but got \"%s\"", text);
        Tcl_SetErrorCode(interp, "TCL", "RESULT", "ILLEGAL_OPTIONS", NULL);
    } else {
        code = Xtl_ApplyCompletionOptions(interp, count, items, interp->result);
    }
    Xtl_ReleaseWords(items, count);
    Xtl_DecrRefCount(options);
    return code;
}

/* ---------- version ---------- */

int Xtl_CompatVersionMajor(void) {
    return TCL_MAJOR_VERSION;
}

int Xtl_CompatVersionMinor(void) {
    return TCL_MINOR_VERSION;
}

void Tcl_GetVersion(int *major, int *minor, int *patchLevel, int *type) {
    if (major) *major = TCL_MAJOR_VERSION;
    if (minor) *minor = TCL_MINOR_VERSION;
    if (patchLevel) *patchLevel = TCL_RELEASE_SERIAL;
    if (type) *type = TCL_RELEASE_LEVEL;
}
