#include "internal.h"

#include <limits.h>

int Xtl_CommandVar(Xtl_Interp *ip, const char *name, Xtl_Obj **value, int write, int flags);
int Xtl_CommandStore(Xtl_Interp *ip, const char *name, Xtl_Obj **value);
int Xtl_MatchStrings(Xtl_Obj *pattern, Xtl_Obj *string, int nocase);

enum DictOp {
    APPEND, CREATE, EXISTS, FILTER, FOR, GET, GETDEF, INCR, INFO, KEYS,
    LAPPEND, MAP, MERGE, REMOVE, REPLACE, SET, SIZE, UNSET, UPDATE, VALUES, WITH
};

static int dict_result(Xtl_Interp *ip, Xtl_Obj *owned, int rc)
{
    if (rc == XTL_OK) {
        if (!owned) return Xtl_SetError(ip, "out of memory");
        Xtl_SetObjResult(ip, owned);
    }
    Xtl_DecrRefCount(owned);
    return rc;
}

static Xtl_Obj *dict_copy(Xtl_Obj *old)
{
    if (old) return Xtl_DuplicateObj(old);
    Xtl_Obj *dict = Tcl_NewDictObj();
    Xtl_IncrRefCount(dict);
    return dict;
}

static int dict_get_path(Xtl_Interp *ip, Xtl_Obj *dict, int depth, Xtl_Obj *const *keys,
                         int required, Xtl_Obj **result)
{
    for (int i = 0; i < depth; i++) {
        if (Tcl_DictObjGet(ip, dict, keys[i], &dict) != XTL_OK) return XTL_ERROR;
        if (!dict) {
            if (required) {
                const char *key = Xtl_GetString(keys[i]);
                Xtl_SetError(ip, "key \"%s\" not known in dictionary", key);
                Tcl_SetErrorCode(ip, "TCL", "LOOKUP", "DICT", key, NULL);
                return XTL_ERROR;
            }
            break;
        }
    }
    *result = dict;
    return XTL_OK;
}

static int dict_read(Xtl_Interp *ip, enum DictOp op, int objc, Xtl_Obj *const *objv)
{
    if (op == EXISTS && objc < 4) return Xtl_WrongArgs(ip, "dict exists dictionary key ?key ...?");
    if (op == GET && objc < 3) return Xtl_WrongArgs(ip, "dict get dictionary ?key ...?");
    if (op == GETDEF && objc < 5) return Xtl_WrongArgs(ip, "dict getdef dictionary ?key ...? key default");
    if (objc == 3) {
        Xtl_Obj *key, *value, *list = Xtl_NewListObj();
        Tcl_DictSearch search;
        int done, rc = Tcl_DictObjFirst(ip, objv[2], &search, &key, &value, &done);
        while (rc == XTL_OK && !done) {
            rc = Xtl_ListAppendObj(list, key);
            if (rc == XTL_OK) rc = Xtl_ListAppendObj(list, value);
            Tcl_DictObjNext(&search, &key, &value, &done);
        }
        Tcl_DictObjDone(&search);
        return dict_result(ip, list, rc);
    }
    Xtl_Obj *value = NULL;
    int depth = objc - 3 - (op == GETDEF);
    int rc = dict_get_path(op == EXISTS ? NULL : ip, objv[2], depth, objv + 3, op == GET, &value);
    if (op == EXISTS) return dict_result(ip, Xtl_NewIntObj(rc == XTL_OK && value != NULL), XTL_OK);
    if (rc != XTL_OK) return rc;
    Xtl_SetObjResult(ip, value ? value : objv[objc - 1]);
    return XTL_OK;
}

static int dict_build(Xtl_Interp *ip, enum DictOp op, int objc, Xtl_Obj *const *objv)
{
    if ((op == REPLACE || op == REMOVE) && objc < 3)
        return Xtl_WrongArgs(ip, op == REPLACE ? "dict replace dictionary ?key value ...?"
                                              : "dict remove dictionary ?key ...?");
    int start = op == REPLACE || op == REMOVE ? 3 : 2;
    if ((op == CREATE || op == REPLACE) && (objc - start) % 2)
        return Xtl_WrongArgs(ip, op == CREATE ? "dict create ?key value ...?"
                                             : "dict replace dictionary ?key value ...?");
    Xtl_Obj *dict = dict_copy(start == 3 ? objv[2] : NULL);
    if (!dict) return Xtl_SetError(ip, "out of memory");
    Tcl_Size size;
    int rc = Tcl_DictObjSize(ip, dict, &size);
    for (int i = start; i < objc && rc == XTL_OK;) {
        if (op == REMOVE) {
            rc = Tcl_DictObjRemove(ip, dict, objv[i++]);
        } else if (op == MERGE) {
            Xtl_Obj *key, *value;
            Tcl_DictSearch search;
            int done;
            rc = Tcl_DictObjFirst(ip, objv[i++], &search, &key, &value, &done);
            while (rc == XTL_OK && !done) {
                rc = Tcl_DictObjPut(ip, dict, key, value);
                Tcl_DictObjNext(&search, &key, &value, &done);
            }
            Tcl_DictObjDone(&search);
        } else {
            rc = Tcl_DictObjPut(ip, dict, objv[i], objv[i + 1]);
            i += 2;
        }
    }
    return dict_result(ip, dict, rc);
}

static int dict_concat(Xtl_Interp *ip, Xtl_Obj *dict, Xtl_Obj *key,
                       Xtl_Obj *old, int objc, Xtl_Obj *const *objv)
{
    int oldLength = 0;
    const char *prefix = Xtl_GetStringFromObj(old, &oldLength);
    int length = oldLength;
    for (int i = 0; i < objc; i++) {
        int part;
        Xtl_GetStringFromObj(objv[i], &part);
        if (part > INT_MAX - length) return Xtl_SetError(ip, "resulting string too large");
        length += part;
    }
    Xtl_Obj *value = Xtl_NewObjWithBytes(NULL, length);
    if (!value) return Xtl_SetError(ip, "out of memory");
    memcpy(value->bytes, prefix, (size_t)oldLength);
    int offset = oldLength;
    for (int i = 0; i < objc; i++) {
        memcpy(value->bytes + offset, objv[i]->bytes, (size_t)objv[i]->length);
        offset += objv[i]->length;
    }
    int rc = Tcl_DictObjPut(ip, dict, key, value);
    Xtl_DecrRefCount(value);
    return rc;
}

static int dict_increment(Xtl_Interp *ip, Xtl_Obj *dict, Xtl_Obj *key,
                          Xtl_Obj *value, Xtl_Obj *amount)
{
    Xtl_Obj *base = value ? value : Xtl_NewIntObj(0);
    Xtl_Obj *step = amount ? amount : Xtl_NewIntObj(1);
    Xtl_Obj *sum = NULL;
    int rc = base && step ? Xtl_AddIntegers(ip, base, step, &sum)
                          : Xtl_SetError(ip, "out of memory");
    if (rc == XTL_OK) rc = Tcl_DictObjPut(ip, dict, key, !value && amount ? amount : sum);
    if (!value) Xtl_DecrRefCount(base);
    if (!amount) Xtl_DecrRefCount(step);
    Xtl_DecrRefCount(sum);
    return rc;
}

static int dict_modify(Xtl_Interp *ip, enum DictOp op, int objc, Xtl_Obj *const *objv)
{
    if (op == SET && objc < 5) return Xtl_WrongArgs(ip, "dict set dictVarName key ?key ...? value");
    if (op == UNSET && objc < 4) return Xtl_WrongArgs(ip, "dict unset dictVarName key ?key ...?");
    if (op == APPEND && objc < 4) return Xtl_WrongArgs(ip, "dict append dictVarName key ?string ...?");
    if (op == LAPPEND && objc < 4) return Xtl_WrongArgs(ip, "dict lappend dictVarName key ?value ...?");
    if (op == INCR && (objc < 4 || objc > 5)) return Xtl_WrongArgs(ip, "dict incr dictVarName key ?increment?");
    const char *name = Xtl_GetString(objv[2]);
    Xtl_Obj *old;
    if (Xtl_CommandVar(ip, name, &old, 0, 0) != XTL_OK) return XTL_ERROR;
    Xtl_Obj *dict = dict_copy(old);
    if (!dict) return Xtl_SetError(ip, "out of memory");
    int rc;
    if (op == SET) {
        rc = Tcl_DictObjPutKeyList(ip, dict, objc - 4, objv + 3, objv[objc - 1]);
    } else if (op == UNSET) {
        Xtl_Obj *parent = NULL;
        rc = dict_get_path(ip, dict, objc - 4, objv + 3, 1, &parent);
        if (rc == XTL_OK) rc = Tcl_DictObjRemoveKeyList(ip, dict, objc - 3, objv + 3);
    } else {
        Xtl_Obj *value = NULL;
        rc = Tcl_DictObjGet(ip, dict, objv[3], &value);
        if (rc == XTL_OK && op == APPEND && (objc > 4 || !value)) {
            rc = dict_concat(ip, dict, objv[3], value, objc - 4, objv + 4);
        } else if (rc == XTL_OK && op == LAPPEND && (objc > 4 || !value)) {
            Xtl_Obj *list = value ? Xtl_DuplicateObj(value) : Xtl_NewListObj();
            if (!list) rc = XTL_ERROR;
            if (rc == XTL_OK && objc > 4) {
                Tcl_Size length;
                rc = Tcl_ListObjLength(ip, list, &length);
                if (rc == XTL_OK) rc = Tcl_ListObjReplace(ip, list, length, 0, objc - 4, objv + 4);
            }
            if (rc == XTL_OK) rc = Tcl_DictObjPut(ip, dict, objv[3], list);
            Xtl_DecrRefCount(list);
        } else if (rc == XTL_OK && op == INCR)
            rc = dict_increment(ip, dict, objv[3], value, objc == 5 ? objv[4] : NULL);
    }
    if (rc == XTL_OK) rc = Xtl_CommandStore(ip, name, &dict);
    return dict_result(ip, dict, rc);
}

static int filter_mode(Xtl_Obj *arg)
{
    const char *name = Xtl_GetString(arg);
    if (arg->length && !strncmp(name, "key", (size_t)arg->length)) return KEYS;
    if (arg->length && !strncmp(name, "value", (size_t)arg->length)) return VALUES;
    if (arg->length && !strncmp(name, "script", (size_t)arg->length)) return FOR;
    return -1;
}

static int dict_iterate(Xtl_Interp *ip, enum DictOp op, int objc, Xtl_Obj *const *objv)
{
    int filter = -1;
    if (op == FILTER) {
        if (objc < 4) return Xtl_WrongArgs(ip, "dict filter dictionaryValue filterType ?arg ...?");
        filter = filter_mode(objv[3]);
        if (filter < 0) {
            const char *type = Xtl_GetString(objv[3]);
            Xtl_SetError(ip, "%s filterType \"%s\": must be key, script, or value",
                         *type ? "bad" : "ambiguous", type);
            Tcl_SetErrorCode(ip, "TCL", "LOOKUP", "INDEX", "filterType", type, NULL);
            return XTL_ERROR;
        }
        if (filter == FOR && objc != 6)
            return Xtl_WrongArgs(ip, "dict filter dictionaryValue script {keyVar valueVar} script");
    } else if ((op == FOR || op == MAP) && objc != 5) {
        return Xtl_WrongArgs(ip, op == FOR ? "dict for {keyVar valueVar} dictionary body"
                                          : "dict map {keyVar valueVar} dictionary body");
    } else if ((op == KEYS || op == VALUES) && (objc < 3 || objc > 4)) {
        return Xtl_WrongArgs(ip, op == KEYS ? "dict keys dictionary ?pattern?" : "dict values dictionary ?pattern?");
    }
    Xtl_Obj *dict = objv[op == FOR || op == MAP ? 3 : 2];
    Xtl_Obj *variables = op == FOR || op == MAP ? objv[2] : filter == FOR ? objv[4] : NULL;
    Tcl_Obj **names = NULL;
    if (variables) {
        Tcl_Size nameCount;
        if (Tcl_ListObjGetElements(ip, variables, &nameCount, &names) != XTL_OK) return XTL_ERROR;
        if (nameCount != 2) return Xtl_SetError(ip, "must have exactly two variable names");
    }
    Xtl_Obj *result = op == MAP || op == FILTER ? dict_copy(NULL) : Xtl_NewListObj();
    if (!result) return Xtl_SetError(ip, "out of memory");
    Xtl_Obj *key, *value;
    Tcl_DictSearch search;
    int done, rc = Tcl_DictObjFirst(ip, dict, &search, &key, &value, &done);
    while (rc == XTL_OK && !done) {
        if (variables) {
            rc = Xtl_CommandVar(ip, Xtl_GetString(names[0]), &key, 1, XTL_LEAVE_ERR_MSG);
            if (rc == XTL_OK) rc = Xtl_CommandVar(ip, Xtl_GetString(names[1]), &value, 1, XTL_LEAVE_ERR_MSG);
            if (rc != XTL_OK) break;
            rc = Xtl_EvalObjEx(ip, objv[objc - 1], 0);
            if (rc == XTL_BREAK) {
                rc = XTL_OK;
                break;
            }
            if (rc == XTL_CONTINUE) rc = XTL_OK;
            else if (rc == XTL_OK && op == MAP) {
                Xtl_Obj *mapped = Xtl_GetObjResult(ip), *newKey = NULL;
                Xtl_IncrRefCount(mapped);
                rc = Xtl_CommandVar(ip, Xtl_GetString(names[0]), &newKey, 0, XTL_LEAVE_ERR_MSG);
                if (rc == XTL_OK) rc = Tcl_DictObjPut(ip, result, newKey, mapped);
                Xtl_DecrRefCount(mapped);
            } else if (rc == XTL_OK && op == FILTER) {
                int keep;
                rc = Tcl_GetBooleanFromObj(ip, Xtl_GetObjResult(ip), &keep);
                if (rc == XTL_OK && keep) rc = Tcl_DictObjPut(ip, result, key, value);
            }
        } else if (op == FILTER) {
            Xtl_Obj *candidate = filter == KEYS ? key : value;
            for (int i = 4; i < objc; i++) {
                if (Xtl_MatchStrings(objv[i], candidate, 0)) {
                    rc = Tcl_DictObjPut(ip, result, key, value);
                    break;
                }
            }
        } else {
            Xtl_Obj *candidate = op == KEYS ? key : value;
            if (objc == 3 || Xtl_MatchStrings(objv[3], candidate, 0))
                rc = Xtl_ListAppendObj(result, candidate);
        }
        Tcl_DictObjNext(&search, &key, &value, &done);
    }
    Tcl_DictObjDone(&search);
    return dict_result(ip, result, rc);
}

static int dict_export_var(Xtl_Interp *ip, Xtl_Obj *dict, Xtl_Obj *key, Xtl_Obj *name)
{
    Xtl_Obj *value;
    int rc = Tcl_DictObjGet(ip, dict, key, &value);
    if (rc != XTL_OK) return rc;
    if (value) return Xtl_CommandVar(ip, Xtl_GetString(name), &value, 1, XTL_LEAVE_ERR_MSG);
    Xtl_UnsetVar(ip, Xtl_GetString(name), 0);
    return XTL_OK;
}

static int dict_import_var(Xtl_Interp *ip, Xtl_Obj *dict, Xtl_Obj *key, Xtl_Obj *name)
{
    Xtl_Obj *value;
    int rc = Xtl_CommandVar(ip, Xtl_GetString(name), &value, 0, 0);
    if (rc != XTL_OK) return rc;
    return value ? Tcl_DictObjPut(ip, dict, key, value) : Tcl_DictObjRemove(ip, dict, key);
}

static int dict_bind(Xtl_Interp *ip, enum DictOp op, int objc, Xtl_Obj *const *objv)
{
    int with = op == WITH;
    if (!with && (objc < 6 || (objc & 1)))
        return Xtl_WrongArgs(ip, "dict update dictVarName key varName ?key varName ...? body");
    if (with && objc < 4) return Xtl_WrongArgs(ip, "dict with dictVarName ?key ...? body");
    int depth = with ? objc - 4 : 0;
    const char *name = Xtl_GetString(objv[2]);
    Xtl_Obj *root, *leaf = NULL, *keys = NULL;
    int rc = Xtl_CommandVar(ip, name, &root, 0, XTL_LEAVE_ERR_MSG);
    if (rc != XTL_OK) return rc;
    Xtl_IncrRefCount(root);
    rc = dict_get_path(ip, root, depth, objv + 3, 1, &leaf);
    Tcl_Size count;
    if (rc == XTL_OK) rc = Tcl_DictObjSize(ip, leaf, &count);
    if (rc == XTL_OK && with) {
        keys = Xtl_NewListObj();
        Xtl_Obj *key, *value;
        Tcl_DictSearch search;
        int done;
        rc = Tcl_DictObjFirst(ip, leaf, &search, &key, &value, &done);
        while (rc == XTL_OK && !done) {
            rc = Xtl_ListAppendObj(keys, key);
            if (rc == XTL_OK) rc = Xtl_CommandVar(ip, Xtl_GetString(key), &value, 1, XTL_LEAVE_ERR_MSG);
            Tcl_DictObjNext(&search, &key, &value, &done);
        }
        Tcl_DictObjDone(&search);
    } else if (rc == XTL_OK) {
        for (int i = 3; i < objc - 1 && rc == XTL_OK; i += 2)
            rc = dict_export_var(ip, leaf, objv[i], objv[i + 1]);
    }
    Xtl_DecrRefCount(root);
    if (rc != XTL_OK) {
        Xtl_DecrRefCount(keys);
        return rc;
    }
    int body = Xtl_EvalObjEx(ip, objv[objc - 1], 0);
    Tcl_InterpState state = Tcl_SaveInterpState(ip, body);
    if (!state) {
        Xtl_DecrRefCount(keys);
        return Xtl_SetError(ip, "out of memory");
    }
    rc = Xtl_CommandVar(ip, name, &root, 0, 0);
    Xtl_IncrRefCount(root);
    leaf = NULL;
    if (rc == XTL_OK && root) rc = dict_get_path(ip, root, depth, objv + 3, 0, &leaf);
    if (rc == XTL_OK && leaf) {
        Xtl_Obj *copy = dict_copy(leaf);
        rc = copy ? Tcl_DictObjSize(ip, copy, &count) : Xtl_SetError(ip, "out of memory");
        if (rc == XTL_OK && with) {
            Xtl_Obj **items;
            rc = Tcl_ListObjGetElements(ip, keys, &count, &items);
            for (Tcl_Size i = 0; i < count && rc == XTL_OK; i++)
                rc = dict_import_var(ip, copy, items[i], items[i]);
        } else if (rc == XTL_OK) {
            for (int i = 3; i < objc - 1 && rc == XTL_OK; i += 2)
                rc = dict_import_var(ip, copy, objv[i], objv[i + 1]);
        }
        if (rc == XTL_OK && depth) {
            Xtl_Obj *newRoot = dict_copy(root);
            rc = newRoot ? Tcl_DictObjPutKeyList(ip, newRoot, depth, objv + 3, copy) : XTL_ERROR;
            Xtl_DecrRefCount(copy);
            copy = newRoot;
        }
        if (rc == XTL_OK) rc = Xtl_CommandVar(ip, name, &copy, 1, XTL_LEAVE_ERR_MSG);
        Xtl_DecrRefCount(copy);
    }
    Xtl_DecrRefCount(root);
    Xtl_DecrRefCount(keys);
    if (rc == XTL_OK) return Tcl_RestoreInterpState(ip, state);
    Tcl_DiscardInterpState(state);
    return rc;
}

static int cmd_dict(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    (void)cd;
    static const struct { const char *name; enum DictOp op; } subcommands[] = {
        {"append", APPEND}, {"create", CREATE}, {"exists", EXISTS}, {"filter", FILTER}, {"for", FOR},
        {"get", GET}, {"getdef", GETDEF}, {"getwithdefault", GETDEF}, {"incr", INCR}, {"info", INFO},
        {"keys", KEYS}, {"lappend", LAPPEND}, {"map", MAP}, {"merge", MERGE}, {"remove", REMOVE},
        {"replace", REPLACE}, {"set", SET}, {"size", SIZE}, {"unset", UNSET}, {"update", UPDATE},
        {"values", VALUES}, {"with", WITH}
    };
    if (objc < 2) return Xtl_WrongArgs(ip, "dict subcommand ?arg ...?");
    const char *name = Xtl_GetString(objv[1]);
    int op = -1;
    for (size_t i = 0; objv[1]->length && i < sizeof(subcommands) / sizeof(*subcommands); i++) {
        if (!strncmp(name, subcommands[i].name, (size_t)objv[1]->length)) {
            if (strlen(subcommands[i].name) == (size_t)objv[1]->length) {
                op = subcommands[i].op;
                break;
            }
            op = op == -1 ? (int)subcommands[i].op : -2;
        }
    }
    switch (op) {
    case GET: case EXISTS: case GETDEF:
        return dict_read(ip, (enum DictOp)op, objc, objv);
    case CREATE: case MERGE: case REMOVE: case REPLACE:
        return dict_build(ip, (enum DictOp)op, objc, objv);
    case APPEND: case INCR: case LAPPEND: case SET: case UNSET:
        return dict_modify(ip, (enum DictOp)op, objc, objv);
    case FILTER: case FOR: case KEYS: case MAP: case VALUES:
        return dict_iterate(ip, (enum DictOp)op, objc, objv);
    case UPDATE: case WITH:
        return dict_bind(ip, (enum DictOp)op, objc, objv);
    case SIZE: case INFO: {
        if (objc != 3) return Xtl_WrongArgs(ip, op == SIZE ? "dict size dictionary" : "dict info dictionary");
        Tcl_Size size;
        if (Tcl_DictObjSize(ip, objv[2], &size) != XTL_OK) return XTL_ERROR;
        return dict_result(ip, op == SIZE ? Xtl_NewIntObj((long)size)
                                         : Xtl_ObjPrintf("%td entries in ordered dictionary", size), XTL_OK);
    }
    }
    Xtl_SetError(ip, "unknown or ambiguous subcommand \"%s\": must be append, create, exists, filter, for, get, getdef, "
                        "getwithdefault, incr, info, keys, lappend, map, merge, remove, replace, set, size, "
                        "unset, update, values, or with", name);
    Tcl_SetErrorCode(ip, "TCL", "LOOKUP", "SUBCOMMAND", name, NULL);
    return XTL_ERROR;
}

int Xtl_DictInit(Xtl_Interp *ip)
{
    return Xtl_CreateObjCommand(ip, "dict", cmd_dict, NULL, NULL);
}
