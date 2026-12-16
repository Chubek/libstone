#include "scope.h"
#include "tclTomMath.h"

#include <ctype.h>
#include <limits.h>
#include <math.h>
#include <regex.h>
#include <stdlib.h>
#include <string.h>

/* Shared by the string and dictionary commands. End is supplied by the
 * caller: insertion commands interpret it as the slot after the last item. */
int Xtl_CommandIndex(Xtl_Interp *ip, Xtl_Obj *obj, int end, int *index)
{
    Tcl_Size value;
    int rc = Tcl_GetIntForIndex(ip, obj, end, &value);
    if (rc == XTL_OK) *index = value > INT_MAX ? INT_MAX : value < INT_MIN ? INT_MIN : (int)value;
    return rc;
}

int Xtl_CommandVar(Xtl_Interp *ip, const char *name, Xtl_Obj **value, int write, int flags)
{
    if (write) return Xtl_SetVar2Ex(ip, name, NULL, *value, flags);
    *value = Xtl_GetVar2Ex(ip, name, NULL, flags);
    return *value || !(flags & XTL_LEAVE_ERR_MSG) ? XTL_OK : XTL_ERROR;
}

int Xtl_CommandStore(Xtl_Interp *ip, const char *name, Xtl_Obj **value)
{
    Xtl_Obj *stored = NULL;
    int rc = Xtl_SetVarResult(ip, name, NULL, *value, XTL_LEAVE_ERR_MSG, &stored);
    if (rc == XTL_OK) {
        Xtl_IncrRefCount(stored);
        Xtl_DecrRefCount(*value);
        *value = stored;
    }
    return rc;
}

static void release_items(Xtl_Obj **items, int count)
{
    for (int i = 0; i < count; i++) Xtl_DecrRefCount(items[i]);
    dt_free(items);
}

static int split_list(Xtl_Interp *ip, Xtl_Obj *list, Xtl_Obj ***items, int *count)
{
    int length;
    const char *bytes = Xtl_GetStringFromObj(list, &length);
    return Xtl_SplitList(ip, bytes, length, items, count);
}

static int append_items(Xtl_Obj *list, Xtl_Obj *const *items, int count)
{
    for (int i = 0; i < count; i++) {
        if (Xtl_ListAppendObj(list, items[i]) != XTL_OK) return XTL_ERROR;
    }
    return XTL_OK;
}

static int list_result(Xtl_Interp *ip, Xtl_Obj *result, int rc)
{
    if (!result && rc == XTL_OK) return Xtl_SetError(ip, "out of memory");
    if (rc == XTL_OK) Xtl_SetObjResult(ip, result);
    Xtl_DecrRefCount(result);
    return rc;
}

static int cmd_list(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    (void)cd;
    Xtl_Obj *result = Tcl_NewListObj(objc - 1, objv + 1);
    Xtl_IncrRefCount(result);
    return list_result(ip, result, XTL_OK);
}

static int cmd_llength(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    (void)cd;
    Tcl_Size length;
    if (objc != 2) return Xtl_WrongArgs(ip, "llength list");
    if (Tcl_ListObjLength(ip, objv[1], &length) != XTL_OK) return XTL_ERROR;
    return list_result(ip, Xtl_NewIntObj(length), XTL_OK);
}

static int list_indices(Xtl_Interp *ip, Xtl_Obj ***allocated, Xtl_Obj *const **indices, int *count)
{
    int ignored;
    *allocated = NULL;
    if (*count != 1 || Xtl_CommandIndex(NULL, (*indices)[0], 0, &ignored) == XTL_OK)
        return XTL_OK;
    int rc = split_list(ip, (*indices)[0], allocated, count);
    if (rc == XTL_OK) *indices = *allocated;
    return rc;
}

static int list_select(Xtl_Interp *ip, Xtl_Obj *list, Xtl_Obj *const *indices,
                       int count, int strict, Xtl_Obj **selected)
{
    Xtl_IncrRefCount(list);
    for (int i = 0; i < count; i++) {
        Xtl_Obj **items = NULL;
        Tcl_Size length = 0;
        int rc = list ? Tcl_ListObjGetElements(ip, list, &length, &items) : XTL_OK;
        int index;
        if (rc == XTL_OK) rc = Xtl_CommandIndex(ip, indices[i], (int)length - 1, &index);
        Xtl_Obj *next = NULL;
        if (rc == XTL_OK && index >= 0 && index < length) next = items[index];
        else if (rc == XTL_OK && strict)
            rc = Xtl_SetError(ip, "list index out of range");
        Xtl_IncrRefCount(next);
        Xtl_DecrRefCount(list);
        list = next;
        if (rc != XTL_OK) return rc;
    }
    *selected = list;
    return XTL_OK;
}

static int cmd_lindex(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    (void)cd;
    if (objc < 2) return Xtl_WrongArgs(ip, "lindex list ?index ...?");
    Xtl_Obj **allocated, *selected = NULL;
    Xtl_Obj *const *indices = objv + 2;
    int count = objc - 2;
    if (list_indices(ip, &allocated, &indices, &count) != XTL_OK) return XTL_ERROR;
    int rc = list_select(ip, objv[1], indices, count, 0, &selected);
    if (allocated) release_items(allocated, count);
    if (rc == XTL_OK && !selected) selected = Xtl_NewListObj();
    return list_result(ip, selected, rc);
}

static int cmd_lappend(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    (void)cd;
    if (objc < 2) return Xtl_WrongArgs(ip, "lappend varName ?value ...?");
    const char *name = objv[1]->bytes;
    Xtl_Obj *old;
    if (Xtl_CommandVar(ip, name, &old, 0, 0) != XTL_OK) return XTL_ERROR;
    if (old && objc == 2) {
        Xtl_SetObjResult(ip, old);
        return XTL_OK;
    }
    Xtl_Obj *result = old ? Xtl_DuplicateObj(old) : Xtl_NewListObj();
    int rc = Tcl_ListObjReplace(ip, result, PTRDIFF_MAX, 0, objc - 2, objv + 2);
    if (rc == XTL_OK) rc = Xtl_CommandStore(ip, name, &result);
    return list_result(ip, result, rc);
}

enum ListSlice { RANGE, INSERT, REPLACE, REVERSE, REMOVE, EDIT };

static int cmd_slice(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    enum ListSlice op = *(const enum ListSlice *)cd;
    static const char *const usage[] = {
        "lrange list first last", "linsert list index ?element ...?",
        "lreplace list first last ?element ...?", "lreverse list", "lremove list ?index ...?",
        "ledit listVar first last ?value ...?"
    };
    if (objc < (op == INSERT ? 3 : op == RANGE || op == REPLACE || op == EDIT ? 4 : 2)
            || (op == RANGE && objc != 4) || (op == REVERSE && objc != 2))
        return Xtl_WrongArgs(ip, usage[op]);
    Xtl_Obj *source = objv[1];
    if (op == EDIT && Xtl_CommandVar(ip, source->bytes, &source, 0, XTL_LEAVE_ERR_MSG) != XTL_OK)
        return XTL_ERROR;
    Xtl_Obj **items;
    int count;
    if (split_list(ip, source, &items, &count) != XTL_OK) return XTL_ERROR;
    int first = 0, last = -1;
    int rc = XTL_OK;
    if (op == RANGE || op == INSERT || op == REPLACE || op == EDIT)
        rc = Xtl_CommandIndex(ip, objv[2], op == INSERT ? count : count - 1, &first);
    if (rc == XTL_OK && (op == RANGE || op == REPLACE || op == EDIT))
        rc = Xtl_CommandIndex(ip, objv[3], count - 1, &last);
    if (first < 0) first = 0;
    if (first > count) first = count;
    if (last >= count) last = count - 1;
    Xtl_Obj *result = NULL;
    if (rc == XTL_OK) {
        result = Xtl_NewListObj();
        if (!result) rc = XTL_ERROR;
    }
    if (rc == XTL_OK && op == RANGE && first <= last) {
        rc = append_items(result, items + first, last - first + 1);
    } else if (rc == XTL_OK && (op == INSERT || op == REPLACE || op == EDIT)) {
        int insert = op == INSERT ? 3 : 4;
        int suffix = last >= first ? last + 1 : first;
        rc = append_items(result, items, first);
        if (rc == XTL_OK) rc = append_items(result, objv + insert, objc - insert);
        if (rc == XTL_OK) rc = append_items(result, items + suffix, count - suffix);
    } else if (rc == XTL_OK && op == REVERSE) {
        for (int i = count - 1; i >= 0 && rc == XTL_OK; i--)
            rc = Xtl_ListAppendObj(result, items[i]);
    } else if (rc == XTL_OK && op == REMOVE) {
        unsigned char *removed = dt_malloc((size_t)count + 1);
        if (!removed) rc = XTL_ERROR;
        else {
            memset(removed, 0, (size_t)count);
            for (int i = 2; i < objc && rc == XTL_OK; i++) {
                int index;
                rc = Xtl_CommandIndex(ip, objv[i], count - 1, &index);
                if (rc == XTL_OK && index >= 0 && index < count) removed[index] = 1;
            }
            for (int i = 0; i < count && rc == XTL_OK; i++) {
                if (!removed[i]) rc = Xtl_ListAppendObj(result, items[i]);
            }
            dt_free(removed);
        }
    }
    release_items(items, count);
    if (rc == XTL_OK && op == EDIT) rc = Xtl_CommandStore(ip, objv[1]->bytes, &result);
    return list_result(ip, result, rc);
}

static int cmd_lrepeat(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    (void)cd;
    Tcl_Size count;
    if (objc < 2) return Xtl_WrongArgs(ip, "lrepeat count ?element ...?");
    if (Tcl_GetSizeIntFromObj(ip, objv[1], &count) != XTL_OK) return XTL_ERROR;
    if (count < 0) return Xtl_SetError(ip, "negative count");
    if (objc > 2 && count > INT_MAX / (objc - 2))
        return Xtl_SetError(ip, "resulting list too large");
    Xtl_Obj *result = NULL;
    int rc = Tcl_ListObjRepeat(ip, count, objc - 2, objv + 2, &result);
    Xtl_IncrRefCount(result);
    return list_result(ip, result, rc);
}

static int sequence_count(Xtl_Interp *ip, long double count, int *out)
{
    if (!isfinite(count) || count > INT_MAX / 2)
        return Xtl_SetError(ip, "resulting list too large");
    *out = count > 0 ? (int)count : 0;
    return XTL_OK;
}

static int sequence_integer(Xtl_Interp *ip, Xtl_Obj *first, Xtl_Obj *last, Xtl_Obj *step,
                            int haveCount, int *count, Xtl_Obj **result)
{
    mp_int current = {0}, limit = {0}, delta = {0}, distance = {0};
    int rc = first ? Tcl_GetBignumFromObj(ip, first, &current)
                   : mp_init_i64(&current, 0) == MP_OKAY ? XTL_OK : XTL_ERROR;
    if (rc == XTL_OK && !haveCount) rc = Tcl_GetBignumFromObj(ip, last, &limit);
    if (rc == XTL_OK)
        rc = step ? Tcl_GetBignumFromObj(ip, step, &delta)
                  : mp_init_i64(&delta, !haveCount && mp_cmp(&current, &limit) == MP_GT ? -1 : 1)
                        == MP_OKAY ? XTL_OK : XTL_ERROR;
    if (rc == XTL_OK && !haveCount) {
        int direction = (int)mp_cmp(&limit, &current);
        if (mp_iszero(&delta)) *count = 1;
        else if (direction && (direction < 0) != (mp_isneg(&delta) == MP_YES)) *count = 0;
        else if (mp_init(&distance) != MP_OKAY ||
                 mp_sub(&limit, &current, &distance) != MP_OKAY ||
                 mp_div(&distance, &delta, &distance, NULL) != MP_OKAY)
            rc = Xtl_SetError(ip, "out of memory");
        else if (mp_count_bits(&distance) > 31 || mp_get_mag_u64(&distance) >= INT_MAX / 2)
            rc = Xtl_SetError(ip, "resulting list too large");
        else *count = (int)mp_get_i32(&distance) + 1;
    }
    Xtl_Obj **items = NULL;
    if (rc == XTL_OK && *count) {
        items = dt_malloc(sizeof(*items) * (size_t)*count);
        if (!items) rc = Xtl_SetError(ip, "out of memory");
    }
    int built = 0;
    for (int i = 0; i < *count && rc == XTL_OK; i++) {
        mp_int copy;
        if (mp_init_copy(&copy, &current) != MP_OKAY) {
            rc = Xtl_SetError(ip, "out of memory");
            break;
        }
        items[i] = Tcl_NewBignumObj(&copy);
        mp_clear(&copy);
        if (!items[i]) {
            rc = Xtl_SetError(ip, "out of memory");
            break;
        }
        Xtl_IncrRefCount(items[i]);
        built++;
        if (i + 1 < *count && mp_add(&current, &delta, &current) != MP_OKAY)
            rc = Xtl_SetError(ip, "out of memory");
    }
    if (rc == XTL_OK) {
        *result = Tcl_NewListObj(*count, items);
        Xtl_IncrRefCount(*result);
    }
    release_items(items, built);
    mp_clear_multi(&current, &limit, &delta, &distance, NULL);
    return rc;
}

static int sequence_real(Xtl_Interp *ip, Xtl_Obj *first, Xtl_Obj *last, Xtl_Obj *step,
                         int haveCount, int count, Xtl_Obj **result)
{
    double start = 0, end = 0, delta = 1;
    int rc = first ? Tcl_GetDoubleFromObj(ip, first, &start) : XTL_OK;
    if (rc == XTL_OK && !haveCount) rc = Tcl_GetDoubleFromObj(ip, last, &end);
    if (rc == XTL_OK && step) rc = Tcl_GetDoubleFromObj(ip, step, &delta);
    else if (!haveCount && start > end) delta = -1;
    if (rc != XTL_OK) return rc;
    if (!isfinite(start) || !isfinite(end) || !isfinite(delta))
        return Xtl_SetError(ip, "sequence values must be finite");
    if (!haveCount) {
        long double distance = delta ? ((long double)end - start) / delta : 0;
        rc = sequence_count(ip, distance < 0 ? 0 : floorl(distance + 1e-12L) + 1, &count);
        if (rc != XTL_OK) return rc;
    }
    Xtl_Obj **items = NULL;
    if (count) {
        items = dt_malloc(sizeof(*items) * (size_t)count);
        if (!items) return Xtl_SetError(ip, "out of memory");
    }
    int built = 0;
    while (built < count) {
        items[built] = Xtl_NewDoubleObj(start + built * delta);
        if (!items[built]) break;
        built++;
    }
    if (built == count) {
        *result = Tcl_NewListObj(count, items);
        Xtl_IncrRefCount(*result);
    }
    release_items(items, built);
    return built == count ? XTL_OK : Xtl_SetError(ip, "out of memory");
}

static int cmd_lseq(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    (void)cd;
    const char *usage = "lseq n ??op? n ??by? n??";
    if (objc < 2 || objc > 6) return Xtl_WrongArgs(ip, usage);
    Xtl_Obj *first = NULL, *last = objv[1], *step = NULL, *result = NULL;
    int haveCount = 1, count = 0, at = 2;
    if (at < objc && strcmp(Xtl_GetString(objv[at]), "by")) {
        const char *operand = Xtl_GetString(objv[at]);
        first = objv[1];
        haveCount = !strcmp(operand, "count");
        if (haveCount || !strcmp(operand, "..") || !strcmp(operand, "to")) at++;
        if (at == objc) return Xtl_SetError(ip, "missing \"%s\" value.", operand);
        last = objv[at++];
    }
    if (at < objc && !strcmp(Xtl_GetString(objv[at]), "by")) {
        at++;
        if (at == objc) return Xtl_SetError(ip, "missing \"by\" value.");
    }
    if (at < objc) step = objv[at++];
    if (at != objc) return Xtl_WrongArgs(ip, usage);
    int firstType = TCL_NUMBER_INT, lastType, stepType = TCL_NUMBER_INT;
    if ((first && Tcl_GetNumberFromObj(ip, first, NULL, &firstType) != XTL_OK) ||
        Tcl_GetNumberFromObj(ip, last, NULL, &lastType) != XTL_OK ||
        (step && Tcl_GetNumberFromObj(ip, step, NULL, &stepType) != XTL_OK))
        return XTL_ERROR;
    if (haveCount) {
        double length;
        if (Tcl_GetDoubleFromObj(ip, last, &length) != XTL_OK) return XTL_ERROR;
        if (isfinite(length) && trunc(length) != length) return Xtl_SetError(ip, "count must be an integer");
        if (sequence_count(ip, length, &count) != XTL_OK) return XTL_ERROR;
    }
    int real = firstType == TCL_NUMBER_DOUBLE || firstType == TCL_NUMBER_NAN ||
               stepType == TCL_NUMBER_DOUBLE || stepType == TCL_NUMBER_NAN ||
               (!haveCount && (lastType == TCL_NUMBER_DOUBLE || lastType == TCL_NUMBER_NAN));
    int rc = real ? sequence_real(ip, first, last, step, haveCount, count, &result)
                  : sequence_integer(ip, first, last, step, haveCount, &count, &result);
    return list_result(ip, result, rc);
}

static int cmd_lassign(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    (void)cd;
    if (objc < 2) return Xtl_WrongArgs(ip, "lassign list ?varName ...?");
    Xtl_Obj **items;
    int count;
    if (split_list(ip, objv[1], &items, &count) != XTL_OK) return XTL_ERROR;
    Xtl_Obj *empty = Xtl_NewListObj(), *result = Xtl_NewListObj();
    int rc = empty && result ? XTL_OK : XTL_ERROR;
    for (int i = 0; i < objc - 2 && rc == XTL_OK; i++) {
        Xtl_Obj *value = i < count ? items[i] : empty;
        rc = Xtl_CommandVar(ip, objv[i + 2]->bytes, &value, 1, XTL_LEAVE_ERR_MSG);
    }
    if (rc == XTL_OK && objc - 2 < count)
        rc = append_items(result, items + objc - 2, count - (objc - 2));
    Xtl_DecrRefCount(empty);
    release_items(items, count);
    return list_result(ip, result, rc);
}

typedef struct {
    Xtl_Obj **names, **values;
    int nameCount, valueCount, next;
} FilterList;

static int cmd_lfilter(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    (void)cd;
    if (objc < 4 || objc % 2)
        return Xtl_WrongArgs(ip, "lfilter varList list ?varList list ...? body");
    int count = (objc - 2) / 2, iterations = 0;
    FilterList *lists = dt_calloc((size_t)count, sizeof(*lists));
    Xtl_Obj *empty = Xtl_NewStringObj("", 0), *result = Xtl_NewListObj();
    int rc = lists && empty && result ? XTL_OK : Xtl_SetError(ip, "out of memory");
    for (int i = 0; i < count && rc == XTL_OK; i++) {
        FilterList *list = lists + i;
        rc = split_list(ip, objv[1 + 2 * i], &list->names, &list->nameCount);
        if (rc == XTL_OK && !list->nameCount)
            rc = Xtl_SetError(ip, "lfilter varlist is empty");
        if (rc == XTL_OK)
            rc = split_list(ip, objv[2 + 2 * i], &list->values, &list->valueCount);
        if (rc == XTL_OK) {
            int needed = list->valueCount / list->nameCount +
                         (list->valueCount % list->nameCount != 0);
            if (needed > iterations) iterations = needed;
        }
    }
    for (int i = 0; i < iterations && rc == XTL_OK; i++) {
        Xtl_Obj *lead = lists[0].next < lists[0].valueCount
                      ? lists[0].values[lists[0].next] : empty;
        for (int j = 0; j < count && rc == XTL_OK; j++) {
            FilterList *list = lists + j;
            for (int k = 0; k < list->nameCount && rc == XTL_OK; k++) {
                Xtl_Obj *value = list->next < list->valueCount
                               ? list->values[list->next++] : empty;
                rc = Xtl_SetVar2Ex(ip, Xtl_GetString(list->names[k]), NULL,
                                   value, XTL_LEAVE_ERR_MSG);
            }
        }
        if (rc != XTL_OK) break;
        rc = Xtl_EvalObjEx(ip, objv[objc - 1], 0);
        if (rc == XTL_BREAK) { rc = XTL_OK; break; }
        if (rc == XTL_CONTINUE) { rc = XTL_OK; continue; }
        if (rc == XTL_OK) {
            int truth;
            rc = Tcl_GetBooleanFromObj(ip, Xtl_GetObjResult(ip), &truth);
            if (rc == XTL_OK && truth) rc = Xtl_ListAppendObj(result, lead);
        }
    }
    if (lists) {
        for (int i = 0; i < count; i++) {
            release_items(lists[i].names, lists[i].nameCount);
            release_items(lists[i].values, lists[i].valueCount);
        }
    }
    dt_free(lists);
    Xtl_DecrRefCount(empty);
    return list_result(ip, result, rc);
}

static int list_edit(Xtl_Interp *ip, Xtl_Obj *list, Xtl_Obj *const *indices,
                     int depth, Xtl_Obj *value, Xtl_Obj **popped, Xtl_Obj **result)
{
    if (depth == 0) {
        Xtl_IncrRefCount(value);
        *result = value;
        return XTL_OK;
    }
    Xtl_Obj **items;
    int count, index;
    if (split_list(ip, list, &items, &count) != XTL_OK) return XTL_ERROR;
    int rc = Xtl_CommandIndex(ip, indices[0], count - 1, &index);
    if (rc == XTL_OK && (index < 0 || index > count || (index == count && popped)))
        rc = Xtl_SetError(ip, "index \"%s\" out of range", indices[0]->bytes);
    Xtl_Obj *replacement = NULL, *out = NULL;
    if (rc == XTL_OK) {
        if (popped && depth == 1) {
            *popped = items[index];
            Xtl_IncrRefCount(*popped);
        } else {
            Xtl_Obj *empty = index == count && depth > 1 ? Xtl_NewListObj() : NULL;
            if (index == count && depth > 1 && !empty)
                rc = Xtl_SetError(ip, "out of memory");
            else rc = list_edit(ip, index < count ? items[index] : empty, indices + 1,
                           depth - 1, value, popped, &replacement);
            Xtl_DecrRefCount(empty);
        }
    }
    if (rc == XTL_OK) {
        out = Xtl_NewListObj();
        rc = out ? append_items(out, items, index) : XTL_ERROR;
        if (rc == XTL_OK && replacement) rc = Xtl_ListAppendObj(out, replacement);
        if (rc == XTL_OK && index < count)
            rc = append_items(out, items + index + 1, count - index - 1);
    }
    Xtl_DecrRefCount(replacement);
    release_items(items, count);
    *result = out;
    return rc;
}

static int cmd_lset_pop(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    int pop = cd != NULL;
    if (objc < (pop ? 2 : 3))
        return Xtl_WrongArgs(ip, pop ? "lpop varName ?index ...?" : "lset varName ?index ...? value");
    const char *name = objv[1]->bytes;
    Xtl_Obj *old;
    if (Xtl_CommandVar(ip, name, &old, 0, XTL_LEAVE_ERR_MSG) != XTL_OK) return XTL_ERROR;
    Xtl_Obj *const *indices = objv + 2;
    Xtl_Obj *end = NULL, **allocated = NULL, *out = NULL, *popped = NULL;
    int count = objc - (pop ? 2 : 3);
    if (pop && !count) {
        end = Xtl_NewStringObj("end", 3);
        if (!end) return XTL_ERROR;
        indices = &end;
        count = 1;
    } else if (!pop && list_indices(ip, &allocated, &indices, &count) != XTL_OK) {
        return XTL_ERROR;
    }
    int rc = list_edit(ip, old, indices, count, pop ? NULL : objv[objc - 1],
                       pop ? &popped : NULL, &out);
    if (rc == XTL_OK) rc = Xtl_CommandStore(ip, name, &out);
    if (allocated) release_items(allocated, count);
    Xtl_DecrRefCount(end);
    if (!pop) return list_result(ip, out, rc);
    Xtl_DecrRefCount(out);
    return list_result(ip, popped, rc);
}

enum ListMode { ASCII, DICTIONARY, INTEGER, REAL, COMMAND };

typedef struct {
    Xtl_Obj *key;
    mp_int integer;
    double real;
    int index;
} ListKey;

typedef struct {
    Xtl_Interp *ip;
    enum ListMode mode;
    int nocase;
    int decreasing;
    Xtl_Obj **arguments;
    int argumentCount;
    int error;
} ListCompare;

static int dictionary_compare(const char *a, const char *b)
{
    int tie = 0;
    while (*a && *b) {
        if (isdigit((unsigned char)*a) && isdigit((unsigned char)*b)) {
            int zeroA = 0, zeroB = 0, digits = 0;
            while (*a == '0' && isdigit((unsigned char)a[1])) { a++; zeroA++; }
            while (*b == '0' && isdigit((unsigned char)b[1])) { b++; zeroB++; }
            while (isdigit((unsigned char)*a) && isdigit((unsigned char)*b)) {
                if (!digits) digits = *a - *b;
                a++;
                b++;
            }
            if (isdigit((unsigned char)*a)) return 1;
            if (isdigit((unsigned char)*b)) return -1;
            if (digits) return digits;
            if (!tie) tie = (zeroA > zeroB) - (zeroA < zeroB);
        } else {
            unsigned char ca = (unsigned char)*a++, cb = (unsigned char)*b++;
            int difference = tolower(ca) - tolower(cb);
            if (difference) return difference;
            if (!tie) tie = ca - cb;
        }
    }
    return *a || *b ? (unsigned char)*a - (unsigned char)*b : tie;
}

int Xtl_CompareStrings(Xtl_Obj *a, Xtl_Obj *b, int nocase, Tcl_Size limit);
int Xtl_MatchStrings(Xtl_Obj *pattern, Xtl_Obj *string, int nocase);

static int compare_keys(ListCompare *cmp, const ListKey *a, const ListKey *b)
{
    int order = 0;
    if (cmp->mode == INTEGER) {
        order = (int)mp_cmp(&a->integer, &b->integer);
    } else if (cmp->mode == REAL) {
        order = (a->real > b->real) - (a->real < b->real);
    } else if (cmp->mode == DICTIONARY) {
        order = dictionary_compare(a->key->bytes, b->key->bytes);
    } else if (cmp->mode == COMMAND) {
        long comparison = 0;
        cmp->arguments[cmp->argumentCount] = a->key;
        cmp->arguments[cmp->argumentCount + 1] = b->key;
        cmp->error = Tcl_EvalObjv(cmp->ip, cmp->argumentCount + 2, cmp->arguments, 0);
        if (cmp->error == XTL_OK)
            cmp->error = Tcl_GetLongFromObj(cmp->ip, Xtl_GetObjResult(cmp->ip), &comparison);
        order = (comparison > 0) - (comparison < 0);
    } else {
        order = Xtl_CompareStrings(a->key, b->key, cmp->nocase, -1);
    }
    return cmp->decreasing ? -order : order;
}

static int convert_key(ListCompare *cmp, ListKey *key)
{
    if (cmp->mode == INTEGER) return Tcl_GetBignumFromObj(cmp->ip, key->key, &key->integer);
    if (cmp->mode == REAL) return Tcl_GetDoubleFromObj(cmp->ip, key->key, &key->real);
    return XTL_OK;
}

static void merge_sort(ListCompare *cmp, ListKey *keys, ListKey *scratch, int count)
{
    if (count < 2 || cmp->error != XTL_OK) return;
    int mid = count / 2;
    merge_sort(cmp, keys, scratch, mid);
    merge_sort(cmp, keys + mid, scratch + mid, count - mid);
    int left = 0, right = mid;
    for (int i = 0; i < count && cmp->error == XTL_OK; i++) {
        if (right == count || (left < mid && compare_keys(cmp, keys + left, keys + right) <= 0))
            scratch[i] = keys[left++];
        else
            scratch[i] = keys[right++];
    }
    if (cmp->error == XTL_OK) memcpy(keys, scratch, sizeof(*keys) * (size_t)count);
}

static int list_key(Xtl_Interp *ip, Xtl_Obj *const *items, int stride,
                    Xtl_Obj *const *indices, int indexCount, ListKey *key)
{
    int column = 0;
    if (stride > 1 && indexCount) {
        if (Xtl_CommandIndex(ip, indices[0], stride - 1, &column) != XTL_OK) return XTL_ERROR;
        if (column < 0 || column >= stride) return Xtl_SetError(ip, "list index out of range");
        indices++;
        indexCount--;
    }
    return list_select(ip, items[key->index + column], indices, indexCount, 1, &key->key);
}

static int cmd_lsort(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    (void)cd;
    if (objc < 2) return Xtl_WrongArgs(ip, "lsort ?options? list");
    ListCompare cmp = { .ip = ip };
    Xtl_Obj *indexArg = NULL, *prefix = NULL;
    int unique = 0, indicesOnly = 0, stride = 1;
    static const char *const options[] = {
        "-ascii", "-dictionary", "-integer", "-real", "-command",
        "-nocase", "-increasing", "-decreasing", "-unique", "-indices", "-index", "-stride", NULL
    };
    enum { SORT_NOCASE = 5, SORT_INCREASING, SORT_DECREASING, SORT_UNIQUE,
           SORT_INDICES, SORT_INDEX, SORT_STRIDE };
    for (int i = 1; i < objc - 1; i++) {
        int option;
        if (Tcl_GetIndexFromObj(ip, objv[i], options, "option", 0, &option) != XTL_OK) return XTL_ERROR;
        if ((option == COMMAND || option == SORT_INDEX || option == SORT_STRIDE) && i + 1 == objc - 1)
            return Xtl_SetError(ip, "\"%s\" option requires an argument", options[option]);
        if (option <= COMMAND) {
            cmp.mode = (enum ListMode)option;
            if (option == COMMAND) prefix = objv[++i];
        } else if (option == SORT_NOCASE) cmp.nocase = 1;
        else if (option == SORT_INCREASING) cmp.decreasing = 0;
        else if (option == SORT_DECREASING) cmp.decreasing = 1;
        else if (option == SORT_UNIQUE) unique = 1;
        else if (option == SORT_INDICES) indicesOnly = 1;
        else if (option == SORT_INDEX) indexArg = objv[++i];
        else if (option == SORT_STRIDE) {
            Tcl_Size width;
            if (Tcl_GetSizeIntFromObj(ip, objv[++i], &width) != XTL_OK) return XTL_ERROR;
            if (width < 2 || width > INT_MAX) return Xtl_SetError(ip, "stride length must be at least 2");
            stride = (int)width;
        }
    }
    Xtl_Obj **items, **allocated, *result = NULL;
    int count, indexCount = indexArg != NULL;
    Xtl_Obj *const *indices = &indexArg;
    if (split_list(ip, objv[objc - 1], &items, &count) != XTL_OK) return XTL_ERROR;
    int rc = list_indices(ip, &allocated, &indices, &indexCount);
    if (rc == XTL_OK && count % stride) rc = Xtl_SetError(ip, "list size must be a multiple of the stride length");
    if (rc == XTL_OK && cmp.mode == COMMAND) {
        rc = split_list(ip, prefix, &cmp.arguments, &cmp.argumentCount);
        if (rc == XTL_OK && (cmp.argumentCount == 0 || cmp.argumentCount > INT_MAX - 2))
            rc = Xtl_SetError(ip, "invalid sort command prefix");
        if (rc == XTL_OK) {
            Xtl_Obj **arguments = dt_realloc(cmp.arguments, sizeof(*arguments) * ((size_t)cmp.argumentCount + 2));
            if (arguments) cmp.arguments = arguments;
            else rc = Xtl_SetError(ip, "out of memory");
        }
    }
    int groups = count / stride, built = 0;
    ListKey *keys = NULL, *scratch = NULL;
    if (rc == XTL_OK) {
        keys = dt_malloc(sizeof(*keys) * ((size_t)groups + 1));
        scratch = dt_malloc(sizeof(*scratch) * ((size_t)groups + 1));
        if (!keys || !scratch) rc = XTL_ERROR;
    }
    for (int i = 0; i < groups && rc == XTL_OK; i++) {
        keys[i] = (ListKey){ .index = i * stride };
        rc = list_key(ip, items, stride, indices, indexCount, keys + i);
        if (rc == XTL_OK) {
            built++;
            rc = convert_key(&cmp, keys + i);
        }
    }
    if (rc == XTL_OK) {
        merge_sort(&cmp, keys, scratch, groups);
        rc = cmp.error;
        result = Xtl_NewListObj();
        if (!result) rc = XTL_ERROR;
    }
    for (int i = 0; i < groups && rc == XTL_OK; i++) {
        if (unique && i + 1 < groups) {
            int comparison = compare_keys(&cmp, keys + i, keys + i + 1);
            rc = cmp.error;
            if (rc != XTL_OK || comparison == 0) continue;
        }
        if (!indicesOnly) rc = append_items(result, items + keys[i].index, stride);
        else {
            for (int j = 0; j < stride && rc == XTL_OK; j++) {
                Xtl_Obj *index = Xtl_NewIntObj(keys[i].index + j);
                rc = Xtl_ListAppendObj(result, index);
                Xtl_DecrRefCount(index);
            }
        }
    }
    for (int i = 0; i < built; i++) {
        Xtl_DecrRefCount(keys[i].key);
        mp_clear(&keys[i].integer);
    }
    dt_free(keys);
    dt_free(scratch);
    release_items(cmp.arguments, cmp.argumentCount);
    if (allocated) release_items(allocated, indexCount);
    release_items(items, count);
    return list_result(ip, result, rc);
}

enum SearchMode { SEARCH_GLOB, SEARCH_EXACT, SEARCH_SORTED, SEARCH_REGEXP };

static int search_match(ListCompare *cmp, ListKey *key, ListKey *pattern, enum SearchMode mode,
                        regex_t *regex, int *order)
{
    switch (mode) {
    case SEARCH_GLOB:
        *order = !Xtl_MatchStrings(pattern->key, key->key, cmp->nocase);
        return XTL_OK;
    case SEARCH_REGEXP:
        *order = regexec(regex, Xtl_GetString(key->key), 0, NULL, 0) != 0;
        return XTL_OK;
    case SEARCH_EXACT: case SEARCH_SORTED: {
        int rc = convert_key(cmp, key);
        if (rc == XTL_OK) *order = compare_keys(cmp, key, pattern);
        return rc;
    }
    }
    return XTL_ERROR;
}

static Xtl_Obj *search_result(Xtl_Interp *ip, Xtl_Obj **items, int index, int stride,
                              Xtl_Obj *const *indices, int indexCount, int subindices, int inlined)
{
    int column = 0;
    if (subindices && stride > 1 && indexCount) {
        if (Xtl_CommandIndex(ip, indices[0], stride - 1, &column) != XTL_OK) return NULL;
        indices++;
        indexCount--;
    }
    if (inlined) {
        if (index < 0) return Xtl_NewListObj();
        if (subindices) {
            Xtl_Obj *selected = NULL;
            if (list_select(ip, items[index + column], indices, indexCount, 1, &selected) != XTL_OK)
                return NULL;
            return selected;
        }
        if (stride == 1) {
            Xtl_IncrRefCount(items[index]);
            return items[index];
        }
        Xtl_Obj *group = Tcl_NewListObj(stride, items + index);
        Xtl_IncrRefCount(group);
        return group;
    }
    Xtl_Obj *at = Xtl_NewIntObj(index + column);
    if (!at || !subindices || !indexCount) return at;
    Xtl_Obj *path = Xtl_NewListObj();
    int rc = Xtl_ListAppendObj(path, at);
    if (rc == XTL_OK) rc = append_items(path, indices, indexCount);
    Xtl_DecrRefCount(at);
    if (rc == XTL_OK) return path;
    Xtl_DecrRefCount(path);
    return NULL;
}

static int cmd_lsearch(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    (void)cd;
    if (objc < 3) return Xtl_WrongArgs(ip, "lsearch ?options? list pattern");
    ListCompare cmp = { .ip = ip };
    Xtl_Obj *startArg = NULL, *indexArg = NULL;
    int all = 0, inlined = 0, negate = 0, stride = 1, bisect = 0, subindices = 0;
    enum SearchMode mode = SEARCH_GLOB;
    static const char *const options[] = {
        "-ascii", "-dictionary", "-integer", "-real", "-all", "-inline", "-not", "-glob", "-exact",
        "-sorted", "-regexp", "-nocase", "-increasing", "-decreasing", "-start", "-index", "-stride",
        "-bisect", "-subindices", NULL
    };
    enum { SEARCH_ALL = 4, SEARCH_INLINE, SEARCH_NOT, SEARCH_OPT_GLOB, SEARCH_OPT_EXACT,
           SEARCH_OPT_SORTED, SEARCH_OPT_REGEXP, SEARCH_NOCASE, SEARCH_INCREASING, SEARCH_DECREASING,
           SEARCH_START, SEARCH_INDEX, SEARCH_STRIDE, SEARCH_BISECT, SEARCH_SUBINDICES };
    for (int i = 1; i < objc - 2; i++) {
        int option;
        if (Tcl_GetIndexFromObj(ip, objv[i], options, "option", 0, &option) != XTL_OK) return XTL_ERROR;
        if (option >= SEARCH_START && option <= SEARCH_STRIDE && i + 1 == objc - 2)
            return Xtl_SetError(ip, "\"%s\" option requires an argument", options[option]);
        switch (option) {
        case ASCII: case DICTIONARY: case INTEGER: case REAL: cmp.mode = (enum ListMode)option; break;
        case SEARCH_ALL: all = 1; break;
        case SEARCH_INLINE: inlined = 1; break;
        case SEARCH_NOT: negate = 1; break;
        case SEARCH_OPT_GLOB: case SEARCH_OPT_EXACT: case SEARCH_OPT_SORTED: case SEARCH_OPT_REGEXP:
            mode = (enum SearchMode)(option - SEARCH_OPT_GLOB);
            break;
        case SEARCH_NOCASE: cmp.nocase = 1; break;
        case SEARCH_INCREASING: cmp.decreasing = 0; break;
        case SEARCH_DECREASING: cmp.decreasing = 1; break;
        case SEARCH_START: startArg = objv[++i]; break;
        case SEARCH_INDEX: indexArg = objv[++i]; break;
        case SEARCH_STRIDE: {
            Tcl_Size width;
            if (Tcl_GetSizeIntFromObj(ip, objv[++i], &width) != XTL_OK) return XTL_ERROR;
            if (width < 1 || width > INT_MAX) return Xtl_SetError(ip, "stride length must be at least 1");
            stride = (int)width;
            break;
        }
        case SEARCH_BISECT: bisect = 1; mode = SEARCH_SORTED; break;
        case SEARCH_SUBINDICES: subindices = 1; break;
        }
    }
    if (bisect && (negate || all)) return Xtl_SetError(ip, "-bisect is not compatible with -all or -not");
    Xtl_Obj **items, **allocated, *result = NULL;
    int count, start = 0, indexCount = indexArg != NULL;
    Xtl_Obj *const *indices = &indexArg;
    if (split_list(ip, objv[objc - 2], &items, &count) != XTL_OK) return XTL_ERROR;
    int rc = list_indices(ip, &allocated, &indices, &indexCount);
    if (rc == XTL_OK && subindices && !indexCount)
        rc = Xtl_SetError(ip, "-subindices cannot be used without -index option");
    if (rc == XTL_OK && count % stride)
        rc = Xtl_SetError(ip, "list size must be a multiple of the stride length");
    if (rc == XTL_OK && startArg) rc = Xtl_CommandIndex(ip, startArg, count - 1, &start);
    start = start < 0 ? 0 : start - start % stride;
    ListKey pattern = { .key = objv[objc - 1] };
    regex_t regex;
    int hasRegex = 0;
    if (rc == XTL_OK && mode == SEARCH_REGEXP) {
        hasRegex = regcomp(&regex, Xtl_GetString(pattern.key),
                           REG_EXTENDED | REG_NOSUB | (cmp.nocase ? REG_ICASE : 0)) == 0;
        if (!hasRegex) rc = Xtl_SetError(ip, "couldn't compile regular expression pattern");
    }
    if (rc == XTL_OK && start < count && (mode == SEARCH_EXACT || mode == SEARCH_SORTED))
        rc = convert_key(&cmp, &pattern);
    if (rc == XTL_OK && all) {
        result = Xtl_NewListObj();
        if (!result) rc = XTL_ERROR;
    }
    int matchedIndex = -1;
    int binary = mode == SEARCH_SORTED && !all && !negate;
    int lo = start < count ? start / stride : count / stride, hi = count / stride;
    while (rc == XTL_OK && binary && lo < hi) {
        int middle = lo + (hi - lo) / 2;
        ListKey key = { .index = middle * stride };
        int order;
        rc = list_key(ip, items, stride, indices, indexCount, &key);
        if (rc == XTL_OK) rc = search_match(&cmp, &key, &pattern, mode, &regex, &order);
        mp_clear(&key.integer);
        Xtl_DecrRefCount(key.key);
        if (rc != XTL_OK) break;
        if (order == 0 || (bisect && order < 0)) matchedIndex = key.index;
        if (order < 0 || (bisect && !order)) lo = middle + 1;
        else hi = middle;
    }
    for (int i = start; !binary && i < count && rc == XTL_OK; i += stride) {
        ListKey key = { .index = i };
        int order;
        rc = list_key(ip, items, stride, indices, indexCount, &key);
        if (rc == XTL_OK) rc = search_match(&cmp, &key, &pattern, mode, &regex, &order);
        mp_clear(&key.integer);
        Xtl_DecrRefCount(key.key);
        if (rc != XTL_OK || (order == 0) == negate) continue;
        if (!all) {
            matchedIndex = i;
            break;
        }
        if (inlined && !subindices) rc = append_items(result, items + i, stride);
        else {
            Xtl_Obj *match = search_result(ip, items, i, stride, indices, indexCount, subindices, inlined);
            rc = Xtl_ListAppendObj(result, match);
            Xtl_DecrRefCount(match);
        }
    }
    if (rc == XTL_OK && !all)
        result = search_result(ip, items, matchedIndex, stride, indices, indexCount, subindices, inlined);
    if (hasRegex) regfree(&regex);
    mp_clear(&pattern.integer);
    if (allocated) release_items(allocated, indexCount);
    release_items(items, count);
    return list_result(ip, result, rc);
}

int Xtl_ListInit(Xtl_Interp *ip)
{
    static const enum ListSlice range = RANGE, insert = INSERT, replace = REPLACE,
                                reverse = REVERSE, remove = REMOVE, edit = EDIT;
    static int pop;
    const struct { const char *name; Xtl_CmdProc proc; void *data; } commands[] = {
        {"list", cmd_list, NULL}, {"llength", cmd_llength, NULL}, {"lindex", cmd_lindex, NULL},
        {"lappend", cmd_lappend, NULL}, {"lassign", cmd_lassign, NULL}, {"lfilter", cmd_lfilter, NULL},
        {"linsert", cmd_slice, (void *)&insert},
        {"lrange", cmd_slice, (void *)&range}, {"lreplace", cmd_slice, (void *)&replace},
        {"lreverse", cmd_slice, (void *)&reverse}, {"lremove", cmd_slice, (void *)&remove},
        {"ledit", cmd_slice, (void *)&edit},
        {"lrepeat", cmd_lrepeat, NULL}, {"lseq", cmd_lseq, NULL}, {"lset", cmd_lset_pop, NULL},
        {"lpop", cmd_lset_pop, &pop},
        {"lsort", cmd_lsort, NULL}, {"lsearch", cmd_lsearch, NULL}
    };
    for (size_t i = 0; i < sizeof(commands) / sizeof(*commands); i++) {
        if (Xtl_CreateObjCommand(ip, commands[i].name, commands[i].proc, commands[i].data, NULL) != XTL_OK)
            return XTL_ERROR;
    }
    return XTL_OK;
}
