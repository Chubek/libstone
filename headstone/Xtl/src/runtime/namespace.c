#include "scope.h"

/* A run of two or more colons is a namespace separator. */
static const char *Separator(const char *name, const char **tail) {
    const char *last = NULL;
    *tail = name;
    const char *pos = strstr(name, "::");
    while (pos) {
        last = pos;
        pos += 2;
        while (*pos == ':') ++pos;
        *tail = pos;
        pos = strstr(pos, "::");
    }
    return last;
}

char *Xtl_NamespaceName(Namespace *ns) {
    return dt_strdup(ns->publicInfo.fullName);
}

Namespace *Xtl_NsNew(Namespace *parent, const char *name) {
    Namespace *ns = (Namespace *)dt_calloc(1, sizeof(*ns));
    if (!ns) return NULL;
    ns->name = dt_strdup(name ? name : "");
    const char *prefix = parent ? parent->publicInfo.fullName : "";
    const char *separator = parent && !parent->parent ? "" : "::";
    size_t fullLength = strlen(prefix) + strlen(separator) + strlen(name ? name : "");
    ns->publicInfo.fullName = dt_malloc(fullLength + 1);
    if (!ns->name || !ns->publicInfo.fullName) {
        dt_free(ns->name);
        dt_free(ns->publicInfo.fullName);
        dt_free(ns);
        return NULL;
    }
    snprintf(ns->publicInfo.fullName, fullLength + 1, "%s%s%s", prefix, separator, ns->name);
    ns->publicInfo.name = ns->name;
    ns->publicInfo.parentPtr = parent ? &parent->publicInfo : NULL;
    ns->parent = parent;
    if (parent) {
        ns->nextSibling = parent->firstChild;
        parent->firstChild = ns;
    }
    return ns;
}

int Xtl_NsInit(Xtl_Interp *ip) {
    ip->globalNs = Xtl_NsNew(NULL, "");
    if (!ip->globalNs) return XTL_ERROR;
    ip->curNs = ip->globalNs;
    return XTL_OK;
}

static void FreeTraces(VarTrace *t) {
    while (t) { VarTrace *n = t->next; dt_free(t->op); dt_free(t->procName); dt_free(t); t = n; }
}

void Xtl_FreeVarEntry(VarEntry *ve) {
    if (--ve->holds) return;
    while (ve->elements) {
        VarEntry *element = ve->elements;
        ve->elements = element->next;
        Xtl_FreeVarEntry(element);
    }
    Xtl_DecrRefCount(ve->obj);
    dt_free(ve->name);
    dt_free(ve->linkName);
    FreeTraces(ve->traces);
    dt_free(ve);
}

void Xtl_NsFree(Namespace *ns) {
    if (!ns) return;
    while (ns->firstChild) {
        Namespace *child = ns->firstChild;
        ns->firstChild = child->nextSibling;
        Xtl_NsFree(child);
    }
    while (ns->commands) Xtl_DestroyCommandEntry(&ns->commands);
    while (ns->aliases) {
        Xtl_Alias *a = ns->aliases;
        ns->aliases = a->next;
        dt_free(a->name); dt_free(a->target); dt_free(a);
    }
    if (ns->publicInfo.deleteProc)
        ns->publicInfo.deleteProc(ns->publicInfo.clientData);
    for (VarEntry *v = ns->vars; v;) { VarEntry *n = v->next; Xtl_FreeVarEntry(v); v = n; }
    dt_free(ns->publicInfo.fullName);
    dt_free(ns->name);
    dt_free(ns);
}

Namespace *Xtl_NsResolve(Xtl_Interp *ip, const char *path, int create) {
    if (!path || !*path) return ip->curNs;
    Namespace *cur = ip->curNs;
    const char *p = path;
    if (p[0] == ':' && p[1] == ':') {
        cur = ip->globalNs;
        while (*p == ':') ++p;
    }
    while (*p) {
        const char *start = p;
        while (*p && !(p[0] == ':' && p[1] == ':')) p++;
        size_t n = (size_t)(p - start);
        Namespace *child = NULL;
        for (Namespace *c = cur->firstChild; c; c = c->nextSibling) {
            if (strlen(c->name) == n && memcmp(c->name, start, n) == 0) {
                child = c;
                break;
            }
        }
        if (!child) {
            if (!create) return NULL;
            char *name = dt_strndup(start, n);
            if (!name) return NULL;
            child = Xtl_NsNew(cur, name);
            dt_free(name);
            if (!child) return NULL;
        }
        cur = child;
        if (*p) while (*p == ':') ++p;
    }
    return cur;
}

/* split "a::b::c" -> parent namespace containing command/var "c" */
Namespace *Xtl_NsSplitCommand(Xtl_Interp *ip, const char *name, int create, char **simpleName) {
    const char *tail;
    const char *last = Separator(name, &tail);
    if (!last) {
        *simpleName = (char *)name;
        return ip->curNs;
    }
    size_t nsLen = (size_t)(last - name);
    char *nspath = dt_strndup(name, nsLen);
    if (!nspath) return NULL;
    Namespace *ns = nsLen == 0 ? ip->globalNs : Xtl_NsResolve(ip, nspath, create);
    dt_free(nspath);
    if (!ns) return NULL;
    *simpleName = (char *)tail;
    return ns;
}

CommandEntry *Xtl_NsFindCommand(Namespace *ns, const char *simple) {
    for (CommandEntry *e = ns->commands; e; e = e->next)
        if (strcmp(e->name, simple) == 0) return e;
    return NULL;
}

CommandEntry *Xtl_NsCreateCommand(Namespace *ns, const char *name, Xtl_CmdProc proc, void *cd, Xtl_CmdDeleteProc del) {
    CommandEntry **slot = &ns->commands;
    while (*slot && strcmp((*slot)->name, name) != 0) slot = &(*slot)->next;
    CommandEntry *previous = *slot;
    if (previous && previous->proc == proc && previous->clientData == cd) {
        previous->delProc = del;
        previous->version++;
        return previous;
    }
    CommandEntry *e = (CommandEntry *)dt_calloc(1, sizeof(*e));
    if (!e) return NULL;
    e->name = dt_strdup(name);
    if (!e->name) {
        dt_free(e);
        return NULL;
    }
    e->ns = ns;
    e->proc = proc;
    e->clientData = cd;
    e->delProc = del;
    e->version = previous ? previous->version + 1 : 1;
    if (previous) {
        /* A deletion callback can mutate the namespace or register this name. */
        Xtl_DestroyCommandEntry(slot);
        if (Xtl_NsFindCommand(ns, name)) {
            dt_free(e->name);
            dt_free(e);
            return NULL;
        }
    }
    e->next = ns->commands;
    ns->commands = e;
    return e;
}

static CommandEntry *DirectLookup(Xtl_Interp *ip, const char *name) {
    char *simple = NULL;
    Namespace *ns = Xtl_NsSplitCommand(ip, name, 0, &simple);
    return ns ? Xtl_NsFindCommand(ns, simple) : NULL;
}

int Xtl_CommandLookup(Xtl_Interp *ip, const char *name, CommandEntry **out) {
    *out = DirectLookup(ip, name);
    if (*out) return XTL_OK;
    if (ip->curNs != ip->globalNs && !(name[0] == ':' && name[1] == ':')) {
        Namespace *saved = ip->curNs;
        ip->curNs = ip->globalNs;
        *out = DirectLookup(ip, name);
        ip->curNs = saved;
        if (*out) return XTL_OK;
    }
    char *expanded = NULL;
    int status = Xtl_AliasExpand(ip, name, &expanded);
    if (status == XTL_OK && expanded) *out = DirectLookup(ip, expanded);
    dt_free(expanded);
    return status;
}

static void DisableNamespace(Namespace *ns) {
    ns->deleted = 1;
    for (Namespace *child = ns->firstChild; child; child = child->nextSibling)
        DisableNamespace(child);
    while (ns->commands) Xtl_DestroyCommandEntry(&ns->commands);
}

void Xtl_NsDetach(Xtl_Interp *ip, Namespace *ns) {
    if (!ns || !ns->parent || ns->deleted) return;
    Namespace **link = &ns->parent->firstChild;
    while (*link && *link != ns) link = &(*link)->nextSibling;
    if (!*link) return;
    *link = ns->nextSibling;
    ns->retiredNext = ip->retiredNamespaces;
    ip->retiredNamespaces = ns;
    ++ip->guardEpoch;
    Tcl_Preserve(ip);
    DisableNamespace(ns);
    Tcl_Release(ip);
}

void Xtl_FreeRetiredNamespaces(Xtl_Interp *ip) {
    while (ip->retiredNamespaces) {
        Namespace *ns = ip->retiredNamespaces;
        ip->retiredNamespaces = ns->retiredNext;
        Xtl_NsFree(ns);
    }
}

static Namespace *FindNamespace(Xtl_Interp *ip, const char *name) {
    Namespace *ns = Xtl_NsResolve(ip, name, 0);
    if (ns || ip->curNs == ip->globalNs) return ns;
    Namespace *saved = ip->curNs;
    ip->curNs = ip->globalNs;
    ns = Xtl_NsResolve(ip, name, 0);
    ip->curNs = saved;
    return ns;
}

static int NamespaceError(Xtl_Interp *ip, const char *name) {
    return Xtl_SetError(ip, "unknown namespace \"%s\"", name);
}

static int EvalInNamespace(Xtl_Interp *ip, Namespace *ns, Xtl_Obj *script,
                           int objc, Xtl_Obj *const *objv) {
    Namespace *savedNs = ip->curNs;
    CallFrame *savedFrame = ip->frame;
    ip->curNs = ns;
    Xtl_PushFrame(ip);
    if (ip->frame == savedFrame) {
        ip->curNs = savedNs;
        return XTL_ERROR;
    }
    Xtl_Obj *invocation = Xtl_ListFromObjs(objc, objv);
    ip->frame->invocation = invocation ? dt_strdup(invocation->bytes) : NULL;
    Xtl_DecrRefCount(invocation);
    int rc = Xtl_EvalObjEx(ip, script, 0);
    Xtl_PopFrame(ip);
    ip->curNs = savedNs;
    return rc;
}

static Xtl_Obj *ScopeScript(Xtl_Obj *body, int count, Xtl_Obj *const *items) {
    if (!count) return Xtl_DuplicateObj(body);
    size_t size = (size_t)body->length + 1;
    for (int i = 0; i < count; ++i) size += 2 * (size_t)items[i]->length + 3;
    char *buffer = dt_malloc(size);
    if (!buffer) return NULL;
    memcpy(buffer, body->bytes, (size_t)body->length);
    char *end = buffer + body->length;
    for (int i = 0; i < count; ++i) {
        *end++ = ' ';
        if (!items[i]->length) {
            *end++ = '{';
            *end++ = '}';
        }
        for (int j = 0; j < items[i]->length; ++j) {
            char ch = items[i]->bytes[j];
            switch (ch) {
            case '\n': *end++ = '\\'; *end++ = 'n'; break;
            case '\r': *end++ = '\\'; *end++ = 'r'; break;
            case '\t': *end++ = '\\'; *end++ = 't'; break;
            case '\v': *end++ = '\\'; *end++ = 'v'; break;
            case '\f': *end++ = '\\'; *end++ = 'f'; break;
            default:
                if (strchr(" \\[]$;{}\"#", ch)) *end++ = '\\';
                *end++ = ch;
            }
        }
    }
    Xtl_Obj *script = Xtl_NewStringObj(buffer, (int)(end - buffer));
    dt_free(buffer);
    return script;
}

static int NamespaceEval(Xtl_Interp *ip, int objc, Xtl_Obj *const *objv, int inscope) {
    if (objc < 4)
        return Xtl_WrongArgs(ip, inscope ? "namespace inscope name arg ?arg ...?" :
                                          "namespace eval name arg ?arg ...?");
    const char *name = objv[2]->bytes;
    Namespace *ns = inscope ? FindNamespace(ip, name) : Xtl_NsResolve(ip, name, 1);
    if (!ns) return NamespaceError(ip, name);
    Xtl_Obj *script = inscope ? ScopeScript(objv[3], objc - 4, objv + 4)
                             : Xtl_ConcatScript(objc - 3, objv + 3);
    if (!script) return XTL_ERROR;
    int rc = EvalInNamespace(ip, ns, script, objc, objv);
    Xtl_DecrRefCount(script);
    return rc;
}

static int NamespaceChildren(Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    if (objc > 4) return Xtl_WrongArgs(ip, "namespace children ?name? ?pattern?");
    Namespace *ns = objc >= 3 ? FindNamespace(ip, objv[2]->bytes) : ip->curNs;
    if (!ns) return NamespaceError(ip, objv[2]->bytes);
    const char *pattern = objc == 4 ? objv[3]->bytes : NULL;
    Xtl_Obj *qualified = NULL;
    if (pattern && (pattern[0] != ':' || pattern[1] != ':')) {
        qualified = Xtl_ObjPrintf("%s%s%s", ns->publicInfo.fullName,
                                  ns->parent ? "::" : "", pattern);
        if (!qualified) return XTL_ERROR;
        pattern = qualified->bytes;
    }
    Xtl_Obj *result = Xtl_NewListObj();
    int rc = result ? XTL_OK : XTL_ERROR;
    for (Namespace *child = ns->firstChild; child && rc == XTL_OK; child = child->nextSibling) {
        if (!pattern || Xtl_GlobMatch(pattern, child->publicInfo.fullName, 0))
            rc = Xtl_ListAppendString(result, child->publicInfo.fullName);
    }
    if (rc == XTL_OK) Xtl_SetObjResult(ip, result);
    Xtl_DecrRefCount(result);
    Xtl_DecrRefCount(qualified);
    return rc;
}

static int NamespaceWhich(Xtl_Interp *ip, int objc, Xtl_Obj *const *objv, int origin) {
    int variable = !origin && objc == 4 && strcmp(objv[2]->bytes, "-variable") == 0;
    if ((origin && objc != 3) ||
        (!origin && (objc < 3 || objc > 4 ||
                     (objc == 4 && !variable && strcmp(objv[2]->bytes, "-command") != 0))))
        return Xtl_WrongArgs(ip, origin ? "namespace origin command" :
                                          "namespace which ?-command? ?-variable? name");
    const char *name = objv[objc - 1]->bytes;
    Namespace *ns = NULL;
    const char *simple = NULL;
    if (variable) {
        char *local = NULL;
        ns = Xtl_NsSplitCommand(ip, name, 0, &local);
        simple = local;
        for (int pass = 0; ns && pass < 2; ++pass) {
            VarEntry *entry = ns->vars;
            while (entry && strcmp(entry->name, simple) != 0) entry = entry->next;
            if (entry) break;
            ns = pass == 0 && simple == name ? ip->globalNs : NULL;
        }
    } else {
        CommandEntry *entry = NULL;
        Xtl_CommandLookup(ip, name, &entry);
        if (entry) {
            ns = entry->ns;
            simple = entry->name;
        }
    }
    if (!ns) {
        if (origin) return Xtl_SetError(ip, "invalid command name \"%s\"", name);
        Xtl_ResetResult(ip);
        return XTL_OK;
    }
    Xtl_Obj *result = Xtl_ObjPrintf("%s%s%s", ns->publicInfo.fullName, ns->parent ? "::" : "", simple);
    if (!result) return XTL_ERROR;
    Xtl_SetObjResult(ip, result);
    Xtl_DecrRefCount(result);
    return XTL_OK;
}

static int CmdNamespace(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)data;
    if (objc < 2) return Xtl_WrongArgs(ip, "namespace subcommand ?arg ...?");
    const char *sub = objv[1]->bytes;
    const char *name = objc >= 3 ? objv[2]->bytes : "";
    if (strcmp(sub, "eval") == 0 || strcmp(sub, "inscope") == 0)
        return NamespaceEval(ip, objc, objv, *sub == 'i');
    if (strcmp(sub, "children") == 0) return NamespaceChildren(ip, objc, objv);
    if (strcmp(sub, "which") == 0 || strcmp(sub, "origin") == 0)
        return NamespaceWhich(ip, objc, objv, *sub == 'o');
    if (strcmp(sub, "current") == 0) {
        if (objc != 2) return Xtl_WrongArgs(ip, "namespace current");
        Xtl_SetResultStr(ip, ip->curNs->publicInfo.fullName);
    } else if (strcmp(sub, "parent") == 0) {
        if (objc > 3) return Xtl_WrongArgs(ip, "namespace parent ?name?");
        Namespace *ns = objc == 3 ? FindNamespace(ip, name) : ip->curNs;
        if (!ns) return NamespaceError(ip, name);
        Xtl_SetResultStr(ip, ns->parent ? ns->parent->publicInfo.fullName : "");
    } else if (strcmp(sub, "exists") == 0) {
        if (objc != 3) return Xtl_WrongArgs(ip, "namespace exists name");
        return Xtl_IntResult(ip, FindNamespace(ip, name) != NULL);
    } else if (strcmp(sub, "qualifiers") == 0 || strcmp(sub, "tail") == 0) {
        if (objc != 3) return Xtl_WrongArgs(ip, *sub == 'q' ? "namespace qualifiers string" : "namespace tail string");
        const char *tail;
        const char *separator = Separator(name, &tail);
        if (*sub == 't') Xtl_SetResultStr(ip, tail);
        else {
            Xtl_Obj *value = Xtl_NewStringObj(name, separator ? (int)(separator - name) : 0);
            if (!value) return XTL_ERROR;
            Xtl_SetObjResult(ip, value);
            Xtl_DecrRefCount(value);
        }
    } else if (strcmp(sub, "delete") == 0) {
        for (int i = 2; i < objc; ++i)
            if (!FindNamespace(ip, objv[i]->bytes)) return NamespaceError(ip, objv[i]->bytes);
        for (int i = 2; i < objc; ++i)
            Xtl_NsDetach(ip, FindNamespace(ip, objv[i]->bytes));
        Xtl_ResetResult(ip);
    } else if (strcmp(sub, "upvar") == 0) {
        if (objc < 5 || objc % 2 == 0)
            return Xtl_WrongArgs(ip, "namespace upvar ns otherVar myVar ?otherVar myVar ...?");
        Namespace *ns = FindNamespace(ip, name);
        if (!ns) return NamespaceError(ip, name);
        for (int i = 3; i < objc; i += 2)
            if (Xtl_LinkVar(ip, NULL, ns, objv[i]->bytes, objv[i + 1]->bytes) != XTL_OK) return XTL_ERROR;
        Xtl_ResetResult(ip);
    } else if (strcmp(sub, "code") == 0) {
        if (objc != 3) return Xtl_WrongArgs(ip, "namespace code arg");
        if (strncmp(name, "::namespace inscope ", sizeof("::namespace inscope ") - 1) == 0) {
            Xtl_SetObjResult(ip, objv[2]);
            return XTL_OK;
        }
        Xtl_Obj *prefix = Xtl_NewListObj();
        int rc = Xtl_ListAppendString(prefix, "::namespace");
        if (rc == XTL_OK) rc = Xtl_ListAppendString(prefix, "inscope");
        if (rc == XTL_OK) rc = Xtl_ListAppendString(prefix, ip->curNs->publicInfo.fullName);
        if (rc == XTL_OK) rc = Xtl_ListAppendObj(prefix, objv[2]);
        if (rc == XTL_OK) Xtl_SetObjResult(ip, prefix);
        Xtl_DecrRefCount(prefix);
        return rc;
    } else {
        return Xtl_SetError(ip, "bad namespace subcommand \"%s\"", sub);
    }
    return XTL_OK;
}

int Xtl_NamespaceCmdInit(Xtl_Interp *ip) {
    return Xtl_CreateObjCommand(ip, "namespace", CmdNamespace, NULL, NULL);
}
