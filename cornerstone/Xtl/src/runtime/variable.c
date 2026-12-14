#include "scope.h"
#include <regex.h>

enum { VAR_MISSING, VAR_NO_ELEMENT, VAR_NOT_ARRAY, VAR_IS_ARRAY, VAR_BAD_PARENT };

typedef struct {
    VarEntry **head;
    VarEntry *entry;
    VarEntry *base;
    CallFrame *frame;
    Namespace *ns;
    int error;
} VarRef;

int Xtl_ParseVarName(const char *name, char **part1, char **part2) {
    *part1 = *part2 = NULL;
    if (!name) return XTL_ERROR;
    const char *open = strchr(name, '(');
    size_t length = strlen(name);
    if (!open || name[length - 1] != ')') {
        *part1 = dt_strdup(name);
        return *part1 ? XTL_OK : XTL_ERROR;
    }
    *part1 = dt_strndup(name, (size_t)(open - name));
    *part2 = dt_strndup(open + 1, (size_t)(name + length - open - 2));
    if (*part1 && *part2) return XTL_OK;
    dt_free(*part1);
    dt_free(*part2);
    *part1 = *part2 = NULL;
    return XTL_ERROR;
}

static VarEntry *EntryInList(VarEntry **head, const char *name, int create) {
    for (VarEntry *entry = *head; entry; entry = entry->next)
        if (strcmp(entry->name, name) == 0) return entry;
    if (!create) return NULL;
    VarEntry *entry = dt_calloc(1, sizeof(*entry));
    if (!entry) return NULL;
    entry->name = dt_strdup(name);
    if (!entry->name) {
        dt_free(entry);
        return NULL;
    }
    entry->holds = 1;
    entry->next = *head;
    *head = entry;
    return entry;
}

/* Find the variable slot. Undefined slots can still carry a link or traces.
 * Names falling back to the global namespace do so only in namespace
 * contexts, and only for reads. */
static VarRef Resolve(Xtl_Interp *ip, CallFrame *frame, Namespace *ns,
                      const char *name, const char *element, int create,
                      int fallback, const VarEntry *avoid, int depth) {
    VarRef ref = { .ns = ns, .error = VAR_MISSING };
    if (depth > 256) return ref;
    if (ns->deleted && ns != ip->curNs && !frame) return ref;
    if (strstr(name, "::")) {
        char *simple = NULL;
        ref.ns = Xtl_NsSplitCommand(ip, name, 0, &simple);
        if (!ref.ns) {
            ref.error = VAR_BAD_PARENT;
            return ref;
        }
        name = simple;
        frame = NULL;
    }
    ref.frame = frame;
    ref.head = frame && frame->proc ? &frame->vars : &ref.ns->vars;
    ref.entry = EntryInList(ref.head, name, create);
    if (!ref.entry && fallback && !frame && ref.ns != ip->globalNs) {
        ref.ns = ip->globalNs;
        ref.head = &ref.ns->vars;
        ref.entry = EntryInList(ref.head, name, 0);
    }
    if (!ref.entry || ref.entry == avoid) return ref;
    if (ref.entry->linkName) {
        VarEntry *link = ref.entry;
        char *target = NULL, *index = NULL;
        if (Xtl_ParseVarName(link->linkName, &target, &index) != XTL_OK) {
            ref.entry = NULL;
            return ref;
        }
        if (index && element) {
            dt_free(target);
            dt_free(index);
            ref.entry = NULL;
            ref.error = VAR_NOT_ARRAY;
            return ref;
        }
        Namespace *saved = ip->curNs;
        ip->curNs = link->linkNs;
        if (link->linkNs->deleted && link->linkNs != saved && !link->linkFrame) {
            ref.entry = NULL;
        } else {
            ref = Resolve(ip, link->linkFrame, link->linkNs, target,
                          index ? index : element, create, 0, avoid, depth + 1);
        }
        ip->curNs = saved;
        dt_free(target);
        dt_free(index);
    } else if (element) {
        ref.base = ref.entry;
        if (ref.base->obj && !ref.base->isArray) {
            ref.entry = NULL;
            ref.error = VAR_NOT_ARRAY;
        } else {
            ref.error = ref.base->isArray ? VAR_NO_ELEMENT : VAR_MISSING;
            ref.head = &ref.base->elements;
            ref.entry = EntryInList(ref.head, element, create);
        }
    } else if (ref.entry->isArray) {
        ref.error = VAR_IS_ARRAY;
    }
    return ref;
}

static VarRef Lookup(Xtl_Interp *ip, const char *name, const char *element,
                     int create, int read, int flags) {
    int global = (flags & XTL_GLOBAL_ONLY) && !(flags & TCL_NAMESPACE_ONLY);
    if (global && name[0] == ':' && name[1] == ':') global = 0;
    Namespace *saved = ip->curNs;
    if (global) ip->curNs = ip->globalNs;
    CallFrame *frame = (global || (flags & TCL_NAMESPACE_ONLY)) ? NULL : ip->frame;
    if (frame && !frame->proc) frame = NULL;
    VarRef ref = Resolve(ip, frame, ip->curNs, name, element, create,
                         read && !(flags & (TCL_GLOBAL_ONLY | TCL_NAMESPACE_ONLY)) &&
                         !strstr(name, "::"), NULL, 0);
    ip->curNs = saved;
    return ref;
}

static int VarError(Xtl_Interp *ip, const char *operation, const char *name,
                    const char *element, int error, int flags) {
    if (flags & XTL_LEAVE_ERR_MSG) {
        static const char *const messages[] = {
            "no such variable", "no such element in array", "variable isn't array",
            "variable is array", "parent namespace doesn't exist"
        };
        if (element)
            Xtl_SetError(ip, "can't %s \"%s(%s)\": %s", operation, name,
                         element, messages[error]);
        else
            Xtl_SetError(ip, "can't %s \"%s\": %s", operation, name, messages[error]);
    }
    return XTL_ERROR;
}

VarEntry *Xtl_FindVarEntry(Xtl_Interp *ip, const char *name, int create,
                          VarEntry **baseOut) {
    char *part1, *part2;
    if (baseOut) *baseOut = NULL;
    if (Xtl_ParseVarName(name, &part1, &part2) != XTL_OK) return NULL;
    VarRef ref = Lookup(ip, part1, part2, create, 0, 0);
    dt_free(part1);
    dt_free(part2);
    if (baseOut) *baseOut = ref.base;
    return ref.entry;
}

VarEntry *Xtl_EnsureBaseEntry(Xtl_Interp *ip, const char *name) {
    return Xtl_FindVarEntry(ip, name, 1, NULL);
}

Xtl_Obj *Xtl_GetVar2Ex(Xtl_Interp *ip, const char *name, const char *element,
                      int flags) {
    if (!ip || !name) return NULL;
    char *part1 = NULL, *part2 = NULL;
    if (!element && Xtl_ParseVarName(name, &part1, &part2) != XTL_OK) return NULL;
    if (part1) {
        name = part1;
        element = part2;
    }
    VarRef ref = Lookup(ip, name, element, 0, 1, flags);
    Xtl_Obj *result = NULL;
    if (Xtl_VarTraceDispatch(ip, ref.entry, ref.base, "read", name,
                             element ? element : (ref.base && ref.entry ? ref.entry->name : NULL)) == XTL_OK) {
        ref = Lookup(ip, name, element, 0, 1, flags);
        result = ref.entry && !ref.entry->isArray ? ref.entry->obj : NULL;
        if (!result && ref.base && ref.base->isArray) result = ref.base->obj;
        if (!result) VarError(ip, "read", name, element, ref.error, flags);
    }
    dt_free(part1);
    dt_free(part2);
    return result;
}

Xtl_Obj *Xtl_GetVarForAppend(Xtl_Interp *ip, const char *name, const char *element, int flags) {
    char *part1 = NULL, *part2 = NULL;
    if (!element && Xtl_ParseVarName(name, &part1, &part2) != XTL_OK) return NULL;
    VarRef ref = Lookup(ip, part1 ? part1 : name, part1 ? part2 : element, 0, 0, flags);
    Xtl_Obj *value = ref.entry && !ref.entry->isArray ? ref.entry->obj : NULL;
    dt_free(part1);
    dt_free(part2);
    return value;
}

int Xtl_SetVarResult(Xtl_Interp *ip, const char *name, const char *element,
                     Xtl_Obj *obj, int flags, Xtl_Obj **result) {
    if (!ip || !name || !obj) return XTL_ERROR;
    char *part1 = NULL, *part2 = NULL;
    if (!element && Xtl_ParseVarName(name, &part1, &part2) != XTL_OK) return XTL_ERROR;
    if (part1) {
        name = part1;
        element = part2;
    }
    VarRef ref = Lookup(ip, name, element, 1, 0, flags);
    int status;
    if (!ref.entry || ref.entry->isArray) {
        status = VarError(ip, "set", name, element, ref.error, flags);
    } else {
        if (ref.base) ref.base->isArray = 1;
        Xtl_IncrRefCount(obj);
        Xtl_DecrRefCount(ref.entry->obj);
        ref.entry->obj = obj;
        if (!ref.frame && ref.ns == ip->globalNs) Xtl_BumpVarEpoch(ip);
        status = Xtl_VarTraceDispatch(ip, ref.entry, ref.base, "write", name,
                     element ? element : (ref.base ? ref.entry->name : NULL));
        if (result && status == XTL_OK) {
            ref = Lookup(ip, name, element, 0, 0, flags);
            *result = ref.entry && ref.entry->obj ? ref.entry->obj : Xtl_GetObjResult(ip);
        }
    }
    dt_free(part1);
    dt_free(part2);
    return status;
}

int Xtl_SetVar2Ex(Xtl_Interp *ip, const char *name, const char *element,
                  Xtl_Obj *obj, int flags) {
    return Xtl_SetVarResult(ip, name, element, obj, flags, NULL);
}

static void Unlink(VarEntry **head, VarEntry *entry) {
    while (*head && *head != entry) head = &(*head)->next;
    if (*head) *head = entry->next;
    entry->next = NULL;
}

static void UnsetEntry(Xtl_Interp *ip, VarEntry *entry, VarEntry *base,
                       const char *name, const char *element) {
    Xtl_VarTraceDispatch(ip, entry, base, "unset", name, element);
    for (VarEntry *item = entry->elements; item; item = item->next)
        Xtl_VarTraceDispatch(ip, item, NULL, "unset", name, item->name);
    Xtl_FreeVarEntry(entry);
}

static int Unset(Xtl_Interp *ip, const char *name, const char *element, int flags) {
    VarRef ref = Lookup(ip, name, element, 0, 0, flags);
    if (!ref.entry) return VarError(ip, "unset", name, element, ref.error, flags);
    int exists = ref.entry->obj || ref.entry->isArray;
    Unlink(ref.head, ref.entry);
    if (!ref.frame && ref.ns == ip->globalNs) Xtl_BumpVarEpoch(ip);
    UnsetEntry(ip, ref.entry, ref.base, name,
               element ? element : (ref.base ? ref.entry->name : NULL));
    return exists ? XTL_OK : VarError(ip, "unset", name, element, ref.error, flags);
}

int Xtl_UnsetVar2(Xtl_Interp *ip, const char *name, const char *element, int flags) {
    if (!ip || !name) return XTL_ERROR;
    if (element) return Unset(ip, name, element, flags);
    char *part1, *part2;
    if (Xtl_ParseVarName(name, &part1, &part2) != XTL_OK) return XTL_ERROR;
    int status = Unset(ip, part1, part2, flags);
    dt_free(part1);
    dt_free(part2);
    return status;
}

int Xtl_UnsetVar(Xtl_Interp *ip, const char *name, int flags) {
    return Xtl_UnsetVar2(ip, name, NULL, flags);
}

int Xtl_LinkVar(Xtl_Interp *ip, CallFrame *frame, Namespace *ns,
                const char *target, const char *local) {
    char *part1, *part2;
    if (Xtl_ParseVarName(local, &part1, &part2) != XTL_OK) return XTL_ERROR;
    int valid = !part2 && !strstr(part1, "::");
    dt_free(part1);
    dt_free(part2);
    if (!valid) return Xtl_SetError(ip, "bad variable name \"%s\"", local);
    VarEntry **head = ip->frame && ip->frame->proc ? &ip->frame->vars : &ip->curNs->vars;
    VarEntry *link = EntryInList(head, local, 1);
    if (!link) return XTL_ERROR;
    if (link->obj || link->isArray || link->traces)
        return Xtl_SetError(ip, "variable \"%s\" already exists", local);
    if (Xtl_ParseVarName(target, &part1, &part2) != XTL_OK) return XTL_ERROR;
    Namespace *saved = ip->curNs;
    ip->curNs = ns;
    VarRef dest = Resolve(ip, frame, ns, part1, part2, 1, 0, link, 0);
    ip->curNs = saved;
    dt_free(part1);
    dt_free(part2);
    if (dest.entry == link)
        return Xtl_SetError(ip, "can't upvar from variable to itself");
    if (dest.error == VAR_BAD_PARENT || dest.error == VAR_NOT_ARRAY)
        return VarError(ip, "access", target, NULL, dest.error, XTL_LEAVE_ERR_MSG);
    if (dest.frame && (!ip->frame || !ip->frame->proc))
        return Xtl_SetError(ip, "bad variable name \"%s\": can't create namespace variable that refers to procedure variable", local);
    if (!dest.entry) return XTL_ERROR;
    char *copy = NULL;
    if (dest.base) {
        Xtl_Obj *full = Xtl_ObjPrintf("%s(%s)", dest.base->name, dest.entry->name);
        if (full) copy = dt_strdup(full->bytes);
        Xtl_DecrRefCount(full);
    } else {
        copy = dt_strdup(dest.entry->name);
    }
    if (!copy) return XTL_ERROR;
    dt_free(link->linkName);
    link->linkName = copy;
    link->linkFrame = dest.frame;
    link->linkNs = dest.ns;
    return XTL_OK;
}

static int CmdUnset(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)data;
    int flags = XTL_LEAVE_ERR_MSG;
    int i = 1;
    if (i < objc && strcmp(objv[i]->bytes, "-nocomplain") == 0) {
        flags = 0;
        ++i;
    }
    if (i < objc && strcmp(objv[i]->bytes, "--") == 0) ++i;
    for (; i < objc; ++i) {
        if (Xtl_UnsetVar(ip, objv[i]->bytes, flags) != XTL_OK && flags)
            return XTL_ERROR;
    }
    Xtl_ResetResult(ip);
    return XTL_OK;
}

static int CmdGlobal(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)data;
    if (objc < 2) return Xtl_WrongArgs(ip, "global varName ?varName ...?");
    if (ip->frame && ip->frame->proc) {
        for (int i = 1; i < objc; ++i) {
            const char *name = objv[i]->bytes, *tail = name;
            for (const char *p = strstr(name, "::"); p; p = strstr(p + 2, "::"))
                tail = p + 2;
            if (Xtl_LinkVar(ip, NULL, ip->globalNs, name, tail) != XTL_OK) return XTL_ERROR;
        }
    }
    Xtl_ResetResult(ip);
    return XTL_OK;
}

static int CmdVariable(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)data;
    if (objc < 2) return Xtl_WrongArgs(ip, "variable name ?value? ?name value ...?");
    for (int i = 1; i < objc; i += 2) {
        const char *name = objv[i]->bytes;
        char *part1, *part2;
        if (Xtl_ParseVarName(name, &part1, &part2) != XTL_OK) return XTL_ERROR;
        int element = part2 != NULL;
        dt_free(part1);
        dt_free(part2);
        if (element) return Xtl_SetError(ip, "can't define \"%s\": name refers to an element in an array", name);
        char *simple = NULL;
        Namespace *ns = Xtl_NsSplitCommand(ip, name, 0, &simple);
        if (!ns) return VarError(ip, "define", name, NULL, VAR_BAD_PARENT, XTL_LEAVE_ERR_MSG);
        if (ip->frame && ip->frame->proc &&
            Xtl_LinkVar(ip, NULL, ns, simple, simple) != XTL_OK) return XTL_ERROR;
        VarEntry *declared = EntryInList(&ns->vars, simple, 1);
        if (!declared) return XTL_ERROR;
        declared->declared = 1;
        if (i + 1 < objc) {
            char *path = Xtl_NamespaceName(ns);
            if (!path) return XTL_ERROR;
            Xtl_Obj *full = Xtl_ObjPrintf("%s%s%s", path, ns->parent ? "::" : "", simple);
            dt_free(path);
            if (!full) return XTL_ERROR;
            int rc = Xtl_SetVar2Ex(ip, full->bytes, NULL, objv[i + 1], XTL_LEAVE_ERR_MSG);
            Xtl_DecrRefCount(full);
            if (rc != XTL_OK) return rc;
        }
    }
    Xtl_ResetResult(ip);
    return XTL_OK;
}

static Xtl_Obj *ArrayNames(VarEntry *entry, const char *pattern,
                           const char *mode, regex_t *regex) {
    Xtl_Obj *list = Xtl_NewListObj();
    if (!list) return NULL;
    for (VarEntry *el = entry && entry->isArray ? entry->elements : NULL; el; el = el->next) {
        if (!el->obj) continue;
        if (pattern) {
            int match = strcmp(mode, "-exact") == 0 ? strcmp(pattern, el->name) == 0 :
                        regex ? regexec(regex, el->name, 0, NULL, 0) == 0 :
                                Xtl_GlobMatch(pattern, el->name, 0);
            if (!match) continue;
        }
        if (Xtl_ListAppendString(list, el->name) != XTL_OK) {
            Xtl_DecrRefCount(list);
            return NULL;
        }
    }
    return list;
}

static int ArrayDefault(Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    if (objc < 4)
        return Xtl_WrongArgs(ip, "array default option arrayName ?value?");
    const char *option = objv[2]->bytes, *name = objv[3]->bytes;
    int set = strcmp(option, "set") == 0;
    int get = strcmp(option, "get") == 0;
    int exists = strcmp(option, "exists") == 0;
    if (!set && !get && !exists && strcmp(option, "unset") != 0)
        return Xtl_SetError(ip, "bad option \"%s\": must be exists, get, set, or unset", option);
    if (objc != (set ? 5 : 4))
        return Xtl_SetError(ip, "wrong # args: should be \"array default %s arrayName%s\"",
                             option, set ? " value" : "");
    VarEntry *entry = Xtl_FindVarEntry(ip, name, 0, NULL);
    if (Xtl_VarTraceDispatch(ip, entry, NULL, "array", name, NULL) != XTL_OK) return XTL_ERROR;
    VarEntry *base = NULL;
    entry = Xtl_FindVarEntry(ip, name, set, &base);
    if (base || (entry && entry->obj && !entry->isArray) || (set && !entry))
        return Xtl_SetError(ip, "\"%s\" isn't an array", name);
    if (exists) return Xtl_IntResult(ip, entry && entry->obj);
    if (get) {
        if (!entry || !entry->obj)
            return Xtl_SetError(ip, "array \"%s\" has no default", name);
        Xtl_SetObjResult(ip, entry->obj);
        return XTL_OK;
    }
    if (entry) {
        Xtl_Obj *value = set ? objv[4] : NULL;
        Xtl_IncrRefCount(value);
        Xtl_DecrRefCount(entry->obj);
        entry->obj = value;
        if (set) entry->isArray = 1;
        VarRef ref = Lookup(ip, name, NULL, 0, 0, 0);
        if (!ref.frame && ref.ns == ip->globalNs) Xtl_BumpVarEpoch(ip);
    }
    Xtl_ResetResult(ip);
    return XTL_OK;
}

static int CmdArray(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)data;
    static const char *const options[] = { "default", "exists", "get", "names", "set", "size", "unset" };
    enum { DEFAULT, EXISTS, GET, NAMES, SET, SIZE, UNSET };
    if (objc < 3) return Xtl_WrongArgs(ip, "array option arrayName ?arg ...?");
    const char *command = objv[1]->bytes, *name = objv[2]->bytes;
    int option = -1;
    size_t length = strlen(command);
    for (int i = 0; length && i < (int)(sizeof(options) / sizeof(*options)); ++i) {
        if (strncmp(command, options[i], length) != 0) continue;
        if (option >= 0) return Xtl_SetError(ip, "ambiguous option \"%s\"", command);
        option = i;
    }
    if (option < 0)
        return Xtl_SetError(ip, "bad option \"%s\": must be default, exists, get, names, set, size, or unset", command);
    if (option == DEFAULT) return ArrayDefault(ip, objc, objv);
    if ((option == EXISTS || option == SIZE) && objc != 3)
        return Xtl_WrongArgs(ip, option == EXISTS ? "array exists arrayName" : "array size arrayName");
    if (option == SET && objc != 4) return Xtl_WrongArgs(ip, "array set arrayName list");
    if (option == NAMES && objc > 5) return Xtl_WrongArgs(ip, "array names arrayName ?mode? ?pattern?");
    if ((option == GET || option == UNSET) && objc > 4)
        return Xtl_WrongArgs(ip, option == GET ? "array get arrayName ?pattern?" : "array unset arrayName ?pattern?");

    VarEntry *entry = Xtl_FindVarEntry(ip, name, 0, NULL);
    if (Xtl_VarTraceDispatch(ip, entry, NULL, "array", name, NULL) != XTL_OK) return XTL_ERROR;
    entry = Xtl_FindVarEntry(ip, name, 0, NULL);
    if (option == EXISTS) return Xtl_IntResult(ip, entry && entry->isArray);
    if (option == SIZE) {
        long count = 0;
        for (VarEntry *el = entry && entry->isArray ? entry->elements : NULL; el; el = el->next)
            if (el->obj) ++count;
        return Xtl_IntResult(ip, count);
    }
    if (option == SET) {
        Xtl_Obj **items = NULL;
        int count = 0;
        if (Xtl_SplitList(ip, objv[3]->bytes, objv[3]->length, &items, &count) != XTL_OK)
            return XTL_ERROR;
        int rc = XTL_OK;
        VarEntry *base = NULL;
        if (count % 2) rc = Xtl_SetError(ip, "list must have an even number of elements");
        else {
            entry = Xtl_FindVarEntry(ip, name, 1, &base);
            if (!entry || (entry->obj && !entry->isArray) || base)
                rc = Xtl_SetError(ip, "can't set \"%s\": variable isn't array", name);
            else {
                if (!entry->isArray) {
                    VarRef ref = Lookup(ip, name, NULL, 0, 0, 0);
                    if (!ref.frame && ref.ns == ip->globalNs) Xtl_BumpVarEpoch(ip);
                }
                entry->isArray = 1;
                for (int i = 0; i < count && rc == XTL_OK; i += 2)
                    rc = Xtl_SetVar2Ex(ip, name, items[i]->bytes, items[i + 1], XTL_LEAVE_ERR_MSG);
            }
        }
        Xtl_ReleaseWords(items, count);
        if (rc == XTL_OK) Xtl_ResetResult(ip);
        return rc;
    }
    if (option == UNSET && objc == 3) {
        if (entry && entry->isArray) Xtl_UnsetVar(ip, name, 0);
        Xtl_ResetResult(ip);
        return XTL_OK;
    }

    const char *mode = objc == 5 ? objv[3]->bytes : "-glob";
    const char *pattern = objc > 3 ? objv[objc - 1]->bytes : NULL;
    regex_t compiled, *regex = NULL;
    if (strcmp(mode, "-regexp") == 0) {
        if (regcomp(&compiled, pattern, REG_EXTENDED | REG_NOSUB) != 0)
            return Xtl_SetError(ip, "couldn't compile regular expression pattern");
        regex = &compiled;
    } else if (strcmp(mode, "-exact") != 0 && strcmp(mode, "-glob") != 0) {
        return Xtl_SetError(ip, "bad mode \"%s\": must be -exact, -glob, or -regexp", mode);
    }
    Xtl_Obj *names = ArrayNames(entry, pattern, mode, regex);
    if (regex) regfree(regex);
    if (!names) return XTL_ERROR;
    if (option == NAMES) {
        Xtl_SetObjResult(ip, names);
        Xtl_DecrRefCount(names);
        return XTL_OK;
    }

    Xtl_Obj **keys = NULL;
    int count = 0;
    int rc = Xtl_SplitList(ip, names->bytes, names->length, &keys, &count);
    Xtl_DecrRefCount(names);
    if (rc != XTL_OK) return rc;
    Xtl_Obj *result = Xtl_NewListObj();
    if (!result) rc = XTL_ERROR;
    for (int i = 0; i < count && rc == XTL_OK; ++i) {
        if (option == UNSET) {
            Unset(ip, name, keys[i]->bytes, 0);
        } else {
            VarRef ref = Lookup(ip, name, keys[i]->bytes, 0, 0, 0);
            if (!ref.entry || !ref.entry->obj) continue;
            Xtl_Obj *value = Xtl_GetVar2Ex(ip, name, keys[i]->bytes, 0);
            if (!value) {
                if (ip->errorMsg[0]) rc = XTL_ERROR;
                continue;
            }
            ref = Lookup(ip, name, keys[i]->bytes, 0, 0, 0);
            if (!ref.entry || !ref.entry->obj) continue;
            rc = Xtl_ListAppendObj(result, keys[i]);
            if (rc == XTL_OK) rc = Xtl_ListAppendObj(result, value);
        }
    }
    if (rc == XTL_OK) Xtl_SetObjResult(ip, result);
    Xtl_DecrRefCount(result);
    Xtl_ReleaseWords(keys, count);
    return rc;
}

int Xtl_VarCmdInit(Xtl_Interp *ip) {
    if (Xtl_CreateObjCommand(ip, "array", CmdArray, NULL, NULL) != XTL_OK ||
        Xtl_CreateObjCommand(ip, "global", CmdGlobal, NULL, NULL) != XTL_OK ||
        Xtl_CreateObjCommand(ip, "variable", CmdVariable, NULL, NULL) != XTL_OK)
        return XTL_ERROR;
    return Xtl_CreateObjCommand(ip, "unset", CmdUnset, NULL, NULL);
}
