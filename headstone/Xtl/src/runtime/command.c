#include "scope.h"
#include <string.h>
CommandEntry *Xtl_CreateCommandEntry(Xtl_Interp *ip, const char *name,
                                    Xtl_CmdProc proc, void *cd, Xtl_CmdDeleteProc del) {
    if (!ip || ip->deleted || !name || !proc) return NULL;
    char *simple = NULL;
    Namespace *ns = Xtl_NsSplitCommand(ip, name, 1, &simple);
    if (!ns) return NULL;
    Tcl_Preserve(ip);
    ip->guardEpoch++;
    CommandEntry *entry = Xtl_NsCreateCommand(ns, simple, proc, cd, del);
    Tcl_Release(ip);
    return entry;
}

int Xtl_CreateObjCommand(Xtl_Interp *ip, const char *name, Xtl_CmdProc proc, void *cd, Xtl_CmdDeleteProc del) {
    return Xtl_CreateCommandEntry(ip, name, proc, cd, del) ? XTL_OK : XTL_ERROR;
}

void Xtl_DestroyCommandEntry(CommandEntry **slot) {
    CommandEntry *entry = *slot;
    *slot = entry->next;
    entry->ns = NULL;
    if (entry->delProc) entry->delProc(entry->clientData);
    dt_free(entry->name);
    dt_free(entry);
}

int Xtl_DeleteCommandEntry(Xtl_Interp *ip, CommandEntry *entry) {
    if (!ip || !entry || !entry->ns) return XTL_ERROR;
    Namespace *root = entry->ns;
    while (root->parent) root = root->parent;
    if (root != ip->globalNs) return XTL_ERROR;
    for (CommandEntry **pp = &entry->ns->commands; *pp; pp = &(*pp)->next) {
        if (*pp == entry) {
            ip->guardEpoch++;
            Tcl_Preserve(ip);
            Xtl_DestroyCommandEntry(pp);
            Tcl_Release(ip);
            return XTL_OK;
        }
    }
    return XTL_ERROR;
}

int Xtl_DeleteCommand(Xtl_Interp *ip, const char *name) {
    if (!ip || !name) return XTL_ERROR;
    char *simple = NULL;
    Namespace *ns = Xtl_NsSplitCommand(ip, name, 0, &simple);
    return ns ? Xtl_DeleteCommandEntry(ip, Xtl_NsFindCommand(ns, simple)) : XTL_ERROR;
}
CommandEntry *Xtl_FindCommand(Xtl_Interp *ip, const char *name){
    CommandEntry *e = NULL;
    Xtl_CommandLookup(ip, name, &e);
    return e;
}

static int cmd_rename(void *cd, Xtl_Interp *ip, int objc,
                      Xtl_Obj *const *objv) {
    (void)cd;
    if (objc != 3) {
        return Xtl_WrongArgs(ip, "rename oldName newName");
    }
    if (Xtl_RenameCommand(ip, objv[1]->bytes, objv[2]->bytes) !=
        XTL_OK) {
        return Xtl_SetError(ip, "can't rename \"%s\": no such command",
                               objv[1]->bytes);
    }
    Xtl_ResetResult(ip);
    return XTL_OK;
}

static int AppendInfoName(Xtl_Obj *list, Namespace *ns, const char *name) {
    if (!ns) return Xtl_ListAppendString(list, name);
    Xtl_Obj *qualified = Xtl_ObjPrintf("%s%s%s", ns->publicInfo.fullName,
                                       ns->parent ? "::" : "", name);
    if (!qualified) return XTL_ERROR;
    int status = Xtl_ListAppendObj(list, qualified);
    Xtl_DecrRefCount(qualified);
    return status;
}

static int InfoCommands(Xtl_Interp *ip, const char *pattern, int procsOnly) {
    char *simple = NULL;
    Namespace *ns = Xtl_NsSplitCommand(ip, pattern, 0, &simple);
    int qualified = strstr(pattern, "::") != NULL;
    Xtl_Obj *list = Xtl_NewListObj();
    if (!list) return Xtl_SetError(ip, "out of memory");
    int status = XTL_OK;
    if (ns) {
        for (CommandEntry *entry = ns->commands; entry; entry = entry->next) {
            if (!Xtl_GlobMatch(simple, entry->name, 0) ||
                (procsOnly && entry->delProc != Xtl_ReleaseProc)) continue;
            status = AppendInfoName(list, qualified ? ns : NULL, entry->name);
            if (status != XTL_OK) break;
        }
    }
    if (status == XTL_OK && !procsOnly && !qualified && ns != ip->globalNs) {
        for (CommandEntry *entry = ip->globalNs->commands; entry; entry = entry->next) {
            if (!Xtl_GlobMatch(simple, entry->name, 0) || Xtl_NsFindCommand(ns, entry->name))
                continue;
            status = AppendInfoName(list, NULL, entry->name);
            if (status != XTL_OK) break;
        }
    }
    if (status == XTL_OK) Xtl_SetObjResult(ip, list);
    Xtl_DecrRefCount(list);
    return status;
}

enum InfoVariableScope { INFO_GLOBALS, INFO_LOCALS, INFO_VARS };

static int InfoVariables(Xtl_Interp *ip, const char *pattern, enum InfoVariableScope scope) {
    Xtl_Obj *list = Xtl_NewListObj();
    if (!list) return Xtl_SetError(ip, "out of memory");
    char *simple = (char *)pattern;
    Namespace *ns = NULL;
    VarEntry *vars = NULL;
    int qualified = strstr(pattern, "::") != NULL;
    if (scope == INFO_GLOBALS) {
        if (strncmp(simple, "::", 2) == 0) simple += 2;
        vars = ip->globalNs->vars;
    } else if (qualified && scope == INFO_VARS) {
        ns = Xtl_NsSplitCommand(ip, pattern, 0, &simple);
        if (ns) vars = ns->vars;
    } else if (ip->frame && ip->frame->proc) {
        vars = ip->frame->vars;
    } else if (scope == INFO_VARS) {
        vars = ip->curNs->vars;
    }
    int status = XTL_OK;
    for (VarEntry *entry = vars; entry; entry = entry->next) {
        if (!(entry->obj || entry->isArray || entry->declared || entry->linkName) ||
            (scope == INFO_LOCALS && entry->linkName) ||
            !Xtl_GlobMatch(simple, entry->name, 0)) continue;
        status = AppendInfoName(list, ns, entry->name);
        if (status != XTL_OK) break;
    }
    if (status == XTL_OK) Xtl_SetObjResult(ip, list);
    Xtl_DecrRefCount(list);
    return status;
}

static int InfoExists(Xtl_Interp *ip, const char *name) {
    Tcl_InterpState saved = Tcl_SaveInterpState(ip, XTL_OK);
    Xtl_Obj *value = Xtl_GetVar2Ex(ip, name, NULL, 0);
    VarEntry *entry = Xtl_FindVarEntry(ip, name, 0, NULL);
    int exists = value || (entry && (entry->obj || entry->isArray));
    if (saved) Tcl_RestoreInterpState(ip, saved);
    return Xtl_IntResult(ip, exists);
}

static int InfoProcedure(Xtl_Interp *ip, int option, int objc, Xtl_Obj *const *objv) {
    /* option: 0=args, 1=body, 2=default */
    if (objc != (option == 2 ? 5 : 3))
        return Xtl_WrongArgs(ip, option == 0 ? "info args procname" :
                                option == 1 ? "info body procname" :
                                              "info default procname arg varname");
    const char *name = Xtl_GetString(objv[2]);
    ProcDef *proc = Xtl_FindProc(ip, name);
    if (!proc) return Xtl_SetError(ip, "\"%s\" isn't a procedure", name);
    if (option == 1) {
        Xtl_SetResultStr(ip, proc->body);
        return XTL_OK;
    }
    Xtl_Obj **formals = NULL;
    int count = 0;
    if (Xtl_SplitList(ip, proc->args, -1, &formals, &count) != XTL_OK)
        return XTL_ERROR;
    Xtl_Obj *result = option == 0 ? Xtl_NewListObj() : NULL;
    int rc = option == 0 && !result ? XTL_ERROR : XTL_OK;
    int found = 0, hasDefault = 0;
    Xtl_Obj *value = NULL;
    for (int i = 0; i < count && rc == XTL_OK; ++i) {
        Xtl_Obj **parts = NULL;
        int n = 0;
        rc = Xtl_SplitList(ip, formals[i]->bytes, formals[i]->length, &parts, &n);
        if (rc == XTL_OK && n) {
            if (option == 0) rc = Xtl_ListAppendObj(result, parts[0]);
            else if (!strcmp(parts[0]->bytes, objv[3]->bytes)) {
                found = 1;
                hasDefault = n == 2;
                value = hasDefault ? Xtl_DuplicateObj(parts[1]) : Xtl_NewStringObj("", 0);
                if (!value) rc = XTL_ERROR;
            }
        }
        Xtl_ReleaseWords(parts, n);
        if (found) break;
    }
    Xtl_ReleaseWords(formals, count);
    if (rc == XTL_OK && option == 0) Xtl_SetObjResult(ip, result);
    if (rc == XTL_OK && option == 2) {
        if (!found)
            rc = Xtl_SetError(ip, "procedure \"%s\" doesn't have an argument \"%s\"",
                              name, objv[3]->bytes);
        else if (Xtl_SetVar2Ex(ip, objv[4]->bytes, NULL, value, XTL_LEAVE_ERR_MSG) != XTL_OK)
            rc = XTL_ERROR;
        else rc = Xtl_IntResult(ip, hasDefault);
    }
    Xtl_DecrRefCount(value);
    Xtl_DecrRefCount(result);
    return rc;
}

static int InfoLevel(Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    if (objc > 3) return Xtl_WrongArgs(ip, "info level ?number?");
    int current = ip->frame ? ip->frame->level : 0;
    if (objc == 2) return Xtl_IntResult(ip, current);
    int number;
    if (Tcl_GetIntFromObj(ip, objv[2], &number) != TCL_OK) return XTL_ERROR;
    long target = number > 0 ? number : (long)current + number;
    CallFrame *frame = ip->frame;
    while (frame && frame->level > target) frame = frame->prev;
    if (target <= 0 || !frame || frame->level != target || !frame->invocation)
        return Xtl_SetError(ip, "bad level \"%s\"", objv[2]->bytes);
    Xtl_SetResultStr(ip, frame->invocation);
    return XTL_OK;
}

static int cmd_info(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)cd;
    static const char *const options[] = {
        "cmdcount", "commands", "complete", "exists", "globals", "locals",
        "patchlevel", "procs", "script", "tclversion", "vars",
#ifndef _WIN32
        "nameofexecutable",
#endif
        "args", "body", "default", "level", "coroutine",
        NULL
    };
    enum { CMDCOUNT, COMMANDS, COMPLETE, EXISTS, GLOBALS, LOCALS,
           PATCHLEVEL, PROCS, SCRIPT, TCLVERSION, VARS,
#ifndef _WIN32
           NAMEOFEXECUTABLE,
#endif
           ARGS, BODY, DEFAULT, LEVEL, COROUTINE };
    if (objc < 2) return Xtl_WrongArgs(ip, "info subcommand ?arg ...?");
    int option;
    if (Tcl_GetIndexFromObj(ip, objv[1], options, "subcommand", 0, &option) != TCL_OK)
        return XTL_ERROR;
    if (option == ARGS || option == BODY || option == DEFAULT)
        return InfoProcedure(ip, option == ARGS ? 0 : option == BODY ? 1 : 2, objc, objv);
    if (option == LEVEL) return InfoLevel(ip, objc, objv);
    if (option == COROUTINE) {
        if (objc != 2) return Xtl_WrongArgs(ip,"info coroutine");
        return Xtl_CoroutineInfo(ip);
    }
    if (option == COMMANDS || option == PROCS || option == GLOBALS ||
        option == LOCALS || option == VARS) {
        if (objc > 3)
            return Xtl_SetError(ip, "wrong # args: should be \"info %s ?pattern?\"", options[option]);
        const char *pattern = objc == 3 ? Xtl_GetString(objv[2]) : "*";
        if (option == COMMANDS || option == PROCS)
            return InfoCommands(ip, pattern, option == PROCS);
        return InfoVariables(ip, pattern, option == GLOBALS ? INFO_GLOBALS
                                         : option == LOCALS ? INFO_LOCALS : INFO_VARS);
    }
    if (option == EXISTS || option == COMPLETE) {
        if (objc != 3)
            return Xtl_WrongArgs(ip, option == EXISTS ? "info exists varName" : "info complete command");
        const char *arg = Xtl_GetString(objv[2]);
        return option == EXISTS ? InfoExists(ip, arg)
                                : Xtl_IntResult(ip, Tcl_CommandComplete(arg));
    }
    if (option == SCRIPT) {
        if (objc > 3) return Xtl_WrongArgs(ip, "info script ?filename?");
        if (objc == 3) {
            Xtl_IncrRefCount(objv[2]);
            Xtl_DecrRefCount(ip->scriptFile);
            ip->scriptFile = objv[2];
        }
        Xtl_SetResultStr(ip, Xtl_GetString(ip->scriptFile));
        return XTL_OK;
    }
    if (objc != 2)
        return Xtl_SetError(ip, "wrong # args: should be \"info %s\"", options[option]);
    if (option == CMDCOUNT) return Xtl_IntResult(ip, ip->cmdCount);
#ifndef _WIN32
    if (option == NAMEOFEXECUTABLE) {
        const char *path = Tcl_GetNameOfExecutable();
        Xtl_SetResultStr(ip, path ? path : "");
        return XTL_OK;
    }
#endif
    Xtl_SetResultStr(ip, option == PATCHLEVEL ? TCL_PATCH_LEVEL : TCL_VERSION);
    return XTL_OK;
}

int Xtl_CommandInit(Xtl_Interp *ip) {
    if (Xtl_CreateObjCommand(ip, "rename", cmd_rename, NULL, NULL) !=
        XTL_OK) {
        return XTL_ERROR;
    }
    if (Xtl_CreateObjCommand(ip, "info", cmd_info, NULL, NULL) !=
        XTL_OK) {
        return XTL_ERROR;
    }
    return XTL_OK;
}

/* rename oldName newName: give a command a new name in its own namespace
 * (empty newName deletes it). Both spellings move the guard epoch so
 * compiled traces fail closed. */
int Xtl_RenameCommand(Xtl_Interp *ip, const char *oldName,
                         const char *newName) {
    char *simple = NULL;
    Namespace *ns;
    CommandEntry *found = NULL;
    CommandEntry **pp;
    if (!ip || !oldName || !newName) return XTL_ERROR;
    if (newName[0] == '\0') {
        return Xtl_DeleteCommand(ip, oldName);
    }
    ns = Xtl_NsSplitCommand(ip, oldName, 0, &simple);
    if (!ns) return XTL_ERROR;
    for (pp = &ns->commands; *pp; pp = &(*pp)->next) {
        if (strcmp((*pp)->name, simple) == 0) {
            found = *pp;
            *pp = found->next;
            break;
        }
    }
    if (!found) return XTL_ERROR;
    {
        char *dstSimple = NULL;
        Namespace *dstNs = Xtl_NsSplitCommand(ip, newName, 1, &dstSimple);
        if (!dstNs) {
            found->next = ns->commands;
            ns->commands = found;
            return XTL_ERROR;
        }
        if (Xtl_NsFindCommand(dstNs, dstSimple)) {
            /* Target exists: restore and report (Tcl compatibility). */
            found->next = ns->commands;
            ns->commands = found;
            return XTL_ERROR;
        }
        char *replacement = dt_strdup(dstSimple);
        if (!replacement) {
            found->next = ns->commands;
            ns->commands = found;
            return XTL_ERROR;
        }
        dt_free(found->name);
        found->name = replacement;
        found->ns = dstNs;
        found->version++;
        found->next = dstNs->commands;
        dstNs->commands = found;
        ip->guardEpoch++;
        return XTL_OK;
    }
}
