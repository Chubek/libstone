#include "scope.h"
#include <limits.h>
#include <regex.h>
#include <strings.h>

static int CompletionCode(Xtl_Interp *ip, Xtl_Obj *word, int *out) {
    static const char *const names[] = { "ok", "error", "return", "break", "continue" };
    for (int i = 0; i < (int)(sizeof(names) / sizeof(*names)); ++i) {
        if (strcmp(word->bytes, names[i]) != 0) continue;
        *out = i;
        return XTL_OK;
    }
    long value;
    if (Xtl_GetIntFromObj(ip, word, &value) != XTL_OK || value < INT_MIN || value > INT_MAX)
        return Xtl_SetError(ip, "bad completion code \"%s\": must be ok, error, return, break, continue, or an integer",
                             word->bytes);
    *out = (int)value;
    return XTL_OK;
}

static int PutOption(Xtl_Obj **options, Xtl_Obj *name, Xtl_Obj *value) {
    if (!name || !value) return XTL_ERROR;
    if (!*options || (*options)->refCount > 1) {
        Xtl_Obj *updated = *options ? Xtl_DuplicateObj(*options) : Xtl_NewListObj();
        if (!updated) return XTL_ERROR;
        Xtl_DecrRefCount(*options);
        *options = updated;
    }
    return Tcl_DictObjPut(NULL, *options, name, value);
}

static int PutNamedOption(Xtl_Obj **options, const char *name, Xtl_Obj *value) {
    Xtl_Obj *key = Xtl_NewStringObj(name, -1);
    int rc = key && value ? PutOption(options, key, value) : XTL_ERROR;
    Xtl_DecrRefCount(key);
    return rc;
}

static int PutTextOption(Xtl_Obj **options, const char *name, const char *value) {
    Xtl_Obj *word = Xtl_NewStringObj(value, -1);
    int rc = PutNamedOption(options, name, word);
    Xtl_DecrRefCount(word);
    return rc;
}

static int PutIntOption(Xtl_Obj **options, const char *name, int value) {
    Xtl_Obj *word = Xtl_NewIntObj(value);
    int rc = PutNamedOption(options, name, word);
    Xtl_DecrRefCount(word);
    return rc;
}

Xtl_Obj *Xtl_CompletionOptions(Xtl_Interp *ip, int status) {
    Xtl_Obj *options = ip->returnOptions ? Xtl_DuplicateObj(ip->returnOptions) : Xtl_NewListObj();
    if (!options) return NULL;
    int code = status == XTL_RETURN ? ip->returnCode : status;
    int level = status == XTL_RETURN ? ip->returnLevel : 0;
    if (PutIntOption(&options, "-code", code) != XTL_OK ||
        PutIntOption(&options, "-level", level) != XTL_OK) goto fail;
    if (code == XTL_ERROR) {
        if (PutTextOption(&options, "-errorcode", ip->errorCodeMsg ? ip->errorCodeMsg : "NONE") != XTL_OK ||
            PutTextOption(&options, "-errorinfo", ip->errorInfoMsg ? ip->errorInfoMsg : Xtl_GetStringResult(ip)) != XTL_OK ||
            PutIntOption(&options, "-errorline", ip->errorLine) != XTL_OK) goto fail;
        Xtl_Obj *key = Xtl_NewStringObj("-errorstack", -1), *stack = NULL;
        int rc = key ? Tcl_DictObjGet(ip, options, key, &stack) : XTL_ERROR;
        if (rc == XTL_OK && !stack) rc = PutTextOption(&options, "-errorstack", "");
        Xtl_DecrRefCount(key);
        if (rc != XTL_OK) goto fail;
    }
    return options;
fail:
    Xtl_DecrRefCount(options);
    return NULL;
}

static int ReplaceString(char **slot, const char *text) {
    char *copy = dt_strdup(text);
    if (!copy) return XTL_ERROR;
    dt_free(*slot);
    *slot = copy;
    return XTL_OK;
}

static int SetCompletion(Xtl_Interp *ip, int level, int code, Xtl_Obj *result,
                         Xtl_Obj *options) {
    if (code == XTL_RETURN) {
        if (level == INT_MAX) return Xtl_SetError(ip, "bad -level value: too large");
        ++level;
        code = XTL_OK;
    }
    Xtl_ClearErrorState(ip);
    ip->errorMsg[0] = '\0';
    ip->returnCode = code;
    ip->returnLevel = level;
    Xtl_IncrRefCount(options);
    Xtl_DecrRefCount(ip->returnOptions);
    ip->returnOptions = options;
    if (result && result != ip->result) Xtl_SetObjResult(ip, result);
    else if (!result) Xtl_ResetResult(ip);
    if (code == XTL_ERROR) {
        Xtl_Obj **words = NULL;
        int count = 0;
        if (options) {
            int length;
            const char *text = Xtl_GetStringFromObj(options, &length);
            if (Xtl_SplitList(ip, text, length, &words, &count) != XTL_OK) return XTL_ERROR;
        }
        for (int i = 0; i < count; i += 2) {
            const char *name = words[i]->bytes, *value = words[i + 1]->bytes;
            if (strcmp(name, "-errorcode") == 0) ReplaceString(&ip->errorCodeMsg, value);
            if (strcmp(name, "-errorinfo") == 0) ReplaceString(&ip->errorInfoMsg, value);
            if (strcmp(name, "-errorline") == 0) {
                int line;
                if (Tcl_GetIntFromObj(NULL, words[i + 1], &line) == TCL_OK)
                    ip->errorLine = line;
            }
        }
        Xtl_ReleaseWords(words, count);
        snprintf(ip->errorMsg, sizeof(ip->errorMsg), "%s", Xtl_GetStringResult(ip));
    }
    return level ? XTL_RETURN : code;
}

int Xtl_ConsumeReturn(Xtl_Interp *ip) {
    if (ip->returnLevel > 0) --ip->returnLevel;
    return ip->returnLevel ? XTL_RETURN : ip->returnCode;
}

static int MergeOptions(Xtl_Interp *ip, Xtl_Obj **options, int count,
                        Xtl_Obj *const *items, int depth) {
    if (depth > 64) return Xtl_SetError(ip, "too many nested return options");
    for (int i = 0; i < count; i += 2) {
        if (strcmp(items[i]->bytes, "-options") == 0) {
            Xtl_Obj **entries = NULL;
            int n = 0;
            int rc = Xtl_SplitList(ip, items[i + 1]->bytes, items[i + 1]->length, &entries, &n);
            if (rc == XTL_OK) {
                if (n % 2) rc = Xtl_SetError(ip, "expected dict but got \"%s\"", items[i + 1]->bytes);
                else rc = MergeOptions(ip, options, n, entries, depth + 1);
            }
            Xtl_ReleaseWords(entries, n);
            if (rc != XTL_OK) return rc;
        } else if (PutOption(options, items[i], items[i + 1]) != XTL_OK) {
            return XTL_ERROR;
        }
    }
    return XTL_OK;
}

int Xtl_ApplyCompletionOptions(Xtl_Interp *ip, int optionCount,
                               Xtl_Obj *const *items, Xtl_Obj *result) {
    Xtl_Obj *options = NULL;
    int rc = MergeOptions(ip, &options, optionCount, items, 0);
    int code = XTL_OK, level = 1;
    Xtl_Obj **words = NULL;
    int count = 0;
    if (rc == XTL_OK && options) {
        int length;
        const char *text = Xtl_GetStringFromObj(options, &length);
        rc = Xtl_SplitList(ip, text, length, &words, &count);
    }
    for (int i = 0; i < count && rc == XTL_OK; i += 2) {
        const char *name = words[i]->bytes;
        if (strcmp(name, "-code") == 0) rc = CompletionCode(ip, words[i + 1], &code);
        if (strcmp(name, "-level") == 0) {
            long value;
            if (Xtl_GetIntFromObj(ip, words[i + 1], &value) != XTL_OK || value < 0 || value > INT_MAX)
                rc = Xtl_SetError(ip, "bad -level value: expected non-negative integer but got \"%s\"",
                                  words[i + 1]->bytes);
            else level = (int)value;
        }
    }
    Xtl_ReleaseWords(words, count);
    if (rc == XTL_OK)
        rc = SetCompletion(ip, level, code, result, options);
    Xtl_DecrRefCount(options);
    return rc;
}

static int CmdReturn(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)data;
    return Xtl_ApplyCompletionOptions(ip, (objc - 1) & ~1, objv + 1,
                                      objc % 2 == 0 ? objv[objc - 1] : NULL);
}
static int CmdError(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    int isThrow = data != NULL;
    if ((isThrow && objc != 3) || (!isThrow && (objc < 2 || objc > 4)))
        return Xtl_WrongArgs(ip, isThrow ? "throw type message" : "error message ?errorInfo? ?errorCode?");
    Xtl_Obj *options = NULL;
    int rc = XTL_OK;
    if (isThrow) {
        int length;
        if (Xtl_ListObjLength(ip, objv[1], &length) != XTL_OK) return XTL_ERROR;
        if (length == 0) return Xtl_SetError(ip, "type must be a non-empty list");
        rc = PutNamedOption(&options, "-errorcode", objv[1]);
    } else {
        if (objc >= 3 && objv[2]->length)
            rc = PutNamedOption(&options, "-errorinfo", objv[2]);
        if (objc == 4 && rc == XTL_OK)
            rc = PutNamedOption(&options, "-errorcode", objv[3]);
    }
    if (rc == XTL_OK) rc = SetCompletion(ip, 0, XTL_ERROR, objv[isThrow ? 2 : 1], options);
    Xtl_DecrRefCount(options);
    return rc;
}

static int CmdBreakContinue(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)objv;
    if (objc != 1) return Xtl_WrongArgs(ip, data ? "continue" : "break");
    Xtl_ResetResult(ip);
    return data ? XTL_CONTINUE : XTL_BREAK;
}

static int EvalTest(Xtl_Interp *ip, Xtl_Obj *expression, int *value) {
    Xtl_Obj *result = NULL;
    int rc = Xtl_ExprObj(ip, expression, &result);
    if (rc == XTL_OK) rc = Xtl_GetBoolFromObj(ip, result, value);
    Xtl_DecrRefCount(result);
    return rc;
}

static int CmdIf(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)data;
    int pos = 1;
    Xtl_Obj *selected = NULL;
    while (1) {
        if (pos >= objc) return Xtl_SetError(ip, "wrong # args: no expression after \"%s\" argument", objv[pos - 1]->bytes);
        Xtl_Obj *test = objv[pos++];
        int truth = 0;
        if (!selected) {
            int rc = EvalTest(ip, test, &truth);
            if (rc != XTL_OK) return rc;
        }
        if (pos < objc && strcmp(objv[pos]->bytes, "then") == 0) ++pos;
        if (pos >= objc) return Xtl_SetError(ip, "wrong # args: no script following \"%s\" argument", objv[pos - 1]->bytes);
        if (truth) selected = objv[pos];
        if (++pos == objc) break;
        if (strcmp(objv[pos]->bytes, "elseif") == 0) {
            ++pos;
            continue;
        }
        if (strcmp(objv[pos]->bytes, "else") == 0) ++pos;
        if (pos >= objc) return Xtl_SetError(ip, "wrong # args: no script following \"else\" argument");
        if (pos != objc - 1) return Xtl_SetError(ip, "wrong # args: extra words after \"else\" clause in \"if\" command");
        if (!selected) selected = objv[pos];
        break;
    }
    if (selected) return Xtl_EvalObjEx(ip, selected, 0);
    Xtl_ResetResult(ip);
    return XTL_OK;
}

static int CmdLoop(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    int isFor = data != NULL;
    if (objc != (isFor ? 5 : 3))
        return Xtl_WrongArgs(ip, isFor ? "for start test next command" : "while test command");
    if (isFor) {
        int rc = Xtl_EvalObjEx(ip, objv[1], 0);
        if (rc != XTL_OK) return rc;
    }
    for (;;) {
        int truth;
        int rc = EvalTest(ip, objv[isFor ? 2 : 1], &truth);
        if (rc != XTL_OK) return rc;
        if (!truth) break;
        rc = Xtl_EvalObjEx(ip, objv[objc - 1], 0);
        if (rc == XTL_BREAK) break;
        if (rc != XTL_OK && rc != XTL_CONTINUE) return rc;
        if (isFor) {
            rc = Xtl_EvalObjEx(ip, objv[3], 0);
            if (rc == XTL_BREAK) break;
            if (rc != XTL_OK) return rc;
        }
    }
    Xtl_ResetResult(ip);
    return XTL_OK;
}

typedef struct {
    Xtl_Obj **names;
    Xtl_Obj **values;
    int nameCount, valueCount, next;
} IterationList;

static int CmdForeach(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    int collect = data != NULL;
    if (objc < 4 || objc % 2)
        return Xtl_WrongArgs(ip, collect ? "lmap varList list ?varList list ...? command" :
                                          "foreach varList list ?varList list ...? command");
    int count = (objc - 2) / 2;
    IterationList *lists = dt_calloc((size_t)count, sizeof(*lists));
    Xtl_Obj *empty = Xtl_NewStringObj("", 0);
    Xtl_Obj *result = collect ? Xtl_NewListObj() : NULL;
    int rc = lists && empty && (!collect || result) ? XTL_OK : XTL_ERROR;
    int iterations = 0;
    for (int i = 0; i < count && rc == XTL_OK; ++i) {
        IterationList *list = lists + i;
        Xtl_Obj *names = objv[1 + 2 * i], *values = objv[2 + 2 * i];
        rc = Xtl_SplitList(ip, names->bytes, names->length, &list->names, &list->nameCount);
        if (rc != XTL_OK) break;
        if (!list->nameCount) {
            rc = Xtl_SetError(ip, "foreach varlist is empty");
            break;
        }
        rc = Xtl_SplitList(ip, values->bytes, values->length, &list->values, &list->valueCount);
        int needed = list->valueCount / list->nameCount + (list->valueCount % list->nameCount != 0);
        if (needed > iterations) iterations = needed;
    }
    for (int i = 0; i < iterations && rc == XTL_OK; ++i) {
        for (int j = 0; j < count && rc == XTL_OK; ++j) {
            IterationList *list = lists + j;
            for (int k = 0; k < list->nameCount && rc == XTL_OK; ++k) {
                Xtl_Obj *value = list->next < list->valueCount ? list->values[list->next++] : empty;
                rc = Xtl_SetVar2Ex(ip, list->names[k]->bytes, NULL, value, XTL_LEAVE_ERR_MSG);
            }
        }
        if (rc != XTL_OK) break;
        rc = Xtl_EvalObjEx(ip, objv[objc - 1], 0);
        if (rc == XTL_BREAK) {
            rc = XTL_OK;
            break;
        }
        if (rc == XTL_CONTINUE) rc = XTL_OK;
        else if (rc == XTL_OK && collect) rc = Xtl_ListAppendObj(result, Xtl_GetObjResult(ip));
    }
    if (rc == XTL_OK) {
        if (result) Xtl_SetObjResult(ip, result);
        else Xtl_ResetResult(ip);
    }
    if (lists) {
        for (int i = 0; i < count; ++i) {
            Xtl_ReleaseWords(lists[i].names, lists[i].nameCount);
            Xtl_ReleaseWords(lists[i].values, lists[i].valueCount);
        }
    }
    dt_free(lists);
    Xtl_DecrRefCount(empty);
    Xtl_DecrRefCount(result);
    return rc;
}

static int CmdCatch(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)data;
    if (objc < 2 || objc > 4) return Xtl_WrongArgs(ip, "catch script ?resultVarName? ?optionVarName?");
    int code = Xtl_EvalObjEx(ip, objv[1], 0);
    Xtl_Obj *result = Xtl_GetObjResult(ip);
    Xtl_IncrRefCount(result);
    Xtl_Obj *options = objc == 4 ? Xtl_CompletionOptions(ip, code) : NULL;
    int rc = XTL_OK;
    if (objc >= 3)
        rc = Xtl_SetVar2Ex(ip, objv[2]->bytes, NULL, result, XTL_LEAVE_ERR_MSG);
    if (objc == 4 && rc == XTL_OK)
        rc = Xtl_SetVar2Ex(ip, objv[3]->bytes, NULL, options, XTL_LEAVE_ERR_MSG);
    Xtl_DecrRefCount(options);
    Xtl_DecrRefCount(result);
    if (rc != XTL_OK) return rc;
    ip->returnCode = XTL_OK;
    ip->returnLevel = 0;
    Xtl_DecrRefCount(ip->returnOptions);
    ip->returnOptions = NULL;
    Xtl_ClearErrorState(ip);
    ip->errorMsg[0] = '\0';
    return Xtl_IntResult(ip, code);
}

typedef struct {
    int code;
    Xtl_Obj **pattern, **variables;
    int patternCount, variableCount;
    Xtl_Obj *body;
} Handler;

typedef struct {
    int code;
    char *errorCode;
    Xtl_Obj *result, *options;
    Tcl_InterpState state;
} Completion;

static void SaveCompletion(Xtl_Interp *ip, Completion *saved, int status) {
    saved->code = status;
    saved->result = Xtl_GetObjResult(ip);
    Xtl_IncrRefCount(saved->result);
    saved->options = Xtl_CompletionOptions(ip, status);
    saved->errorCode = ip->errorCodeMsg ? dt_strdup(ip->errorCodeMsg) : NULL;
    saved->state = Tcl_SaveInterpState(ip, status);
}

static void FreeCompletion(Completion *saved) {
    Xtl_DecrRefCount(saved->result);
    Xtl_DecrRefCount(saved->options);
    dt_free(saved->errorCode);
    Tcl_DiscardInterpState(saved->state);
}

static int MatchesHandler(Handler *handler, Completion *saved) {
    if (handler->code != saved->code) return 0;
    if (!handler->patternCount) return 1;
    Xtl_Obj **fields = NULL;
    int count = 0;
    if (Xtl_SplitList(NULL, saved->errorCode ? saved->errorCode : "NONE", -1, &fields, &count) != XTL_OK)
        return 0;
    int match = count >= handler->patternCount;
    for (int i = 0; match && i < handler->patternCount; ++i)
        match = strcmp(fields[i]->bytes, handler->pattern[i]->bytes) == 0;
    Xtl_ReleaseWords(fields, count);
    return match;
}

static int CmdTry(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)data;
    if (objc < 2) return Xtl_WrongArgs(ip, "try body ?handler ...? ?finally script?");
    int count = 0;
    Handler *handlers = dt_calloc((size_t)objc / 4 + 1, sizeof(*handlers));
    if (!handlers) return XTL_ERROR;
    Xtl_Obj *final = NULL;
    int rc = XTL_OK;
    for (int i = 2; i < objc && rc == XTL_OK; i += 4) {
        const char *kind = objv[i]->bytes;
        if (strcmp(kind, "finally") == 0) {
            if (i + 2 != objc) rc = Xtl_SetError(ip, "\"finally\" clause must be last");
            else final = objv[i + 1];
            break;
        }
        if (objc - i < 4) {
            rc = Xtl_SetError(ip, "incomplete \"%s\" handler clause", kind);
            break;
        }
        Handler *handler = handlers + count++;
        if (strcmp(kind, "on") == 0) {
            rc = CompletionCode(ip, objv[i + 1], &handler->code);
        } else if (strcmp(kind, "trap") == 0) {
            handler->code = XTL_ERROR;
            rc = Xtl_SplitList(ip, objv[i + 1]->bytes, objv[i + 1]->length, &handler->pattern,
                               &handler->patternCount);
        } else {
            rc = Xtl_SetError(ip, "bad handler type \"%s\": must be finally, on, or trap", kind);
        }
        if (rc != XTL_OK) break;
        rc = Xtl_SplitList(ip, objv[i + 2]->bytes, objv[i + 2]->length, &handler->variables,
                           &handler->variableCount);
        handler->body = objv[i + 3];
    }
    if (rc == XTL_OK && count && strcmp(handlers[count - 1].body->bytes, "-") == 0)
        rc = Xtl_SetError(ip, "last handler body must not be \"-\"");
    if (rc == XTL_OK) {
        rc = Xtl_EvalObjEx(ip, objv[1], 0);
        Completion saved;
        SaveCompletion(ip, &saved, rc);
        for (int i = 0; i < count; ++i) {
            Handler *handler = handlers + i;
            if (!MatchesHandler(handler, &saved)) continue;
            rc = XTL_OK;
            for (int j = 0; j < handler->variableCount && j < 2 && rc == XTL_OK; ++j) {
                if (handler->variables[j]->length)
                    rc = Xtl_SetVar2Ex(ip, handler->variables[j]->bytes, NULL,
                                      j ? saved.options : saved.result, XTL_LEAVE_ERR_MSG);
            }
            if (rc == XTL_OK) {
                while (strcmp(handlers[i].body->bytes, "-") == 0) ++i;
                rc = Xtl_EvalObjEx(ip, handlers[i].body, 0);
            }
            if (rc != XTL_OK && saved.code != XTL_OK)
                PutNamedOption(&ip->returnOptions, "-during", saved.options);
            FreeCompletion(&saved);
            SaveCompletion(ip, &saved, rc);
            break;
        }
        if (final) {
            rc = Xtl_EvalObjEx(ip, final, 0);
            if (rc == XTL_OK) {
                rc = Tcl_RestoreInterpState(ip, saved.state);
                saved.state = NULL;
            }
            else if (saved.code != XTL_OK) PutNamedOption(&ip->returnOptions, "-during", saved.options);
        }
        FreeCompletion(&saved);
    }
    for (int i = 0; i < count; ++i) {
        Xtl_ReleaseWords(handlers[i].pattern, handlers[i].patternCount);
        Xtl_ReleaseWords(handlers[i].variables, handlers[i].variableCount);
    }
    dt_free(handlers);
    return rc;
}

static long CharacterOffset(const char *text, regoff_t offset) {
    long count = 0;
    for (regoff_t i = 0; i < offset; ++i)
        if (((unsigned char)text[i] & 0xC0) != 0x80) ++count;
    return count;
}

static int SwitchCaptures(Xtl_Interp *ip, const char *text, const regmatch_t *groups,
                          size_t count, const char *matchName, const char *indexName) {
    if (!matchName && !indexName) return XTL_OK;
    Xtl_Obj *matches = matchName ? Xtl_NewListObj() : NULL;
    Xtl_Obj *indices = indexName ? Xtl_NewListObj() : NULL;
    int rc = (!matchName || matches) && (!indexName || indices) ? XTL_OK : XTL_ERROR;
    for (size_t i = 0; i < count && rc == XTL_OK; ++i) {
        regoff_t start = groups[i].rm_so, end = groups[i].rm_eo;
        if (indices) {
            long first = end > 0 ? CharacterOffset(text, start) : -1;
            long last = end > 0 ? CharacterOffset(text, end) - 1 : -1;
            Xtl_Obj *range = Xtl_ObjPrintf("%ld %ld", first, last);
            rc = Xtl_ListAppendObj(indices, range);
            Xtl_DecrRefCount(range);
        }
        if (matches && rc == XTL_OK) {
            Xtl_Obj *part = start >= 0 ? Xtl_NewStringObj(text + start, (int)(end - start))
                                       : Xtl_NewStringObj("", 0);
            rc = Xtl_ListAppendObj(matches, part);
            Xtl_DecrRefCount(part);
        }
    }
    if (rc == XTL_OK && indices) rc = Xtl_SetVar2Ex(ip, indexName, NULL, indices, XTL_LEAVE_ERR_MSG);
    if (rc == XTL_OK && matches) rc = Xtl_SetVar2Ex(ip, matchName, NULL, matches, XTL_LEAVE_ERR_MSG);
    Xtl_DecrRefCount(matches);
    Xtl_DecrRefCount(indices);
    return rc;
}

static int CmdSwitch(void *data, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    (void)data;
    static const char *const options[] = {
        "-exact", "-glob", "-integer", "-regexp", "-nocase", "-matchvar", "-indexvar", "--", NULL
    };
    enum { EXACT, GLOB, INTEGER, REGEXP, NOCASE, MATCHVAR, INDEXVAR, END };
    int mode = EXACT, chosenMode = 0;
    int at = 1, nocase = 0;
    const char *matchName = NULL, *indexName = NULL;
    for (; objc > 3 && at < objc && objv[at]->bytes[0] == '-'; ++at) {
        int option;
        if (Tcl_GetIndexFromObj(ip, objv[at], options, "option", 0, &option) != TCL_OK)
            return XTL_ERROR;
        if (option == END) { ++at; break; }
        if (option <= REGEXP) {
            if (chosenMode) return Xtl_SetError(ip, "bad option \"%s\": only one matching mode allowed", objv[at]->bytes);
            chosenMode = 1;
            mode = option;
        } else if (option == NOCASE) {
            nocase = 1;
        } else {
            const char *flag = objv[at]->bytes;
            if (++at >= objc) return Xtl_SetError(ip, "missing variable name after %s", flag);
            if (option == MATCHVAR) matchName = objv[at]->bytes;
            else indexName = objv[at]->bytes;
        }
    }
    if (at + 1 >= objc)
        return Xtl_WrongArgs(ip, "switch ?-option ...? string pattern body ... ?default body?");
    if (mode != REGEXP && (matchName || indexName))
        return Xtl_SetError(ip, "%s option requires -regexp option", matchName ? "-matchvar" : "-indexvar");
    if (mode == INTEGER && nocase)
        return Xtl_SetError(ip, "-nocase option not supported with -integer option");
    Tcl_WideInt intValue = 0;
    if (mode == INTEGER && Tcl_GetWideIntFromObj(ip, objv[at], &intValue) != TCL_OK)
        return XTL_ERROR;
    const char *text = objv[at++]->bytes;
    Xtl_Obj **list = NULL;
    Xtl_Obj *const *pairs = objv + at;
    int count = objc - at;
    if (count == 1) {
        if (Xtl_SplitList(ip, objv[at]->bytes, objv[at]->length, &list, &count) != XTL_OK)
            return XTL_ERROR;
        pairs = list;
    }
    int rc = XTL_OK;
    if (count % 2 || !count) {
        rc = Xtl_SetError(ip, count ? "extra switch pattern with no body" : "no switch patterns");
    } else if (strcmp(pairs[count - 1]->bytes, "-") == 0) {
        rc = Xtl_SetError(ip, "no body specified for pattern \"%s\"", pairs[count - 2]->bytes);
    } else {
        Xtl_ResetResult(ip);
        for (int i = 0; i < count; i += 2) {
            const char *pattern = pairs[i]->bytes;
            int match = i == count - 2 && strcmp(pattern, "default") == 0;
            if (match) rc = SwitchCaptures(ip, text, NULL, 0, matchName, indexName);
            if (!match && mode == EXACT)
                match = (nocase ? strcasecmp(pattern, text) : strcmp(pattern, text)) == 0;
            if (!match && mode == GLOB)
                match = Tcl_StringCaseMatch(text, pattern, nocase ? TCL_MATCH_NOCASE : 0);
            if (!match && mode == INTEGER) {
                Tcl_WideInt arm;
                rc = Tcl_GetWideIntFromObj(ip, pairs[i], &arm);
                if (rc != XTL_OK) break;
                match = intValue == arm;
            }
            if (!match && mode == REGEXP) {
                regex_t regex;
                int capture = matchName || indexName;
                int flags = REG_EXTENDED | (capture ? 0 : REG_NOSUB) | (nocase ? REG_ICASE : 0);
                if (regcomp(&regex, pattern, flags) != 0) {
                    rc = Xtl_SetError(ip, "couldn't compile regular expression pattern");
                    break;
                }
                size_t groups = capture ? regex.re_nsub + 1 : 0;
                regmatch_t *ranges = groups ? dt_calloc(groups, sizeof(*ranges)) : NULL;
                if (groups && !ranges) rc = XTL_ERROR;
                if (rc == XTL_OK) match = regexec(&regex, text, groups, ranges, 0) == 0;
                if (rc == XTL_OK && match)
                    rc = SwitchCaptures(ip, text, ranges, groups, matchName, indexName);
                dt_free(ranges);
                regfree(&regex);
            }
            if (rc != XTL_OK) break;
            if (!match) continue;
            while (strcmp(pairs[i + 1]->bytes, "-") == 0) i += 2;
            rc = Xtl_EvalObjEx(ip, pairs[i + 1], 0);
            break;
        }
    }
    if (list) Xtl_ReleaseWords(list, count);
    return rc;
}

void Xtl_ControlInit(Xtl_Interp *ip) {
    static int alternate;
    Xtl_CreateObjCommand(ip, "return", CmdReturn, NULL, NULL);
    Xtl_CreateObjCommand(ip, "break", CmdBreakContinue, NULL, NULL);
    Xtl_CreateObjCommand(ip, "continue", CmdBreakContinue, &alternate, NULL);
    Xtl_CreateObjCommand(ip, "error", CmdError, NULL, NULL);
    Xtl_CreateObjCommand(ip, "throw", CmdError, &alternate, NULL);
    Xtl_CreateObjCommand(ip, "if", CmdIf, NULL, NULL);
    Xtl_CreateObjCommand(ip, "while", CmdLoop, NULL, NULL);
    Xtl_CreateObjCommand(ip, "for", CmdLoop, &alternate, NULL);
    Xtl_CreateObjCommand(ip, "foreach", CmdForeach, NULL, NULL);
    Xtl_CreateObjCommand(ip, "lmap", CmdForeach, &alternate, NULL);
    Xtl_CreateObjCommand(ip, "catch", CmdCatch, NULL, NULL);
    Xtl_CreateObjCommand(ip, "try", CmdTry, NULL, NULL);
    Xtl_CreateObjCommand(ip, "switch", CmdSwitch, NULL, NULL);
}
