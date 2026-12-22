#include "internal.h"
#include "../frontend/syntax.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char *data;
    size_t len;
    size_t cap;
} SubstBuf;

enum {
    SUBST_BACKSLASHES = 1, SUBST_COMMANDS = 2, SUBST_VARIABLES = 4,
    SUBST_ALL = SUBST_BACKSLASHES | SUBST_COMMANDS | SUBST_VARIABLES
};

static void ResetCompletion(Xtl_Interp *ip) {
    Xtl_ClearErrorState(ip);
    ip->errorMsg[0] = '\0';
    Xtl_DecrRefCount(ip->returnOptions);
    ip->returnOptions = NULL;
    ip->returnCode = XTL_OK;
    ip->returnLevel = 0;
}

static int BufPut(Xtl_Interp *ip, SubstBuf *buf, const char *text, size_t len) {
    if (len > (size_t)INT_MAX - buf->len) return Xtl_SetError(ip, "word too large");
    size_t needed = buf->len + len + 1;
    if (needed > buf->cap) {
        size_t cap = buf->cap ? buf->cap * 2 : 32;
        if (cap < needed) cap = needed;
        char *data = dt_realloc(buf->data, cap);
        if (!data) return Xtl_SetError(ip, "out of memory");
        buf->data = data;
        buf->cap = cap;
    }
    memcpy(buf->data + buf->len, text, len);
    buf->len += len;
    buf->data[buf->len] = '\0';
    return XTL_OK;
}

static int SubstSegment(Xtl_Interp *ip, const char *p, const char *end,
                        int line, int flags, int substCommand, SubstBuf *out);

static int SubstVariable(Xtl_Interp *ip, const char *start, const char *end,
                         const char **after, int line, SubstBuf *out) {
    Xtl_VarSpan var;
    const char *error = Xtl_ScanVariable(start, end, &var);
    if (error) return Xtl_SetError(ip, "%s", error);
    *after = var.end;
    if (!var.name) return BufPut(ip, out, "$", 1);

    char *name = dt_strndup(var.name, var.nameLen);
    if (!name) return Xtl_SetError(ip, "out of memory");
    SubstBuf index = {0};
    const char *part2 = NULL;
    int rc = XTL_OK;
    if (var.index) {
        rc = SubstSegment(ip, var.index, var.index + var.indexLen, line, SUBST_ALL, 0, &index);
        part2 = index.data ? index.data : "";
    }
    if (rc == XTL_OK) {
        /* With no explicit index, GetVar2Ex resolves ${a(k)} literally. */
        Xtl_Obj *value = Xtl_GetVar2Ex(ip, name, part2, XTL_LEAVE_ERR_MSG);
        if (value) {
            int len;
            const char *bytes = Xtl_GetStringFromObj(value, &len);
            rc = BufPut(ip, out, bytes, (size_t)len);
        } else {
            rc = XTL_ERROR;
        }
    }
    dt_free(index.data);
    dt_free(name);
    return rc;
}

static int SubstCommand(Xtl_Interp *ip, const char *start, const char *end,
                        const char **after, int line, int substCommand, SubstBuf *out) {
    const char *complete;
    const char *error = Xtl_ScanBracket(start, end, after, &complete);
    if (error && (!substCommand || complete == start + 1)) {
        return Xtl_SetError(ip, "%s", error);
    }

    Xtl_Obj *previous = ip->result;
    Xtl_IncrRefCount(previous);
    const char *scriptEnd = error ? complete : *after - 1;
    int rc = Xtl_EvalText(ip, start + 1, (size_t)(scriptEnd - start - 1), line);
    if (error && rc != XTL_ERROR && rc != XTL_BREAK) rc = Xtl_SetError(ip, "%s", error);
    if (rc == XTL_OK) {
        Xtl_Obj *result = ip->result;
        int size;
        const char *bytes = Xtl_GetStringFromObj(result, &size);
        ResetCompletion(ip);
        rc = BufPut(ip, out, bytes, (size_t)size);
        if (rc == XTL_OK) Xtl_SetObjResult(ip, previous);
    }
    Xtl_DecrRefCount(previous);
    return rc;
}

static int SubstEnabled(char ch, int flags) {
    return (ch == '\\' && (flags & SUBST_BACKSLASHES)) ||
           (ch == '$' && (flags & SUBST_VARIABLES)) ||
           (ch == '[' && (flags & SUBST_COMMANDS));
}

static int SubstSegment(Xtl_Interp *ip, const char *p, const char *end,
                        int line, int flags, int substCommand, SubstBuf *out) {
    while (p < end) {
        const char *next;
        int rc;
        if (!SubstEnabled(*p, flags)) {
            next = p + 1;
            while (next < end && !SubstEnabled(*next, flags)) next++;
            rc = BufPut(ip, out, p, (size_t)(next - p));
        } else if (*p == '\\') {
            char bytes[4];
            size_t len;
            next = Xtl_DecodeBackslash(p, end, bytes, &len);
            rc = BufPut(ip, out, bytes, len);
        } else if (*p == '$') {
            rc = SubstVariable(ip, p, end, &next, line, out);
        } else {
            rc = SubstCommand(ip, p, end, &next, line, substCommand, out);
        }
        if (substCommand && rc != XTL_OK && rc != XTL_ERROR) {
            if (rc == XTL_BREAK) return XTL_OK;
            if (rc == XTL_CONTINUE) {
                rc = XTL_OK;
            } else {
                int len;
                const char *bytes = Xtl_GetStringFromObj(ip->result, &len);
                rc = BufPut(ip, out, bytes, (size_t)len);
            }
            if (rc == XTL_OK) ResetCompletion(ip);
        }
        if (rc != XTL_OK) return rc;
        while (p < next) {
            if (*p++ == '\n') line++;
        }
    }
    return XTL_OK;
}

static int SubstBraced(Xtl_Interp *ip, const char *p, const char *end, SubstBuf *out) {
    const char *start = p;
    while (p < end) {
        if (*p != '\\' || end - p < 2) {
            p++;
            continue;
        }
        const char *next = Xtl_LineContinuationEnd(p, end);
        if (!next) {
            p += 2;
            continue;
        }
        if (BufPut(ip, out, start, (size_t)(p - start)) != XTL_OK ||
            BufPut(ip, out, " ", 1) != XTL_OK) return XTL_ERROR;
        start = p = next;
    }
    return BufPut(ip, out, start, (size_t)(end - start));
}

static int SubstWord(Xtl_Interp *ip, const Xtl_Word *word, Xtl_Obj **result) {
    SubstBuf buf = {0};
    int rc = XTL_OK;
    for (size_t i = word->isExpand ? 1 : 0; i < word->nsegs && rc == XTL_OK; i++) {
        const Xtl_WordSeg *seg = &word->segs[i];
        const char *end = seg->text + seg->len;
        if (seg->kind == WORD_BRACED) {
            rc = SubstBraced(ip, seg->text, end, &buf);
        } else {
            rc = SubstSegment(ip, seg->text, end, seg->loc.line, SUBST_ALL, 0, &buf);
        }
    }
    if (rc == XTL_OK) {
        *result = Xtl_NewStringObj(buf.data ? buf.data : "", (int)buf.len);
        if (*result) (*result)->literal = word->allBraced;
        else rc = Xtl_SetError(ip, "out of memory");
    }
    dt_free(buf.data);
    return rc;
}

Xtl_Obj *Xtl_SubstWord(Xtl_Interp *ip, const Xtl_Word *word) {
    Xtl_Obj *result = NULL;
    SubstWord(ip, word, &result);
    return result;
}

static int SubstituteObj(Xtl_Interp *ip, Xtl_Obj *obj, int flags) {
    int len;
    const char *text = Xtl_GetStringFromObj(obj, &len);
    SubstBuf buf = {0};
    int rc = SubstSegment(ip, text, text + len, 1, flags, 1, &buf);
    if (rc == XTL_OK) {
        Xtl_Obj *result = Xtl_NewStringObj(buf.data ? buf.data : "", (int)buf.len);
        if (!result) {
            rc = Xtl_SetError(ip, "out of memory");
        } else {
            Xtl_SetObjResult(ip, result);
            Xtl_DecrRefCount(result);
            ResetCompletion(ip);
        }
    }
    dt_free(buf.data);
    return rc;
}

Tcl_Obj *Tcl_SubstObj(Tcl_Interp *ip, Tcl_Obj *obj, int flags) {
    if (!ip || !obj) return NULL;
    int substitutions = 0;
    if (flags & TCL_SUBST_BACKSLASHES) substitutions |= SUBST_BACKSLASHES;
    if (flags & TCL_SUBST_COMMANDS) substitutions |= SUBST_COMMANDS;
    if (flags & TCL_SUBST_VARIABLES) substitutions |= SUBST_VARIABLES;
    Xtl_IncrRefCount(obj);
    if (Xtl_EvalBegin(ip) != XTL_OK) {
        Xtl_DecrRefCount(obj);
        return NULL;
    }
    ResetCompletion(ip);
    int code = SubstituteObj(ip, obj, substitutions);
    Xtl_Obj *result = code == TCL_OK && !ip->deleted ? ip->result : NULL;
    Xtl_DecrRefCount(obj);
    Xtl_EvalEnd(ip, code);
    return result;
}

int Xtl_SubstCmd(void *clientData, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)clientData;
    static const char *const options[] = {
        "-backslashes", "-commands", "-variables",
        "-nobackslashes", "-nocommands", "-novariables"
    };
    if (objc < 2) {
        return Xtl_WrongArgs(ip, "subst ?-nobackslashes? ?-nocommands? ?-novariables? string");
    }
    int enabled = 0, disabled = 0;
    for (int i = 1; i < objc - 1; i++) {
        const char *arg = Xtl_GetString(objv[i]);
        size_t len = strlen(arg);
        int option = -1, matches = 0;
        for (size_t j = 0; len && j < sizeof(options) / sizeof(*options); j++) {
            if (strncmp(arg, options[j], len) != 0) continue;
            option = (int)j;
            matches++;
            if (options[j][len] == '\0') {
                matches = 1;
                break;
            }
        }
        if (matches != 1) {
            return Xtl_SetError(ip, "%s option \"%s\": must be -backslashes, -commands, "
                                "-variables, -nobackslashes, -nocommands, or -novariables",
                                matches ? "ambiguous" : "bad", arg);
        }
        if (option < 3) enabled |= 1 << option;
        else disabled |= 1 << (option - 3);
    }
    if (enabled && disabled) return Xtl_SetError(ip, "cannot combine positive and negative options");

    int flags = enabled ? enabled : (SUBST_ALL & ~disabled);
    return SubstituteObj(ip, objv[objc - 1], flags);
}

void Xtl_BeginError(Xtl_Interp *ip, const char *msg) {
    if (!ip) return;
    if (!ip->errorInfoMsg) ip->errorInfoMsg = dt_strdup(msg ? msg : "");
    ip->errorInfoFresh = 1;
}

static void AppendContext(Xtl_Interp *ip, const char *text, size_t len,
                          int invoked) {
    if (!ip->errorInfoMsg || !text) return;
    const char *prefix = invoked ? "\n    invoked from within\n\"" : "\n    while executing\n\"";
    size_t oldLen = strlen(ip->errorInfoMsg);
    size_t prefixLen = strlen(prefix);
    size_t shown = len > 150 ? 150 : len;
    char *data = dt_realloc(ip->errorInfoMsg, oldLen + prefixLen + shown + 6);
    if (!data) return;
    ip->errorInfoMsg = data;
    char *p = data + oldLen;
    memcpy(p, prefix, prefixLen);
    p += prefixLen;
    memcpy(p, text, shown);
    p += shown;
    if (shown != len) {
        memcpy(p, "...", 3);
        p += 3;
    }
    *p++ = '"';
    *p = '\0';
}

void Xtl_AppendErrorContext(Xtl_Interp *ip, const char *cmdText) {
    if (ip && cmdText) AppendContext(ip, cmdText, strlen(cmdText), 1);
}

void Xtl_ClearErrorState(Xtl_Interp *ip) {
    if (!ip) return;
    dt_free(ip->errorInfoMsg);
    ip->errorInfoMsg = NULL;
    dt_free(ip->errorCodeMsg);
    ip->errorCodeMsg = NULL;
    ip->errorInfoFresh = 0;
}

void Xtl_LogError(Xtl_Interp *ip, const char *text, size_t len, int line) {
    int invoked = ip->errorInfoMsg != NULL;
    if (!invoked) {
        const char *result = Xtl_GetStringResult(ip);
        if (!*result && ip->errorMsg[0]) {
            Xtl_SetResultStr(ip, ip->errorMsg);
            result = Xtl_GetStringResult(ip);
        }
        Xtl_BeginError(ip, result);
    }
    AppendContext(ip, text, len, invoked);
    ip->errorLine = line;

    /* A user trace on these variables must not replace the script error. */
    Tcl_InterpState state = Tcl_SaveInterpState(ip, XTL_ERROR);
    if (!state) return;
    Xtl_Obj *info = Xtl_NewStringObj(ip->errorInfoMsg ? ip->errorInfoMsg : "", -1);
    Xtl_Obj *code = Xtl_NewStringObj(ip->errorCodeMsg ? ip->errorCodeMsg : "NONE", -1);
    if (info) Xtl_SetVar2Ex(ip, "::errorInfo", NULL, info, XTL_GLOBAL_ONLY);
    if (code) Xtl_SetVar2Ex(ip, "::errorCode", NULL, code, XTL_GLOBAL_ONLY);
    Xtl_DecrRefCount(info);
    Xtl_DecrRefCount(code);
    Tcl_RestoreInterpState(ip, state);
}

static int ReserveArgs(Xtl_Interp *ip, Xtl_Obj ***argv, size_t *cap, size_t need) {
    if (need > INT_MAX || need > (size_t)-1 / sizeof(**argv)) {
        return Xtl_SetError(ip, "too many command arguments");
    }
    if (need <= *cap) return XTL_OK;
    size_t nextCap = *cap ? *cap * 2 : 8;
    if (nextCap < need) nextCap = need;
    if (nextCap > (size_t)-1 / sizeof(**argv)) nextCap = need;
    Xtl_Obj **next = dt_realloc(*argv, nextCap * sizeof(*next));
    if (!next) return Xtl_SetError(ip, "out of memory");
    *argv = next;
    *cap = nextCap;
    return XTL_OK;
}

static int Invoke(Xtl_Interp *ip, Xtl_Obj ***args, size_t argc, size_t *cap) {
    if (ip->deleted) return Xtl_SetError(ip, "attempt to evaluate in a deleted interpreter");
    if (Xtl_CoroutineCancelled(ip)) return Xtl_SetError(ip, "coroutine cancelled");
    Xtl_Obj **argv = *args;
    CommandEntry *entry = NULL;
    Xtl_ResetResult(ip);
    const char *nameBytes = Xtl_GetString(argv[0]);
    if (!memchr(nameBytes, '\0', (size_t)argv[0]->length) &&
        Xtl_CommandLookup(ip, nameBytes, &entry) != XTL_OK) return XTL_ERROR;
    if (entry) return entry->proc(entry->clientData, ip, (int)argc, argv);

    Xtl_CommandLookup(ip, "::unknown", &entry);
    if (entry) {
        if (ReserveArgs(ip, args, cap, argc + 1) != XTL_OK) return XTL_ERROR;
        argv = *args;
        Xtl_Obj *name = Xtl_NewStringObj("::unknown", -1);
        if (!name) return Xtl_SetError(ip, "out of memory");
        memmove(argv + 1, argv, argc * sizeof(*argv));
        argv[0] = name;
        int rc = entry->proc(entry->clientData, ip, (int)argc + 1, argv);
        memmove(argv, argv + 1, argc * sizeof(*argv));
        Xtl_DecrRefCount(name);
        return rc;
    }

    Xtl_Obj *code = Xtl_NewListObj();
    Xtl_Obj *prefix[] = {Xtl_NewStringObj("TCL", -1), Xtl_NewStringObj("LOOKUP", -1),
                         Xtl_NewStringObj("COMMAND", -1)};
    if (code && prefix[0] && prefix[1] && prefix[2]) {
        for (size_t i = 0; i < sizeof(prefix) / sizeof(*prefix); i++) {
            Xtl_ListAppendObj(code, prefix[i]);
        }
        Xtl_ListAppendObj(code, argv[0]);
        dt_free(ip->errorCodeMsg);
        ip->errorCodeMsg = dt_strdup(code->bytes);
    }
    for (size_t i = 0; i < sizeof(prefix) / sizeof(*prefix); i++) Xtl_DecrRefCount(prefix[i]);
    Xtl_DecrRefCount(code);
    return Xtl_SetError(ip, "invalid command name \"%s\"", argv[0]->bytes);
}

int Xtl_InvokeObjv(Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    if (!objc) return XTL_OK;
    Xtl_Obj **argv = NULL;
    size_t cap = 0;
    if (ReserveArgs(ip, &argv, &cap, (size_t)objc) != XTL_OK) return XTL_ERROR;
    memcpy(argv, objv, (size_t)objc * sizeof(*argv));
    for (int i = 0; i < objc; i++) Xtl_IncrRefCount(argv[i]);
    ip->cmdCount++;
    Xtl_ProfileRecord(ip, Xtl_GetString(argv[0]));
    ResetCompletion(ip);
    int rc = Invoke(ip, &argv, (size_t)objc, &cap);
    if (Tcl_AsyncReady()) rc = Tcl_AsyncInvoke(ip, rc);
    if (rc == XTL_ERROR) {
        Xtl_Obj *display = Xtl_ListFromObjs(objc, argv);
        Xtl_LogError(ip, display ? Xtl_GetString(display) : NULL,
                     display ? (size_t)display->length : 0, 1);
        Xtl_DecrRefCount(display);
    }
    for (int i = 0; i < objc; i++) Xtl_DecrRefCount(argv[i]);
    dt_free(argv);
    return rc;
}

static int EvalCommand(Xtl_Interp *ip, const Xtl_Command *cmd,
                       const char *text, size_t len) {
    size_t argc = 0, cap = 0;
    Xtl_Obj **argv = NULL;
    if (!ip || !cmd || !cmd->nwords) return XTL_OK;

    ResetCompletion(ip);
    ip->cmdCount++;
    const char *head = Xtl_CommandHead(cmd);
    Xtl_ProfileRecord(ip, head ? head : "<dynamic>");
    int rc = XTL_OK;
    for (size_t i = 0; i < cmd->nwords; i++) {
        const Xtl_Word *word = &cmd->words[i];
        Xtl_Obj *value = NULL;
        rc = SubstWord(ip, word, &value);
        if (rc != XTL_OK) break;
        if (word->isExpand) {
            Xtl_Obj **elems = NULL;
            int count = 0;
            rc = Xtl_SplitList(ip, value->bytes, value->length, &elems, &count);
            if (rc == XTL_OK) {
                rc = ReserveArgs(ip, &argv, &cap, argc + (size_t)count);
                for (int j = 0; j < count; j++) {
                    if (rc == XTL_OK) argv[argc++] = elems[j];
                    else Xtl_DecrRefCount(elems[j]);
                }
                dt_free(elems);
            } else if (ip->errorMsg[0]) {
                Xtl_SetResultStr(ip, ip->errorMsg);
            } else {
                Xtl_SetError(ip, "could not expand list");
            }
        } else {
            rc = ReserveArgs(ip, &argv, &cap, argc + 1);
            if (rc == XTL_OK) {
                argv[argc++] = value;
                value = NULL;
            }
        }
        Xtl_DecrRefCount(value);
        if (rc != XTL_OK) break;
    }
    if (rc == XTL_OK && argc) {
        ip->errorLine = cmd->loc.line;
        /* A successful substitution can contain a caught error. That error
         * does not supply the return options for the command about to run. */
        ResetCompletion(ip);
        rc = Invoke(ip, &argv, argc, &cap);
        if (Tcl_AsyncReady()) rc = Tcl_AsyncInvoke(ip, rc);
    }
    if (rc == XTL_ERROR) {
        Xtl_Obj *display = NULL;
        if (!text && argc) {
            display = Xtl_ListFromObjs((int)argc, argv);
            if (display) {
                text = display->bytes;
                len = (size_t)display->length;
            }
        }
        Xtl_LogError(ip, text, len, cmd->loc.line);
        Xtl_DecrRefCount(display);
    }
    for (size_t i = 0; i < argc; i++) Xtl_DecrRefCount(argv[i]);
    dt_free(argv);
    return rc;
}

int Xtl_EvalOneCommand(Xtl_Interp *ip, const Xtl_Command *cmd) {
    return EvalCommand(ip, cmd, NULL, 0);
}

int Xtl_RunPreparedCommand(Xtl_Interp *ip, const Xtl_Command *cmd) {
    if (!ip || !cmd) return XTL_ERROR;
    return Xtl_EvalOneCommand(ip,cmd);
}

int Xtl_RunNativeBody(Xtl_Interp *ip, Xtl_NativeBody body, void *data) {
    if (!ip || !body || Xtl_EvalBegin(ip) != XTL_OK) return XTL_ERROR;
    ResetCompletion(ip);
    return Xtl_EvalEnd(ip,body(ip,data));
}

int Xtl_EvalScript(Xtl_Interp *ip, Xtl_Script *script) {
    for (size_t i = 0; i < script->ncmds; i++) {
        int rc = Xtl_EvalOneCommand(ip, &script->cmds[i]);
        if (rc != XTL_OK) return rc;
    }
    return XTL_OK;
}

int Xtl_EvalText(Xtl_Interp *ip, const char *text, size_t len, int line) {
    if (Xtl_EvalBegin(ip) != XTL_OK) return XTL_ERROR;
    ResetCompletion(ip);
    Xtl_ParseCursor cursor = {.next = text, .end = text + len, .loc = {NULL, line, 1}};
    int rc = XTL_OK;
    while (cursor.next < cursor.end) {
        Xtl_Command cmd;
        int status = Xtl_ParseNext(&cursor, &cmd);
        if (status < 0) {
            ResetCompletion(ip);
            rc = Xtl_SetError(ip, "%s", cursor.error);
            Xtl_LogError(ip, cursor.commandStart, (size_t)(cursor.end - cursor.commandStart),
                     cmd.loc.line);
            break;
        }
        if (status == 0) break;
        rc = EvalCommand(ip, &cmd, cursor.commandStart,
                         (size_t)(cursor.commandEnd - cursor.commandStart));
        Xtl_CommandFree(&cmd);
        if (rc != XTL_OK || ip->deleted) break;
    }
    return Xtl_EvalEnd(ip, rc);
}

int Xtl_SubstWordCopy(Xtl_Interp *ip, const Xtl_Word *word, char **out, int *outLen) {
    if (!ip || !word || !out) return XTL_ERROR;
    Xtl_Obj *obj = NULL;
    int rc = SubstWord(ip, word, &obj);
    if (rc != XTL_OK) return rc;
    char *copy = dt_malloc((size_t)obj->length + 1);
    if (!copy) {
        Xtl_DecrRefCount(obj);
        return Xtl_SetError(ip, "out of memory");
    }
    memcpy(copy, obj->bytes, (size_t)obj->length + 1);
    if (outLen) *outLen = obj->length;
    Xtl_DecrRefCount(obj);
    *out = copy;
    return XTL_OK;
}
