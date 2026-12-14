#include "internal.h"

#include <limits.h>

static const char after_assoc_key[] = "xtl::after";

typedef struct AfterCall AfterCall;
typedef struct {
    Xtl_Interp *interp;
    AfterCall *pending;
} AfterState;

struct AfterCall {
    AfterCall *next;
    AfterState *state;
    Tcl_Obj *script;
    Tcl_TimerToken timer;
    /* Background errors also use the idle queue but have no public ID. */
    char id[sizeof("after#") + 3 * sizeof(unsigned long long)];
};

static _Thread_local unsigned long long next_after_id;

static void RunAfter(void *data);

static void FreeAfter(AfterCall *call) {
    Tcl_DecrRefCount(call->script);
    Tcl_Free(call);
}

static void CancelAfter(AfterCall *call) {
    if (call->timer) Tcl_DeleteTimerHandler(call->timer);
    else Tcl_CancelIdleCall(RunAfter, call);
    FreeAfter(call);
}

static void DeleteAfterState(void *data, Tcl_Interp *interp) {
    (void)interp;
    AfterState *state = data;
    while (state->pending) {
        AfterCall *call = state->pending;
        state->pending = call->next;
        CancelAfter(call);
    }
    Tcl_Free(state);
}

static AfterState *GetAfterState(Tcl_Interp *interp, int create) {
    AfterState *state = Tcl_GetAssocData(interp, after_assoc_key, NULL);
    if (!state && create) {
        state = Tcl_Alloc(sizeof(*state));
        *state = (AfterState){.interp = interp};
        Tcl_SetAssocData(interp, after_assoc_key, DeleteAfterState, state);
    }
    return state;
}

static AfterCall *NewAfter(AfterState *state, Tcl_Obj *script) {
    AfterCall *call = Tcl_Alloc(sizeof(*call));
    *call = (AfterCall){.state = state, .script = script};
    Tcl_IncrRefCount(script);
    return call;
}

static void ReportBackgroundError(Tcl_Interp *interp, Tcl_Obj *message) {
    CommandEntry *command = NULL;
    if (Xtl_CommandLookup(interp, "::bgerror", &command) == TCL_OK && command) {
        Tcl_Obj *name = Tcl_NewStringObj("::bgerror", -1);
        Tcl_IncrRefCount(name);
        Tcl_Obj *args[] = {name, message};
        int status = Tcl_EvalObjv(interp, 2, args, TCL_EVAL_GLOBAL | TCL_EVAL_NOERR);
        Tcl_DecrRefCount(name);
        if (status == TCL_OK || status == TCL_BREAK) return;
        fprintf(stderr, "bgerror failed to handle background error: %s\n",
                Tcl_GetStringResult(interp));
    }
    fprintf(stderr, "%s\n", Tcl_GetString(message));
}

static void QueueBackgroundError(Tcl_Interp *interp, int status) {
    if (status == TCL_BREAK || status == TCL_CONTINUE) {
        Xtl_SetError(interp, "invoked \"%s\" outside of a loop",
                     status == TCL_BREAK ? "break" : "continue");
    } else if (status != TCL_ERROR) {
        Xtl_SetError(interp, "command returned bad code: %d", status);
    }
    AfterState *state = GetAfterState(interp, 1);
    AfterCall *call = NewAfter(state, Tcl_GetObjResult(interp));
    call->next = state->pending;
    state->pending = call;
    Tcl_DoWhenIdle(RunAfter, call);
}

static void RunAfter(void *data) {
    AfterCall *call = data;
    Tcl_Interp *interp = call->state->interp;
    AfterCall **slot = &call->state->pending;
    while (*slot != call) slot = &(*slot)->next;
    *slot = call->next;

    /* Callbacks can enter update again or arrange for interpreter deletion. */
    Tcl_Preserve(interp);
    if (!Tcl_InterpDeleted(interp)) {
        Tcl_InterpState state = Tcl_SaveInterpState(interp, TCL_OK);
        if (*call->id) {
            int status = Tcl_EvalObjEx(interp, call->script, TCL_EVAL_GLOBAL | TCL_EVAL_NOERR);
            if (status != TCL_OK && !Tcl_InterpDeleted(interp))
                QueueBackgroundError(interp, status);
        } else {
            ReportBackgroundError(interp, call->script);
        }
        if (state) Tcl_RestoreInterpState(interp, state);
    }
    FreeAfter(call);
    Tcl_Release(interp);
}

static int AfterInfo(Tcl_Interp *interp, int objc, Tcl_Obj *const *objv) {
    if (objc > 3) {
        Tcl_WrongNumArgs(interp, 2, objv, "?id?");
        return TCL_ERROR;
    }
    AfterState *state = GetAfterState(interp, 0);
    AfterCall *first = state ? state->pending : NULL;
    if (objc == 3) {
        Tcl_Size length;
        const char *id = Tcl_GetStringFromObj(objv[2], &length);
        for (AfterCall *call = first; call; call = call->next) {
            if (!*call->id || strlen(call->id) != (size_t)length ||
                memcmp(call->id, id, (size_t)length) != 0) continue;
            Tcl_Obj *args[] = {call->script, Tcl_NewStringObj(call->timer ? "timer" : "idle", -1)};
            Tcl_IncrRefCount(args[1]);
            Tcl_Obj *result = Tcl_NewListObj(2, args);
            Tcl_DecrRefCount(args[1]);
            if (!result) return Xtl_SetError(interp, "could not allocate event information");
            Tcl_SetObjResult(interp, result);
            return TCL_OK;
        }
        Tcl_SetErrorCode(interp, "TCL", "LOOKUP", "EVENT", id, NULL);
        return Xtl_SetError(interp, "event \"%s\" doesn't exist", id);
    }
    Tcl_DString result;
    Tcl_DStringInit(&result);
    for (AfterCall *call = first; call; call = call->next) {
        if (*call->id) Tcl_DStringAppendElement(&result, call->id);
    }
    Tcl_DStringResult(interp, &result);
    return TCL_OK;
}

static int AfterCancel(Tcl_Interp *interp, int objc, Tcl_Obj *const *objv) {
    if (objc < 3) {
        Tcl_WrongNumArgs(interp, 2, objv, "id|script ?script ...?");
        return TCL_ERROR;
    }
    AfterState *state = GetAfterState(interp, 0);
    if (!state) return TCL_OK;

    Tcl_Obj *needle = objc == 3 ? objv[2] : Tcl_ConcatObj(objc - 2, objv + 2);
    Tcl_IncrRefCount(needle);
    Tcl_Size length;
    const char *bytes = Tcl_GetStringFromObj(needle, &length);
    AfterCall **match = NULL;
    for (AfterCall **slot = &state->pending; *slot; slot = &(*slot)->next) {
        AfterCall *call = *slot;
        if (!*call->id) continue;
        Tcl_Size script_length;
        const char *script = Tcl_GetStringFromObj(call->script, &script_length);
        if (length == script_length && memcmp(bytes, script, (size_t)length) == 0) {
            match = slot;
            break;
        }
        if ((size_t)length == strlen(call->id) && memcmp(bytes, call->id, (size_t)length) == 0)
            match = slot;
    }
    if (match) {
        AfterCall *call = *match;
        *match = call->next;
        CancelAfter(call);
    }
    Tcl_DecrRefCount(needle);
    return TCL_OK;
}

static int TimerOverflow(Tcl_Interp *interp) {
    Tcl_SetErrorCode(interp, "TCL", "TIME", "OVERFLOW", NULL);
    return Xtl_SetError(interp, "time too far away");
}

static int ScheduleAfter(Tcl_Interp *interp, Tcl_Obj *script, long long microseconds, int idle) {
    AfterState *state = GetAfterState(interp, 1);
    AfterCall *call = NewAfter(state, script);
    if (next_after_id == ULLONG_MAX) Tcl_Panic("after event ID space exhausted");
    snprintf(call->id, sizeof(call->id), "after#%llu", next_after_id++);
    if (idle) {
        Tcl_DoWhenIdle(RunAfter, call);
    } else {
        call->timer = Tcl_CreateTimerHandlerMicroSeconds(microseconds, RunAfter, call);
        if (!call->timer) {
            FreeAfter(call);
            return TimerOverflow(interp);
        }
    }
    call->next = state->pending;
    state->pending = call;
    Xtl_SetResultStr(interp, call->id);
    return TCL_OK;
}

static int CmdAfter(void *data, Xtl_Interp *interp, int objc, Tcl_Obj *const *objv) {
    (void)data;
    if (objc < 2) {
        Tcl_WrongNumArgs(interp, 1, objv, "option ?arg ...?");
        return TCL_ERROR;
    }
    Tcl_WideInt milliseconds;
    int idle = 0;
    long long microseconds = 0;
    if (Tcl_GetWideIntFromObj(NULL, objv[1], &milliseconds) == TCL_OK) {
        if (milliseconds > (LLONG_MAX - Tcl_GetMonotonicTime()) / 1000)
            return TimerOverflow(interp);
        if (milliseconds > 0) microseconds = milliseconds * 1000;
        if (objc == 2) {
            Tcl_SleepMicroSeconds(microseconds);
            return TCL_OK;
        }
    } else {
        static const char *const options[] = {"cancel", "idle", "info", NULL};
        enum { CANCEL, IDLE, INFO };
        int index;
        if (Tcl_GetIndexFromObj(NULL, objv[1], options, "argument", 0, &index) != TCL_OK) {
            const char *argument = Tcl_GetString(objv[1]);
            Tcl_SetErrorCode(interp, "TCL", "LOOKUP", "INDEX", "argument", argument, NULL);
            return Xtl_SetError(interp, "bad argument \"%s\": must be cancel, idle, info, or an integer",
                                argument);
        }
        if (index == CANCEL) return AfterCancel(interp, objc, objv);
        if (index == INFO) return AfterInfo(interp, objc, objv);
        idle = 1;
        if (objc == 2) {
            Tcl_WrongNumArgs(interp, 2, objv, "script ?script ...?");
            return TCL_ERROR;
        }
    }
    Tcl_Obj *script = objc == 3 ? objv[2] : Tcl_ConcatObj(objc - 2, objv + 2);
    Tcl_IncrRefCount(script);
    int status = ScheduleAfter(interp, script, microseconds, idle);
    Tcl_DecrRefCount(script);
    return status;
}

static int CmdUpdate(void *data, Xtl_Interp *interp, int objc, Tcl_Obj *const *objv) {
    (void)data;
    static const char *const options[] = {"idletasks", NULL};
    int flags = TCL_DONT_WAIT;
    if (objc == 2) {
        int index;
        if (Tcl_GetIndexFromObj(interp, objv[1], options, "option", 0, &index) != TCL_OK)
            return TCL_ERROR;
        flags |= TCL_IDLE_EVENTS;
    } else if (objc != 1) {
        Tcl_WrongNumArgs(interp, 1, objv, "?idletasks?");
        return TCL_ERROR;
    }
    while (!Tcl_InterpDeleted(interp) && Tcl_DoOneEvent(flags)) {}
    if (Tcl_InterpDeleted(interp))
        return Xtl_SetError(interp, "interpreter deleted during update");
    Tcl_ResetResult(interp);
    return TCL_OK;
}

static void WakeVwait(void *data, Xtl_Interp *interp, const char *name,
                      const char *element, const char *op) {
    (void)interp;
    (void)name;
    (void)element;
    (void)op;
    *(int *)data = 1;
}

static int CmdVwait(void *data, Xtl_Interp *interp, int objc, Tcl_Obj *const *objv) {
    (void)data;
    int first = objc > 1 && strcmp(Tcl_GetString(objv[1]), "--") == 0 ? 2 : 1;
    if (objc == first) return TCL_OK;
    if (objc != first + 1) {
        Tcl_WrongNumArgs(interp, 1, objv, "?--? varName");
        return TCL_ERROR;
    }
    const char *name = Tcl_GetString(objv[first]);
    Tcl_DString absolute;
    Tcl_DStringInit(&absolute);
    if (strncmp(name, "::", 2) != 0) Tcl_DStringAppend(&absolute, "::", 2);
    Tcl_DStringAppend(&absolute, name, -1);

    int done = 0;
    VarEntry *entry = Xtl_EnsureBaseEntry(interp, absolute.string);
    if (!entry) {
        Tcl_DStringFree(&absolute);
        return Xtl_SetError(interp, "can't trace \"%s\": no such variable", name);
    }
    ++entry->holds;
    int status = Xtl_TraceVarC(interp, absolute.string, "wu", WakeVwait, &done);
    if (status == XTL_OK) {
        while (!done && !Tcl_InterpDeleted(interp) && Tcl_DoOneEvent(0)) {}
    }
    if (Xtl_FindVarEntry(interp, absolute.string, 0, NULL) == entry) {
        Xtl_UntraceVarC(interp, absolute.string, "wu", WakeVwait, &done);
    } else {
        /* Lookup can change after an unset, relink, or namespace deletion.
         * Remove our callbacks from the original held slot in that case. */
        for (VarTrace **slot = &entry->traces; *slot;) {
            VarTrace *trace = *slot;
            if (trace->cproc == WakeVwait && trace->clientData == &done) {
                *slot = trace->next;
                dt_free(trace->op);
                dt_free(trace);
            } else {
                slot = &trace->next;
            }
        }
    }
    Xtl_FreeVarEntry(entry);
    Tcl_DStringFree(&absolute);
    if (status != XTL_OK) return Xtl_SetError(interp, "could not trace \"%s\"", name);
    if (Tcl_InterpDeleted(interp))
        return Xtl_SetError(interp, "interpreter deleted during vwait");
    if (!done) {
        Tcl_SetErrorCode(interp, "TCL", "EVENT", "NO_SOURCES", NULL);
        return Xtl_SetError(interp, "can't wait for variable(s)/channel(s): would wait forever");
    }
    Tcl_ResetResult(interp);
    return TCL_OK;
}

int Xtl_EventCmdInit(Xtl_Interp *ip) {
    if (Xtl_CreateObjCommand(ip, "after", CmdAfter, NULL, NULL) != XTL_OK ||
        Xtl_CreateObjCommand(ip, "update", CmdUpdate, NULL, NULL) != XTL_OK)
        return XTL_ERROR;
    return Xtl_CreateObjCommand(ip, "vwait", CmdVwait, NULL, NULL);
}
