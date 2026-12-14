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

static int cmd_info(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)cd;
    static const char *const options[] = {
        "cmdcount", "commands", "complete", "exists", "globals", "locals",
        "patchlevel", "procs", "script", "tclversion", "vars", NULL
    };
    enum { CMDCOUNT, COMMANDS, COMPLETE, EXISTS, GLOBALS, LOCALS,
           PATCHLEVEL, PROCS, SCRIPT, TCLVERSION, VARS };
    if (objc < 2) return Xtl_WrongArgs(ip, "info subcommand ?arg ...?");
    int option;
    if (Tcl_GetIndexFromObj(ip, objv[1], options, "subcommand", 0, &option) != TCL_OK)
        return XTL_ERROR;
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
