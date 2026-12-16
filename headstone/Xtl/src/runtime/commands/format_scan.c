#include "scope.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *begin, *end, *set, *setend;
    int index, width, size, suppress, invert;
    char conversion;
} ScanField;

static int format_cmd(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    (void)cd;
    if (objc < 2) return Xtl_WrongArgs(ip, "format formatString ?arg ...?");
    Tcl_Obj *result = Tcl_Format(ip, Xtl_GetString(objv[1]), objc - 2, objv + 2);
    if (!result) return XTL_ERROR;
    Tcl_IncrRefCount(result);
    Xtl_SetObjResult(ip, result);
    Tcl_DecrRefCount(result);
    return XTL_OK;
}

static int digits(const char **p)
{
    int n = 0;
    while (**p >= '0' && **p <= '9') {
        int d = *(*p)++ - '0';
        n = n > (INT_MAX - d) / 10 ? INT_MAX : n * 10 + d;
    }
    return n;
}

static int scan_fields(Xtl_Interp *ip, const char *fmt, int vars,
                       ScanField **out, int *count, int *slots)
{
    size_t cap = strlen(fmt) + 1;
    ScanField *fields = dt_calloc(cap, sizeof(*fields));
    if (!fields) return Xtl_SetError(ip, "out of memory");
    int nf = 0, next = 0, max = 0, mode = -1;
    const char *p = fmt;
    while (*p) {
        if (*p++ != '%') continue;
        if (*p == '%') { ++p; continue; }
        ScanField *f = &fields[nf++];
        f->begin = p - 1;
        const char *q = p;
        int ordinal = digits(&q);
        int positional = *q == '$';
        if (positional) {
            p = q + 1;
            if (!ordinal || (vars && ordinal > vars) || ordinal == INT_MAX) {
                Xtl_SetError(ip, "\"%%n$\" argument index out of range");
                goto fail;
            }
        }
        if (*p == '*' && !positional) { f->suppress = 1; ++p; }
        else {
            if (mode >= 0 && mode != positional) {
                Xtl_SetError(ip, "cannot mix \"%%\" and \"%%n$\" conversion specifiers");
                goto fail;
            }
            mode = positional;
            f->index = positional ? ordinal - 1 : next++;
            for (int i = 0; i < nf - 1; ++i)
                if (!fields[i].suppress && fields[i].index == f->index) {
                    Xtl_SetError(ip, "variable is assigned by multiple \"%%n$\" conversion specifiers");
                    goto fail;
                }
            if (f->index + 1 > max) max = f->index + 1;
        }
        f->width = digits(&p);
        if (*p == 'h') { ++p; }
        else if (*p == 'l') { f->size = 1; ++p; if (*p == 'l') { f->size = 2; ++p; } }
        else if (*p == 'L') { f->size = 2; ++p; }
        else if (*p && strchr("qjzt", *p)) { f->size = 1; ++p; }
        f->conversion = *p;
        if (!*p || !strchr("douxXbicsenfEgG[", *p)) {
            Xtl_SetError(ip, "bad scan conversion character \"%c\"", *p);
            goto fail;
        }
        ++p;
        if (f->conversion == 'c' && f->width) {
            Xtl_SetError(ip, "field width may not be specified in %%c conversion");
            goto fail;
        }
        if (f->conversion == '[') {
            if (*p == '^') { f->invert = 1; ++p; }
            f->set = p;
            if (*p == ']') ++p;
            while (*p && *p != ']') ++p;
            if (!*p) { Xtl_SetError(ip, "unmatched [ in format string"); goto fail; }
            f->setend = p++;
        }
        f->end = p;
    }
    if (vars && (max > vars || (mode != 1 && next > vars))) {
        Xtl_SetError(ip, "different numbers of variable names and field specifiers");
        goto fail;
    }
    if (vars) {
        for (int i = 0; i < vars; ++i) {
            int found = 0;
            for (int j = 0; j < nf; ++j)
                if (!fields[j].suppress && fields[j].index == i) found = 1;
            if (!found) { Xtl_SetError(ip, "variable is not assigned by any conversion specifiers"); goto fail; }
        }
    }
    *out = fields; *count = nf; *slots = max;
    return XTL_OK;
fail:
    dt_free(fields);
    return XTL_ERROR;
}

static int set_matches(const ScanField *f, int code)
{
    const char *p = f->set;
    int match = 0, prev = -1;
    while (p < f->setend) {
        int c;
        p += Tcl_UtfToUniChar(p, &c);
        if (c == '-' && prev >= 0 && p < f->setend) {
            int end;
            p += Tcl_UtfToUniChar(p, &end);
            if ((prev <= code && code <= end) || (end <= code && code <= prev)) match = 1;
            prev = -1;
        } else {
            if (c == code) match = 1;
            prev = c;
        }
    }
    return match != f->invert;
}

static int scan_cmd(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    (void)cd;
    if (objc < 3) return Xtl_WrongArgs(ip, "scan string format ?varName ...?");
    const char *fmt = Xtl_GetString(objv[2]);
    int inputlen;
    const char *input = Xtl_GetStringFromObj(objv[1], &inputlen), *s = input;
    const char *end = input + inputlen;
    int nf, slots, vars = objc - 3;
    ScanField *fields;
    if (scan_fields(ip, fmt, vars, &fields, &nf, &slots) != XTL_OK) return XTL_ERROR;
    Xtl_Obj **values = dt_calloc((size_t)slots + 1, sizeof(*values));
    if (!values) { dt_free(fields); return Xtl_SetError(ip, "out of memory"); }
    const char *p = fmt;
    int fi = 0, assigned = 0, converted = 0, eof = 0, rc = XTL_OK;
    while (*p) {
        if (isspace((unsigned char)*p)) {
            while (isspace((unsigned char)*p)) ++p;
            while (s < end && isspace((unsigned char)*s)) ++s;
            continue;
        }
        if (*p != '%' || p[1] == '%') {
            char c = *p++;
            if (c == '%') ++p;
            if (s == end) { eof = 1; break; }
            if (*s != c) break;
            ++s;
            continue;
        }
        ScanField *f = &fields[fi++];
        p = f->end;
        char c = f->conversion;
        if (c != '[' && c != 'c' && c != 'n')
            while (s < end && isspace((unsigned char)*s)) ++s;
        if (s == end && c != 'n') { eof = 1; break; }
        const char *start = s;
        Xtl_Obj *value = NULL;
        if (c == 'n') value = Xtl_NewIntObj((long)Tcl_NumUtfChars(input, s - input));
        else if (c == 'c') {
            int ch;
            s += Tcl_UtfToUniChar(s, &ch);
            value = Xtl_NewIntObj(ch);
        } else if (c == 's' || c == '[') {
            int width = f->width ? f->width : INT_MAX;
            while (s < end && width-- > 0) {
                int ch;
                Tcl_Size step = Tcl_UtfToUniChar(s, &ch);
                if ((c == 's' && (ch < 128 && isspace(ch))) ||
                    (c == '[' && !set_matches(f, ch))) break;
                s += step;
            }
            if (s != start) value = Xtl_NewStringObj(start, (int)(s - start));
        } else {
            const char *limit = s;
            int width = f->width ? f->width : INT_MAX;
            while (limit < end && width-- > 0 && (unsigned char)*limit < 128) ++limit;
            size_t len = (size_t)(limit - s);
            char *tmp = dt_malloc(len + 1), *tail;
            if (!tmp) { rc = Xtl_SetError(ip, "out of memory"); break; }
            memcpy(tmp, s, len); tmp[len] = 0;
            errno = 0;
            int binaryPrefix = 0;
            if (strchr("eEfFgG", c)) {
                double d = strtod(tmp, &tail);
                if (tail != tmp) value = Xtl_NewDoubleObj(d);
            } else {
                int base = c == 'i' ? 0 : c == 'o' ? 8 : c == 'x' || c == 'X' ? 16 : c == 'b' ? 2 : 10;
                char *prefix = tmp + (*tmp == '-' || *tmp == '+');
                binaryPrefix = c == 'b' && prefix[0] == '0' &&
                    (prefix[1] == 'b' || prefix[1] == 'B') &&
                    (prefix[2] == '0' || prefix[2] == '1');
                if (binaryPrefix) memmove(prefix + 1, prefix + 2, strlen(prefix + 2) + 1);
                long long n = strtoll(tmp, &tail, base);
                if (tail != tmp) {
                    if (!f->size) {
                        if (n > UINT32_MAX) n = INT32_MAX;
                        else if (n < INT32_MIN) n = INT32_MIN;
                        else n = (int32_t)(uint32_t)n;
                    }
                    if (c == 'u') {
                        char buf[32];
                        snprintf(buf, sizeof(buf), "%llu", (unsigned long long)n);
                        value = Xtl_NewStringObj(buf, -1);
                    } else value = Xtl_NewIntObj((long)n);
                }
            }
            s += tail - tmp + (binaryPrefix ? 1 : 0);
            dt_free(tmp);
        }
        if (!value) break;
        ++converted;
        if (f->suppress) Xtl_DecrRefCount(value);
        else { values[f->index] = value; ++assigned; }
    }
    if (rc == XTL_OK && vars) {
        for (int j = 0; j < nf; ++j) {
            if (fields[j].suppress) continue;
            int i = fields[j].index;
            if (!values[i]) continue;
            if (Xtl_SetVar2Ex(ip, Xtl_GetString(objv[i + 3]), NULL, values[i], XTL_LEAVE_ERR_MSG) != XTL_OK) {
                rc = XTL_ERROR; break;
            }
        }
        if (rc == XTL_OK) rc = Xtl_IntResult(ip, eof && !converted ? -1 : assigned);
    } else if (rc == XTL_OK && !(eof && !converted)) {
        Xtl_Obj *list = Xtl_NewListObj();
        for (int i = 0; i < slots; ++i) {
            if (values[i]) Xtl_ListAppendObj(list, values[i]);
            else Xtl_ListAppendString(list, "");
        }
        Xtl_SetObjResult(ip, list);
        Xtl_DecrRefCount(list);
    } else if (rc == XTL_OK) Xtl_ResetResult(ip);
    for (int i = 0; i < slots; ++i) Xtl_DecrRefCount(values[i]);
    dt_free(values);
    dt_free(fields);
    return rc;
}

int Xtl_FormatScanCmdInit(Xtl_Interp *ip)
{
    if (Xtl_CreateObjCommand(ip, "format", format_cmd, NULL, NULL) != XTL_OK) return XTL_ERROR;
    return Xtl_CreateObjCommand(ip, "scan", scan_cmd, NULL, NULL);
}
