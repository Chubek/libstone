#include "internal.h"
#include "tclTomMath.h"
#include <limits.h>
#include <stdint.h>
#include <stdatomic.h>
#include <locale.h>
#include <wctype.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>
#include <math.h>

struct Xtl_ObjVector {
    size_t refs;
    Tcl_Size length;
    Xtl_Obj *items[];
};

struct Xtl_CustomRep {
    const Tcl_ObjType *type;
    Tcl_ObjInternalRep data;
    int freeing;
};

static void ClearCustomRep(Xtl_Obj *obj) {
    struct Xtl_CustomRep *rep = obj->customRep;
    if (!rep || rep->freeing) return;
    rep->freeing = 1;
    if (rep->type->freeIntRepProc) rep->type->freeIntRepProc(obj);
    obj->customRep = NULL;
    dt_free(rep);
}

static void ReleaseVector(struct Xtl_ObjVector *vec) {
    if (!vec || --vec->refs) return;
    for (Tcl_Size i = 0; i < vec->length; ++i) Xtl_DecrRefCount(vec->items[i]);
    dt_free(vec);
}

static void ClearValue(Xtl_Obj *obj) {
    ClearCustomRep(obj);
    ReleaseVector(obj->listRep);
    ReleaseVector(obj->dictRep);
    dt_free(obj->byteArray);
    dt_free(obj->unicode);
    if (obj->bigValue) {
        mp_clear(obj->bigValue);
        dt_free(obj->bigValue);
    }
    dt_free(obj->bytes);
}

static void ReplaceValue(Xtl_Obj *obj, Xtl_Obj *replacement) {
    if (!obj || obj->refCount > 1 || !replacement) Tcl_Panic("cannot replace object value");
    int refs = obj->refCount;
    ClearValue(obj);
    *obj = *replacement;
    obj->refCount = refs;
    dt_free(replacement);
}

static int EncodeUtf(unsigned code, char *out) {
    if (code > 0x10ffff) code = 0xfffd;
    if (code > 0 && code < 0x80) {
        out[0] = (char)code;
        return 1;
    }
    int n = code < 0x800 ? 2 : code < 0x10000 ? 3 : 4;
    for (int i = n - 1; i > 0; --i) {
        out[i] = (char)(0x80 | (code & 0x3f));
        code >>= 6;
    }
    static const unsigned lead[] = {0, 0, 0xc0, 0xe0, 0xf0};
    out[0] = (char)(lead[n] | code);
    return n;
}

static int UtfWidth(unsigned first) {
    if (first < 0xc0 || first >= 0xf5) return 1;
    if (first < 0xe0) return 2;
    if (first < 0xf0) return 3;
    return 4;
}

static int DecodeUtf(const char *bytes, size_t n, unsigned *out) {
    unsigned first = (unsigned char)bytes[0];
    int count = UtfWidth(first);
    *out = first;
    if (count == 1 || (size_t)count > n) return 1;
    unsigned code = first & (0x7f >> count);
    for (int i = 1; i < count; ++i) {
        unsigned next = (unsigned char)bytes[i];
        if ((next & 0xc0) != 0x80) return 1;
        code = (code << 6) | (next & 0x3f);
    }
    static const unsigned minimum[] = {0, 0, 0x80, 0x800, 0x10000};
    if ((code < minimum[count] && !(first == 0xc0 && code == 0)) ||
        code > 0x10ffff) return 1;
    *out = code;
    return count;
}

static void SyncByteArray(Xtl_Obj *obj) {
    if (!obj || !obj->byteArrayDirty) return;
    int n = 0;
    for (int i = 0; i < obj->byteArrayLength; ++i) {
        n += EncodeUtf(obj->byteArray[i], obj->bytes + n);
    }
    obj->bytes[n] = '\0';
    obj->length = n;
    obj->byteArrayDirty = 0;
}

Xtl_Obj *Xtl_NewObjWithBytes(const char *b, int len) {
    if (len < 0) {
        size_t length = b ? strlen(b) : 0;
        if (length > INT_MAX) return NULL;
        len = (int)length;
    }
    Xtl_Obj *o = (Xtl_Obj *)dt_calloc(1, sizeof(*o));
    if (!o) return NULL;
    o->refCount = 1;
    o->bytes = (char *)dt_malloc((size_t)len + 1);
    if (!o->bytes) { dt_free(o); return NULL; }
    if (len && b) memcpy(o->bytes, b, (size_t)len);
    else if (len) memset(o->bytes, 0, (size_t)len);
    o->bytes[len] = '\0';
    o->length = len;
    return o;
}

Xtl_Obj *Xtl_ObjPrintf(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    char stack[256];
    int n = vsnprintf(stack, sizeof(stack), fmt, ap);
    va_end(ap);
    if (n < 0) return NULL;
    if ((size_t)n < sizeof(stack)) return Xtl_NewObjWithBytes(stack, n);
    size_t cap = (size_t)n + 1;
    char *heap = (char *)dt_malloc(cap);
    if (!heap) return NULL;
    va_start(ap, fmt);
    n = vsnprintf(heap, cap, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= cap) { dt_free(heap); return NULL; }
    Xtl_Obj *o = Xtl_NewObjWithBytes(heap, n);
    dt_free(heap);
    return o;
}

Xtl_Obj *Xtl_NewStringObj(const char *bytes, int length) { return Xtl_NewObjWithBytes(bytes, length); }

Xtl_Obj *Xtl_NewIntObj(long v) {
    Xtl_Obj *o = Xtl_ObjPrintf("%ld", v);
    if (!o) return NULL;
    o->hasInt = 1;
    o->wideValue = v;
    return o;
}

Xtl_Obj *Xtl_NewDoubleObj(double v) {
    char buf[512];
    Xtl_FormatDouble(buf, sizeof(buf), v);
    Xtl_Obj *o = Xtl_NewStringObj(buf, -1);
    if (!o) return NULL;
    o->hasDouble = 1;
    o->doubleVal = v;
    return o;
}

int Xtl_FormatDouble(char *buf, size_t bufsz, double v) {
    if (isnan(v)) { snprintf(buf, bufsz, "NaN"); return 0; }
    if (isinf(v)) { snprintf(buf, bufsz, v > 0 ? "Inf" : "-Inf"); return 0; }
    char scientific[48];
    for (int precision = 0; precision < 17; ++precision) {
        snprintf(scientific, sizeof(scientific), "%.*e", precision, fabs(v));
        if (strtod(scientific, NULL) == fabs(v)) break;
    }
    const char *exponentText = strchr(scientific, 'e');
    int exponent = (int)strtol(exponentText + 1, NULL, 10);
    char digits[18];
    int count = 0;
    for (const char *p = scientific; p < exponentText; ++p) {
        if (*p >= '0' && *p <= '9') digits[count++] = *p;
    }
    char out[48], *p = out;
    if (signbit(v)) *p++ = '-';
    if (exponent < -4 || exponent >= 17) {
        *p++ = digits[0];
        if (count > 1) {
            *p++ = '.';
            memcpy(p, digits + 1, (size_t)count - 1);
            p += count - 1;
        }
        snprintf(p, sizeof(out) - (size_t)(p - out), "e%+d", exponent);
    } else {
        int beforePoint = exponent + 1;
        if (beforePoint <= 0) *p++ = '0';
        for (int i = 0; i < beforePoint; ++i) *p++ = i < count ? digits[i] : '0';
        *p++ = '.';
        for (int i = beforePoint; i < 0; ++i) *p++ = '0';
        if (beforePoint < 0) beforePoint = 0;
        if (beforePoint >= count) *p++ = '0';
        else {
            memcpy(p, digits + beforePoint, (size_t)(count - beforePoint));
            p += count - beforePoint;
        }
        *p = '\0';
    }
    snprintf(buf, bufsz, "%s", out);
    return 0;
}

Xtl_Obj *Xtl_DuplicateObj(Xtl_Obj *obj) {
    if (!obj) return NULL;
    if (obj->customRep && !obj->customRep->type->dupIntRepProc) Xtl_GetString(obj);
    else SyncByteArray(obj);
    Xtl_Obj *o = Xtl_NewObjWithBytes(obj->bytes, obj->length);
    if (!o) return NULL;
    o->hasInt = obj->hasInt;
    o->hasDouble = obj->hasDouble;
    o->doubleVal = obj->doubleVal;
    o->wideValue = obj->wideValue;
    o->literal = obj->literal;
    o->stringInvalid = obj->stringInvalid;
    if (obj->bigValue) {
        mp_int *big = dt_malloc(sizeof(*big));
        if (!big || mp_init_copy(big, obj->bigValue) != MP_OKAY) {
            dt_free(big);
            Xtl_DecrRefCount(o);
            return NULL;
        }
        o->bigValue = big;
    }
    if (obj->byteArray) {
        o->byteArray = dt_malloc((size_t)obj->byteArrayLength + 1);
        if (!o->byteArray) {
            Xtl_DecrRefCount(o);
            return NULL;
        }
        memcpy(o->byteArray, obj->byteArray, (size_t)obj->byteArrayLength + 1);
        o->byteArrayLength = obj->byteArrayLength;
    }
    o->listRep = obj->listRep;
    o->dictRep = obj->dictRep;
    if (o->listRep) ++o->listRep->refs;
    if (o->dictRep) ++o->dictRep->refs;
    if (obj->customRep && obj->customRep->type->dupIntRepProc) {
        obj->customRep->type->dupIntRepProc(obj, o);
    }
    return o;
}

void Xtl_IncrRefCount(Xtl_Obj *o) { if (o) o->refCount++; }
void Xtl_DecrRefCount(Xtl_Obj *o) {
    if (!o) return;
    o->refCount--;
    if (o->refCount <= 0) { ClearValue(o); dt_free(o); }
}
const char *Xtl_GetString(Xtl_Obj *o) {
    SyncByteArray(o);
    if (o && o->stringInvalid) {
        o->stringInvalid = 0;
        if (o->customRep && o->customRep->type->updateStringProc) {
            o->stringInvalid = 1;
            o->customRep->type->updateStringProc(o);
            if (o->stringInvalid) Tcl_Panic("object type did not initialize its string representation");
        }
    }
    return o ? o->bytes : "";
}
const char *Xtl_GetStringFromObj(Xtl_Obj *o, int *lenPtr) {
    const char *bytes = Xtl_GetString(o);
    if (lenPtr) *lenPtr = o ? o->length : 0;
    return bytes;
}

static int ObjectNumber(Tcl_Obj *obj, int integerOnly);

static int LooksNumeric(Xtl_Obj *o, long *iv, double *dv, int *isInt) {
    switch (ObjectNumber(o, 0)) {
    case TCL_NUMBER_INT:
        *isInt = o->wideValue >= LONG_MIN && o->wideValue <= LONG_MAX;
        if (*isInt) *iv = (long)o->wideValue;
        else *dv = (double)o->wideValue;
        return 1;
    case TCL_NUMBER_BIG:
        *isInt = 0;
        *dv = mp_get_double(o->bigValue);
        return 1;
    case TCL_NUMBER_DOUBLE:
    case TCL_NUMBER_NAN:
        *isInt = 0;
        *dv = o->doubleVal;
        return 1;
    default:
        return 0;
    }
}

int Xtl_GetIntFromObj(Xtl_Interp *ip, Xtl_Obj *o, long *out) {
    if (!o) { if (ip) snprintf(ip->errorMsg, sizeof(ip->errorMsg), "expected integer but got no object"); return XTL_ERROR; }
    long iv; double dv; int isInt;
    if (LooksNumeric(o, &iv, &dv, &isInt)) {
        if (isInt) { *out = iv; return XTL_OK; }
        if (ip) snprintf(ip->errorMsg, sizeof(ip->errorMsg), "expected integer but got \"%s\"", o->bytes);
        return XTL_ERROR;
    }
    if (ip) snprintf(ip->errorMsg, sizeof(ip->errorMsg), "expected integer but got \"%s\"", o->bytes);
    return XTL_ERROR;
}

int Xtl_GetDoubleFromObj(Xtl_Interp *ip, Xtl_Obj *o, double *out) {
    if (!o) { if (ip) snprintf(ip->errorMsg, sizeof(ip->errorMsg), "expected number but got no object"); return XTL_ERROR; }
    long iv; double dv; int isInt;
    if (LooksNumeric(o, &iv, &dv, &isInt)) { *out = isInt ? (double)iv : dv; return XTL_OK; }
    if (ip) snprintf(ip->errorMsg, sizeof(ip->errorMsg), "expected number but got \"%s\"", o->bytes);
    return XTL_ERROR;
}

int Xtl_GetBoolFromObj(Xtl_Interp *ip, Xtl_Obj *o, int *out) {
    if (!o) return XTL_ERROR;
    long iv; double dv; int isInt;
    if (LooksNumeric(o, &iv, &dv, &isInt)) { *out = isInt ? (iv != 0) : (dv != 0.0); return XTL_OK; }
    static const struct { const char *name; int val; } pairs[] = {
        { "true", 1 }, { "false", 0 }, { "yes", 1 }, { "no", 0 }, { "on", 1 }, { "off", 0 },
    };
    for (size_t i = 0; i < sizeof(pairs) / sizeof(pairs[0]); i++) {
        if (strcmp(o->bytes, pairs[i].name) == 0) { *out = pairs[i].val; return XTL_OK; }
    }
    if (ip) snprintf(ip->errorMsg, sizeof(ip->errorMsg), "expected boolean but got \"%s\"", o->bytes);
    return XTL_ERROR;
}


/* ---------- list encoding ---------- */

enum { QUOTE_BRACES = 2, QUOTE_ESCAPE = 4, QUOTE_MINIMAL = 16 };

static int ListSpace(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}

static int ElementQuote(const char *s, Tcl_Size len, int flags) {
    if (!len) return QUOTE_BRACES;
    int quote = s[0] == '{' || s[0] == '"' ||
                (s[0] == '#' && !(flags & TCL_DONT_QUOTE_HASH));
    int minimal = 0;
    int canBrace = !(flags & TCL_DONT_USE_BRACES);
    Tcl_Size depth = 0;
    for (Tcl_Size i = 0; i < len; ++i) {
        switch (s[i]) {
        case '{': ++depth; break;
        case '}': if (--depth < 0) canBrace = 0; break;
        case ']': case '"': minimal = 1; break;
        case '[': case '$': case ';': quote = 1; break;
        case '\\':
            quote = 1;
            if (i + 1 == len || s[i + 1] == '\n') canBrace = 0;
            else ++i;
            break;
        default: quote |= ListSpace(s[i]); break;
        }
    }
    if (!canBrace || depth) return QUOTE_ESCAPE;
    if (quote) return QUOTE_BRACES;
    return minimal ? QUOTE_MINIMAL : 0;
}

static Tcl_Size WriteElement(const char *s, Tcl_Size len, char *out, int flags) {
    int mode = ElementQuote(s, len, flags);
    Tcl_Size n = 0;
    if (mode == QUOTE_BRACES) {
        if (out) {
            out[0] = '{';
            if (len) memcpy(out + 1, s, (size_t)len);
            out[len + 1] = '}';
        }
        n = len + 2;
    } else {
        for (Tcl_Size i = 0; i < len; ++i) {
            char c = s[i];
            int escape = (mode && (c == '"' || c == ']')) ||
                (mode == QUOTE_ESCAPE && (ListSpace(c) || c == '{' || c == '}' ||
                 c == '\\' || c == '[' || c == '$' || c == ';' ||
                 (i == 0 && c == '#' && !(flags & TCL_DONT_QUOTE_HASH))));
            if (escape) {
                if (out) out[n] = '\\';
                ++n;
                switch (c) {
                case '\n': c = 'n'; break;
                case '\r': c = 'r'; break;
                case '\f': c = 'f'; break;
                case '\v': c = 'v'; break;
                case '\t': c = 't'; break;
                }
            }
            if (out) out[n] = c;
            ++n;
        }
    }
    if (out) out[n] = '\0';
    return n;
}

Xtl_Obj *Xtl_NewListObj(void) { return Xtl_NewObjWithBytes("", 0); }

int Xtl_ListAppendObj(Xtl_Obj *list, Xtl_Obj *elem) {
    if (!list || !elem) return XTL_ERROR;
    const char *bytes = Xtl_GetString(elem);
    SyncByteArray(list);
    int oldLen = list->length;
    int flags = oldLen ? TCL_DONT_QUOTE_HASH : 0;
    Tcl_Size n = WriteElement(bytes, elem->length, NULL, flags);
    if (n > INT_MAX - oldLen - !!oldLen) return XTL_ERROR;
    Xtl_Obj *combined = Xtl_NewObjWithBytes(NULL, oldLen + !!oldLen + (int)n);
    if (!combined) return XTL_ERROR;
    memcpy(combined->bytes, list->bytes, (size_t)oldLen);
    if (oldLen) combined->bytes[oldLen++] = ' ';
    WriteElement(bytes, elem->length, combined->bytes + oldLen, flags);
    if (list->refCount > 1) {
        Xtl_DecrRefCount(combined);
        return XTL_ERROR;
    }
    ReplaceValue(list, combined);
    return XTL_OK;
}

Xtl_Obj *Xtl_ListFromObjs(int objc, Xtl_Obj *const *objv) {
    Xtl_Obj *l = Xtl_NewListObj();
    if (!l) return NULL;
    for (int i = 0; i < objc; i++) {
        if (Xtl_ListAppendObj(l, objv[i]) != XTL_OK) {
            Xtl_DecrRefCount(l);
            return NULL;
        }
    }
    return l;
}

static int HexDigit(unsigned char c) {
    if (c >= '0' && c <= '9') return c - '0';
    c = (unsigned char)(c | 32);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

static int ListEscape(const char *s, int len, int *pos, char *out) {
    int i = *pos + 1;
    if (i == len) {
        *pos = i;
        out[0] = '\\';
        return 1;
    }
    unsigned c = (unsigned char)s[i++];
    switch (c) {
    case 'a': c = '\a'; break;
    case 'b': c = '\b'; break;
    case 'f': c = '\f'; break;
    case 'n': c = '\n'; break;
    case 'r': c = '\r'; break;
    case 't': c = '\t'; break;
    case 'v': c = '\v'; break;
    case '\n':
        c = ' ';
        while (i < len && (s[i] == ' ' || s[i] == '\t')) ++i;
        break;
    case 'x': case 'u': case 'U': {
        int max = c == 'x' ? 2 : c == 'u' ? 4 : 8;
        unsigned value = 0;
        int start = i;
        while (i < len && i - start < max) {
            int digit = HexDigit((unsigned char)s[i]);
            if (digit < 0 || value > 0x10ffffu / 16) break;
            value = value * 16 + (unsigned)digit;
            ++i;
        }
        if (i > start) c = value;
        break;
    }
    default:
        if (c >= '0' && c <= '7') {
            int max = c <= '3' ? 2 : 1;
            c -= '0';
            while (max-- && i < len && s[i] >= '0' && s[i] <= '7') {
                c = c * 8 + (unsigned)(s[i++] - '0');
            }
        } else {
            int start = i - 1;
            int n = DecodeUtf(s + start, (size_t)(len - start), &c);
            memcpy(out, s + start, (size_t)n);
            *pos = start + n;
            return n;
        }
        break;
    }
    *pos = i;
    return EncodeUtf(c, out);
}

int Xtl_SplitList(Xtl_Interp *ip, const char *s, int len, Xtl_Obj ***elems, int *count) {
    if (len < 0) len = s ? (int)strlen(s) : 0;
    int cap = 8, n = 0;
    Xtl_Obj **arr = (Xtl_Obj **)dt_malloc(sizeof(Xtl_Obj *) * (size_t)cap);
    if (!arr) return XTL_ERROR;
    int i = 0;
    char *buf = (char *)dt_malloc((size_t)(len > 0 ? len : 1) + 1);
    if (!buf) { dt_free(arr); return XTL_ERROR; }
    const char *error = "out of memory";
    while (i < len) {
        while (i < len && ListSpace(s[i])) i++;
        if (i >= len) break;
        int blen = 0;
        if (s[i] == '{') {
            int depth = 0;
            i++;
            while (i < len) {
                if (s[i] == '\\' && i + 1 < len) { buf[blen++] = s[i++]; buf[blen++] = s[i++]; continue; }
                if (s[i] == '{') depth++;
                else if (s[i] == '}') { if (depth == 0) break; depth--; }
                buf[blen++] = s[i++];
            }
            if (i >= len) {
                error = "unmatched open brace in list";
                goto fail;
            }
            if (++i < len && !ListSpace(s[i])) {
                error = "list element in braces followed by non-space";
                goto fail;
            }
        } else if (s[i] == '"') {
            i++;
            while (i < len && s[i] != '"') {
                if (s[i] == '\\') blen += ListEscape(s, len, &i, buf + blen);
                else buf[blen++] = s[i++];
            }
            if (i >= len) {
                error = "unmatched open quote in list";
                goto fail;
            }
            if (++i < len && !ListSpace(s[i])) {
                error = "list element in quotes followed by non-space";
                goto fail;
            }
        } else {
            while (i < len && !ListSpace(s[i])) {
                if (s[i] == '\\') blen += ListEscape(s, len, &i, buf + blen);
                else buf[blen++] = s[i++];
            }
        }
        if (n >= cap) {
            if (cap > INT_MAX / 2) goto fail;
            cap *= 2;
            Xtl_Obj **tmp = (Xtl_Obj **)dt_realloc(arr, sizeof(Xtl_Obj *) * (size_t)cap);
            if (!tmp) goto fail;
            arr = tmp;
        }
        Xtl_Obj *o = Xtl_NewStringObj(buf, blen);
        if (!o) goto fail;
        arr[n++] = o;
    }
    dt_free(buf);
    *elems = arr;
    *count = n;
    return XTL_OK;
fail:
    for (int k = 0; k < n; k++) Xtl_DecrRefCount(arr[k]);
    dt_free(arr);
    dt_free(buf);
    return Xtl_SetError(ip, "%s", error);
}

int Xtl_ListObjLength(Xtl_Interp *ip, Xtl_Obj *list, int *lenPtr) {
    Xtl_Obj **e = NULL;
    int c = 0;
    int length;
    const char *bytes = Xtl_GetStringFromObj(list, &length);
    int rc = Xtl_SplitList(ip, bytes, length, &e, &c);
    if (rc != XTL_OK) return rc;
    for (int i = 0; i < c; i++) Xtl_DecrRefCount(e[i]);
    dt_free(e);
    *lenPtr = c;
    return XTL_OK;
}

int Xtl_ListObjIndex(Xtl_Interp *ip, Xtl_Obj *list, int idx, Xtl_Obj **out) {
    Xtl_Obj **e = NULL;
    int c = 0;
    int length;
    const char *bytes = Xtl_GetStringFromObj(list, &length);
    int rc = Xtl_SplitList(ip, bytes, length, &e, &c);
    if (rc != XTL_OK) return rc;
    if (idx < 0 || idx >= c) {
        for (int i = 0; i < c; i++) Xtl_DecrRefCount(e[i]);
        dt_free(e);
        *out = NULL;
        return XTL_OK;
    }
    *out = e[idx];
    for (int i = 0; i < c; i++) if (e[i] != *out) Xtl_DecrRefCount(e[i]);
    dt_free(e);
    return XTL_OK;
}

int Xtl_ListObjAppendElement(Xtl_Interp *ip, Xtl_Obj *list, Xtl_Obj *elem) {
    (void)ip;
    return Xtl_ListAppendObj(list, elem);
}

/* Tcl constructors return an unowned reference. Runtime constructors keep
 * their existing owned-reference contract. */
static Tcl_Obj *Unowned(Xtl_Obj *obj) {
    if (obj) obj->refCount = 0;
    return obj;
}

static int CanChange(Tcl_Interp *ip, Tcl_Obj *obj) {
    if (!obj) return Xtl_SetError(ip, "cannot modify a NULL object");
    if (obj->refCount > 1) Tcl_Panic("cannot modify a shared object");
    return TCL_OK;
}

static struct Xtl_ObjVector *AllocVector(Tcl_Size length) {
    struct Xtl_ObjVector *vec;
    if (length < 0 || (size_t)length > (SIZE_MAX - sizeof(*vec)) / sizeof(Tcl_Obj *)) {
        return NULL;
    }
    vec = dt_malloc(sizeof(*vec) + (size_t)length * sizeof(Tcl_Obj *));
    if (vec) {
        vec->refs = 1;
        vec->length = length;
    }
    return vec;
}

static Xtl_Obj *SerializeVector(const struct Xtl_ObjVector *vec) {
    int total = 0;
    for (Tcl_Size i = 0; i < vec->length; ++i) {
        int length;
        const char *s = Xtl_GetStringFromObj(vec->items[i], &length);
        Tcl_Size n = WriteElement(s, length, NULL, i ? TCL_DONT_QUOTE_HASH : 0);
        if (n > INT_MAX - total - !!i) return NULL;
        total += (int)n + !!i;
    }
    Xtl_Obj *obj = Xtl_NewObjWithBytes(NULL, total);
    if (!obj) return NULL;
    char *dst = obj->bytes;
    for (Tcl_Size i = 0; i < vec->length; ++i) {
        int length;
        const char *s = Xtl_GetStringFromObj(vec->items[i], &length);
        if (i) *dst++ = ' ';
        dst += WriteElement(s, length, dst, i ? TCL_DONT_QUOTE_HASH : 0);
    }
    return obj;
}

/* Takes a fully populated vector whose elements are still borrowed. */
static Xtl_Obj *NewVectorObj(struct Xtl_ObjVector *vec, int dict) {
    if (!vec) return NULL;
    Xtl_Obj *obj = SerializeVector(vec);
    if (!obj) {
        dt_free(vec);
        return NULL;
    }
    for (Tcl_Size i = 0; i < vec->length; ++i) Xtl_IncrRefCount(vec->items[i]);
    if (dict) obj->dictRep = vec;
    else obj->listRep = vec;
    obj->stringInvalid = dict || vec->length > 0;
    return obj;
}

static Xtl_Obj *NewList(Tcl_Size length, Tcl_Obj *const *items) {
    if (length < 0 || !items) length = 0;
    struct Xtl_ObjVector *vec = AllocVector(length);
    if (!vec) return NULL;
    if (length) memcpy(vec->items, items, (size_t)length * sizeof(*items));
    return NewVectorObj(vec, 0);
}

static int EnsureList(Tcl_Interp *ip, Tcl_Obj *obj) {
    if (!obj) return Xtl_SetError(ip, "expected list");
    if (obj->listRep) return TCL_OK;
    int length, count;
    const char *s = Xtl_GetStringFromObj(obj, &length);
    Tcl_Obj **items;
    if (Xtl_SplitList(ip, s, length, &items, &count) != XTL_OK) return TCL_ERROR;
    struct Xtl_ObjVector *vec = AllocVector(count);
    if (vec) memcpy(vec->items, items, (size_t)count * sizeof(*items));
    else for (int i = 0; i < count; ++i) Xtl_DecrRefCount(items[i]);
    dt_free(items);
    if (!vec) return Xtl_SetError(ip, "out of memory");
    obj->listRep = vec;
    return TCL_OK;
}

static int ContainsObj(Tcl_Obj *obj, Tcl_Obj *needle) {
    if (obj == needle) return 1;
    if (!obj) return 0;
    const struct Xtl_ObjVector *vectors[] = {obj->listRep, obj->dictRep};
    for (size_t j = 0; j < sizeof(vectors) / sizeof(*vectors); ++j) {
        const struct Xtl_ObjVector *vec = vectors[j];
        if (!vec) continue;
        for (Tcl_Size i = 0; i < vec->length; ++i) {
            if (ContainsObj(vec->items[i], needle)) return 1;
        }
    }
    return 0;
}

Tcl_Obj *Tcl_NewObj(void) { return Unowned(Xtl_NewStringObj("", 0)); }
Tcl_Obj *Tcl_DuplicateObj(Tcl_Obj *obj) { return Unowned(Xtl_DuplicateObj(obj)); }
void Tcl_IncrRefCount(Tcl_Obj *obj) { Xtl_IncrRefCount(obj); }
void Tcl_DecrRefCount(Tcl_Obj *obj) { Xtl_DecrRefCount(obj); }
void Tcl_BounceRefCount(Tcl_Obj *obj) { if (obj && !obj->refCount) Xtl_DecrRefCount(obj); }
int Tcl_IsShared(Tcl_Obj *obj) { return obj && obj->refCount > 1; }

void Tcl_InvalidateStringRep(Tcl_Obj *obj) {
    /* Strings are also consumed by native Xtl commands. Keep their buffers
     * available; the writable byte-array representation is regenerated. */
    if (!obj) return;
    obj->stringInvalid = 1;
    if (!obj->byteArray) return;
    char *bytes = dt_realloc(obj->bytes, (size_t)obj->byteArrayLength * 2 + 1);
    if (!bytes) abort();
    obj->bytes = bytes;
    obj->byteArrayDirty = 1;
    ReleaseVector(obj->listRep);
    ReleaseVector(obj->dictRep);
    obj->listRep = NULL;
    obj->dictRep = NULL;
    dt_free(obj->unicode);
    obj->unicode = NULL;
    obj->hasInt = 0;
    obj->hasDouble = 0;
    if (obj->bigValue) {
        mp_clear(obj->bigValue);
        dt_free(obj->bigValue);
        obj->bigValue = NULL;
    }
}

int Tcl_HasStringRep(Tcl_Obj *obj) { return obj && !obj->stringInvalid; }

char *Tcl_InitStringRep(Tcl_Obj *obj, const char *bytes, size_t length) {
    if (!obj || length > INT_MAX) return NULL;
    if (bytes) {
        char *replacement = dt_malloc(length + 1);
        if (!replacement) return NULL;
        memcpy(replacement, bytes, length);
        dt_free(obj->bytes);
        obj->bytes = replacement;
    } else {
        char *replacement = dt_realloc(obj->bytes, length + 1);
        if (!replacement) return NULL;
        obj->bytes = replacement;
    }
    obj->bytes[length] = '\0';
    obj->length = (int)length;
    obj->stringInvalid = 0;
    return obj->bytes;
}

void Tcl_FreeInternalRep(Tcl_Obj *obj) {
    if (!obj || (obj->customRep && obj->customRep->freeing)) return;
    ClearCustomRep(obj);
    ReleaseVector(obj->listRep);
    ReleaseVector(obj->dictRep);
    obj->listRep = NULL;
    obj->dictRep = NULL;
    dt_free(obj->unicode);
    obj->unicode = NULL;
    SyncByteArray(obj);
    dt_free(obj->byteArray);
    obj->byteArray = NULL;
    obj->hasInt = 0;
    obj->hasDouble = 0;
    if (obj->bigValue) {
        mp_clear(obj->bigValue);
        dt_free(obj->bigValue);
        obj->bigValue = NULL;
    }
}

void Tcl_StoreInternalRep(Tcl_Obj *obj, const Tcl_ObjType *type, const Tcl_ObjInternalRep *data) {
    if (obj->customRep && obj->customRep->freeing) Tcl_Panic("cannot store an object type while freeing it");
    struct Xtl_CustomRep *rep = dt_malloc(sizeof(*rep));
    if (!rep) Tcl_Panic("unable to allocate an object representation");
    *rep = (struct Xtl_CustomRep){.type = type, .data = *data};
    Tcl_FreeInternalRep(obj);
    obj->customRep = rep;
}

Tcl_ObjInternalRep *Tcl_FetchInternalRep(Tcl_Obj *obj, const Tcl_ObjType *type) {
    return obj && obj->customRep && obj->customRep->type == type ? &obj->customRep->data : NULL;
}

#define TYPE_HAS(type, member) \
    ((type) && (type)->version >= offsetof(Tcl_ObjType, member) + sizeof((type)->member) && (type)->member)

static const Tcl_ObjType *CustomType(Tcl_Obj *obj) {
    return obj && obj->customRep ? obj->customRep->type : NULL;
}

Tcl_Obj *Tcl_NewListObj(Tcl_Size objc, Tcl_Obj *const *objv) {
    return Unowned(NewList(objc, objv));
}

void Tcl_SetListObj(Tcl_Obj *obj, Tcl_Size objc, Tcl_Obj *const *objv) {
    if (CanChange(NULL, obj) != TCL_OK) abort();
    if (!objv) objc = 0;
    for (Tcl_Size i = 0; i < objc; ++i) {
        if (ContainsObj(objv[i], obj)) abort();
    }
    ReplaceValue(obj, NewList(objc, objv));
}

int Tcl_ListObjGetElements(Tcl_Interp *ip, Tcl_Obj *obj, Tcl_Size *length, Tcl_Obj ***items) {
    const Tcl_ObjType *type = CustomType(obj);
    if (TYPE_HAS(type, getElementsProc)) {
        Tcl_Size ignoredLength;
        Tcl_Obj **ignoredItems;
        return type->getElementsProc(ip, obj, length ? length : &ignoredLength,
                                     items ? items : &ignoredItems);
    }
    if (EnsureList(ip, obj) != TCL_OK) return TCL_ERROR;
    if (length) *length = obj->listRep->length;
    if (items) *items = obj->listRep->items;
    return TCL_OK;
}

int Tcl_ListObjLength(Tcl_Interp *ip, Tcl_Obj *obj, Tcl_Size *length) {
    const Tcl_ObjType *type = CustomType(obj);
    if (TYPE_HAS(type, lengthProc)) {
        Tcl_Size found = type->lengthProc(obj);
        if (length) *length = found;
        return TCL_OK;
    }
    return Tcl_ListObjGetElements(ip, obj, length, NULL);
}

int Tcl_ListObjIndex(Tcl_Interp *ip, Tcl_Obj *obj, Tcl_Size index, Tcl_Obj **result) {
    const Tcl_ObjType *type = CustomType(obj);
    if (TYPE_HAS(type, indexProc)) return type->indexProc(ip, obj, index, result);
    if (EnsureList(ip, obj) != TCL_OK) return TCL_ERROR;
    *result = index >= 0 && index < obj->listRep->length ? obj->listRep->items[index] : NULL;
    return TCL_OK;
}

int Tcl_ListObjReplace(Tcl_Interp *ip, Tcl_Obj *obj, Tcl_Size first, Tcl_Size count,
                       Tcl_Size objc, Tcl_Obj *const *objv) {
    if (CanChange(ip, obj) != TCL_OK) return TCL_ERROR;
    const Tcl_ObjType *type = CustomType(obj);
    if (TYPE_HAS(type, replaceProc)) return type->replaceProc(ip, obj, first, count, objc, objv);
    if (EnsureList(ip, obj) != TCL_OK) return TCL_ERROR;
    struct Xtl_ObjVector *old = obj->listRep;
    if (first < 0) first = 0;
    if (first > old->length) first = old->length;
    if (count < 0) count = 0;
    if (count > old->length - first) count = old->length - first;
    if (objc < 0) objc = 0;
    if (objc > PTRDIFF_MAX - (old->length - count)) return Xtl_SetError(ip, "list too large");
    if (!count && !objc) return TCL_OK;
    for (Tcl_Size i = 0; i < objc; ++i) {
        if (ContainsObj(objv[i], obj)) return Xtl_SetError(ip, "cannot create a circular list");
    }
    struct Xtl_ObjVector *next = AllocVector(old->length - count + objc);
    if (!next) return Xtl_SetError(ip, "out of memory");
    memcpy(next->items, old->items, (size_t)first * sizeof(*objv));
    if (objc) memcpy(next->items + first, objv, (size_t)objc * sizeof(*objv));
    memcpy(next->items + first + objc, old->items + first + count,
           (size_t)(old->length - first - count) * sizeof(*objv));
    Xtl_Obj *result = NewVectorObj(next, 0);
    if (!result) return Xtl_SetError(ip, "list too large or out of memory");
    ReplaceValue(obj, result);
    return TCL_OK;
}

int Tcl_ListObjAppendElement(Tcl_Interp *ip, Tcl_Obj *obj, Tcl_Obj *item) {
    Tcl_Size length;
    if (CanChange(ip, obj) != TCL_OK || Tcl_ListObjLength(ip, obj, &length) != TCL_OK) return TCL_ERROR;
    return Tcl_ListObjReplace(ip, obj, length, 0, 1, &item);
}

int Tcl_ListObjAppendList(Tcl_Interp *ip, Tcl_Obj *obj, Tcl_Obj *append) {
    Tcl_Size length, appendLength;
    Tcl_Obj **items;
    if (CanChange(ip, obj) != TCL_OK ||
        Tcl_ListObjLength(ip, obj, &length) != TCL_OK ||
        Tcl_ListObjGetElements(ip, append, &appendLength, &items) != TCL_OK) return TCL_ERROR;
    return Tcl_ListObjReplace(ip, obj, length, 0, appendLength, items);
}

int Tcl_ListObjRange(Tcl_Interp *ip, Tcl_Obj *obj, Tcl_Size first, Tcl_Size last, Tcl_Obj **result) {
    const Tcl_ObjType *type = CustomType(obj);
    if (TYPE_HAS(type, sliceProc)) return type->sliceProc(ip, obj, first, last, result);
    if (EnsureList(ip, obj) != TCL_OK) return TCL_ERROR;
    if (first < 0) first = 0;
    if (last >= obj->listRep->length) last = obj->listRep->length - 1;
    Tcl_Obj *range = last < first ? Tcl_NewListObj(0, NULL) :
        Tcl_NewListObj(last - first + 1, obj->listRep->items + first);
    if (!range) return Xtl_SetError(ip, "out of memory");
    *result = range;
    return TCL_OK;
}

int Tcl_ListObjReverse(Tcl_Interp *ip, Tcl_Obj *obj, Tcl_Obj **result) {
    const Tcl_ObjType *type = CustomType(obj);
    if (TYPE_HAS(type, reverseProc)) return type->reverseProc(ip, obj, result);
    if (EnsureList(ip, obj) != TCL_OK) return TCL_ERROR;
    Tcl_Size length = obj->listRep->length;
    struct Xtl_ObjVector *next = AllocVector(length);
    if (!next) return Xtl_SetError(ip, "out of memory");
    for (Tcl_Size i = 0; i < length; ++i) next->items[i] = obj->listRep->items[length - i - 1];
    Tcl_Obj *reversed = NewVectorObj(next, 0);
    if (!reversed) return Xtl_SetError(ip, "out of memory");
    *result = Unowned(reversed);
    return TCL_OK;
}

int Tcl_ListObjRepeat(Tcl_Interp *ip, Tcl_Size count, Tcl_Size objc,
                      Tcl_Obj *const *objv, Tcl_Obj **result) {
    if (count < 0 || objc < 0 || (objc && count > PTRDIFF_MAX / objc)) {
        return Xtl_SetError(ip, "invalid list repeat count");
    }
    struct Xtl_ObjVector *next = AllocVector(count * objc);
    if (!next) return Xtl_SetError(ip, "out of memory");
    for (Tcl_Size i = 0; i < next->length; i += objc) {
        memcpy(next->items + i, objv, (size_t)objc * sizeof(*objv));
    }
    Tcl_Obj *repeated = NewVectorObj(next, 0);
    if (!repeated) return Xtl_SetError(ip, "list too large or out of memory");
    *result = Unowned(repeated);
    return TCL_OK;
}

static Tcl_Size FindDictKey(const struct Xtl_ObjVector *vec, Tcl_Obj *key) {
    int length;
    const char *s = Xtl_GetStringFromObj(key, &length);
    for (Tcl_Size i = 0; i < vec->length; i += 2) {
        int otherLength;
        const char *other = Xtl_GetStringFromObj(vec->items[i], &otherLength);
        if (length == otherLength && !memcmp(s, other, (size_t)length)) return i;
    }
    return -1;
}

static int EnsureDict(Tcl_Interp *ip, Tcl_Obj *obj) {
    if (obj && obj->dictRep) return TCL_OK;
    if (EnsureList(ip, obj) != TCL_OK) return TCL_ERROR;
    const struct Xtl_ObjVector *list = obj->listRep;
    if (list->length % 2) return Xtl_SetError(ip, "missing value to go with key");
    struct Xtl_ObjVector *vec = AllocVector(list->length);
    if (!vec) return Xtl_SetError(ip, "out of memory");
    vec->length = 0;
    for (Tcl_Size i = 0; i < list->length; i += 2) {
        Tcl_Size found = FindDictKey(vec, list->items[i]);
        if (found < 0) {
            found = vec->length;
            vec->length += 2;
            vec->items[found] = list->items[i];
        }
        vec->items[found + 1] = list->items[i + 1];
    }
    for (Tcl_Size i = 0; i < vec->length; ++i) Xtl_IncrRefCount(vec->items[i]);
    obj->dictRep = vec;
    return TCL_OK;
}

Tcl_Obj *Tcl_NewDictObj(void) {
    return Unowned(NewVectorObj(AllocVector(0), 1));
}

int Tcl_DictObjGet(Tcl_Interp *ip, Tcl_Obj *obj, Tcl_Obj *key, Tcl_Obj **value) {
    if (EnsureDict(ip, obj) != TCL_OK) {
        *value = NULL;
        return TCL_ERROR;
    }
    Tcl_Size found = FindDictKey(obj->dictRep, key);
    *value = found < 0 ? NULL : obj->dictRep->items[found + 1];
    return TCL_OK;
}

int Tcl_DictObjSize(Tcl_Interp *ip, Tcl_Obj *obj, Tcl_Size *size) {
    if (EnsureDict(ip, obj) != TCL_OK) return TCL_ERROR;
    *size = obj->dictRep->length / 2;
    return TCL_OK;
}

static int ChangeDict(Tcl_Interp *ip, Tcl_Obj *obj, Tcl_Obj *key, Tcl_Obj *value) {
    if (CanChange(ip, obj) != TCL_OK || EnsureDict(ip, obj) != TCL_OK) return TCL_ERROR;
    struct Xtl_ObjVector *old = obj->dictRep;
    Tcl_Size found = FindDictKey(old, key);
    if (found < 0 && !value) return TCL_OK;
    if (value && (ContainsObj(key, obj) || ContainsObj(value, obj))) {
        return Xtl_SetError(ip, "cannot create a circular dictionary");
    }
    if (value && found < 0 && old->length > PTRDIFF_MAX - 2) {
        return Xtl_SetError(ip, "dictionary too large");
    }
    Tcl_Size length = old->length + (value ? (found < 0 ? 2 : 0) : -2);
    struct Xtl_ObjVector *next = AllocVector(length);
    if (!next) return Xtl_SetError(ip, "out of memory");
    if (value) {
        memcpy(next->items, old->items, (size_t)old->length * sizeof(*old->items));
        if (found < 0) {
            found = old->length;
            next->items[found] = key;
        }
        next->items[found + 1] = value;
    } else {
        memcpy(next->items, old->items, (size_t)found * sizeof(*old->items));
        memcpy(next->items + found, old->items + found + 2,
               (size_t)(length - found) * sizeof(*old->items));
    }
    Tcl_Obj *updated = NewVectorObj(next, 1);
    if (!updated) return Xtl_SetError(ip, "dictionary too large or out of memory");
    ReplaceValue(obj, updated);
    return TCL_OK;
}

int Tcl_DictObjPut(Tcl_Interp *ip, Tcl_Obj *obj, Tcl_Obj *key, Tcl_Obj *value) {
    return ChangeDict(ip, obj, key, value);
}

int Tcl_DictObjRemove(Tcl_Interp *ip, Tcl_Obj *obj, Tcl_Obj *key) {
    return ChangeDict(ip, obj, key, NULL);
}

int Tcl_DictObjFirst(Tcl_Interp *ip, Tcl_Obj *obj, Tcl_DictSearch *search,
                     Tcl_Obj **key, Tcl_Obj **value, int *done) {
    search->state = NULL;
    search->index = 0;
    if (EnsureDict(ip, obj) != TCL_OK) return TCL_ERROR;
    search->state = obj->dictRep;
    ++obj->dictRep->refs;
    Tcl_DictObjNext(search, key, value, done);
    return TCL_OK;
}

void Tcl_DictObjDone(Tcl_DictSearch *search) {
    ReleaseVector(search->state);
    search->state = NULL;
}

void Tcl_DictObjNext(Tcl_DictSearch *search, Tcl_Obj **key, Tcl_Obj **value, int *done) {
    struct Xtl_ObjVector *vec = search->state;
    if (!vec || search->index >= vec->length) {
        Tcl_DictObjDone(search);
        if (key) *key = NULL;
        if (value) *value = NULL;
        if (done) *done = 1;
        return;
    }
    if (key) *key = vec->items[search->index];
    if (value) *value = vec->items[search->index + 1];
    if (done) *done = 0;
    search->index += 2;
}

static int ChangeDictPath(Tcl_Interp *ip, Tcl_Obj *obj, Tcl_Size keyc,
                          Tcl_Obj *const *keyv, Tcl_Obj *value) {
    if (keyc == 1) return ChangeDict(ip, obj, keyv[0], value);
    Tcl_Obj *child;
    if (Tcl_DictObjGet(ip, obj, keyv[0], &child) != TCL_OK) return TCL_ERROR;
    if (!child && !value) return Xtl_SetError(ip, "key \"%s\" not known in dictionary",
                                            Tcl_GetString(keyv[0]));
    Tcl_Obj *copy = child ? Xtl_DuplicateObj(child) : NewVectorObj(AllocVector(0), 1);
    if (!copy) return Xtl_SetError(ip, "out of memory");
    int rc = ChangeDictPath(ip, copy, keyc - 1, keyv + 1, value);
    if (rc == TCL_OK) rc = ChangeDict(ip, obj, keyv[0], copy);
    Xtl_DecrRefCount(copy);
    return rc;
}

static int DictPath(Tcl_Interp *ip, Tcl_Obj *obj, Tcl_Size keyc,
                    Tcl_Obj *const *keyv, Tcl_Obj *value) {
    if (keyc < 1) return Xtl_SetError(ip, "dictionary key path is empty");
    if (CanChange(ip, obj) != TCL_OK) return TCL_ERROR;
    for (Tcl_Size i = 0; i < keyc; ++i) {
        if (ContainsObj(keyv[i], obj)) return Xtl_SetError(ip, "cannot create a circular dictionary");
    }
    if (ContainsObj(value, obj)) return Xtl_SetError(ip, "cannot create a circular dictionary");
    /* Hold the value until all parents have been replaced. On failure it
     * still belongs to the caller, including a zero-reference argument. */
    Tcl_IncrRefCount(value);
    int rc = ChangeDictPath(ip, obj, keyc, keyv, value);
    if (value) --value->refCount;
    return rc;
}

int Tcl_DictObjPutKeyList(Tcl_Interp *ip, Tcl_Obj *obj, Tcl_Size keyc,
                          Tcl_Obj *const *keyv, Tcl_Obj *value) {
    return DictPath(ip, obj, keyc, keyv, value);
}

int Tcl_DictObjRemoveKeyList(Tcl_Interp *ip, Tcl_Obj *obj, Tcl_Size keyc, Tcl_Obj *const *keyv) {
    return DictPath(ip, obj, keyc, keyv, NULL);
}

static Tcl_Size StringLength(const char *bytes, Tcl_Size length) {
    if (!bytes) return length > 0 ? length : 0;
    return length < 0 ? (Tcl_Size)strlen(bytes) : length;
}

char *Tcl_GetString(Tcl_Obj *obj) { return (char *)Xtl_GetString(obj); }

char *Tcl_GetStringFromObj(Tcl_Obj *obj, Tcl_Size *length) {
    int byteLength;
    char *bytes = (char *)Xtl_GetStringFromObj(obj, &byteLength);
    if (length) *length = byteLength;
    return bytes;
}

static Xtl_Obj *NewString(const char *bytes, Tcl_Size length) {
    length = StringLength(bytes, length);
    if (length > INT_MAX) return NULL;
    return Xtl_NewStringObj(bytes, (int)length);
}

Tcl_Obj *Tcl_NewStringObj(const char *bytes, Tcl_Size length) {
    return Unowned(NewString(bytes, length));
}

void Tcl_SetStringObj(Tcl_Obj *obj, const char *bytes, Tcl_Size length) {
    ReplaceValue(obj, NewString(bytes, length));
}

static Xtl_Obj *NewUnicode(const Tcl_UniChar *unicode, Tcl_Size length) {
    if (length < 0) {
        length = 0;
        if (unicode) while (unicode[length]) ++length;
    }
    if (length > INT_MAX / 4 || (length && !unicode)) return NULL;
    Xtl_Obj *obj = Xtl_NewStringObj(NULL, (int)length * 4);
    if (!obj) return NULL;
    int n = 0;
    for (Tcl_Size i = 0; i < length; ++i) n += EncodeUtf((unsigned)unicode[i], obj->bytes + n);
    obj->length = n;
    obj->bytes[n] = '\0';
    obj->stringInvalid = length > 0;
    return obj;
}

Tcl_Obj *Tcl_NewUnicodeObj(const Tcl_UniChar *unicode, Tcl_Size length) {
    return Unowned(NewUnicode(unicode, length));
}

void Tcl_SetUnicodeObj(Tcl_Obj *obj, const Tcl_UniChar *unicode, Tcl_Size length) {
    ReplaceValue(obj, NewUnicode(unicode, length));
}

Tcl_UniChar *Tcl_GetUnicodeFromObj(Tcl_Obj *obj, Tcl_Size *length) {
    if (!obj) return NULL;
    if (!obj->unicode) {
        const char *s = Xtl_GetString(obj);
        size_t count = (size_t)obj->length + 1;
        if (count > SIZE_MAX / sizeof(*obj->unicode)) return NULL;
        obj->unicode = dt_malloc(count * sizeof(*obj->unicode));
        if (!obj->unicode) return NULL;
        int n = 0;
        for (int i = 0; i < obj->length;) {
            unsigned code;
            i += DecodeUtf(s + i, (size_t)(obj->length - i), &code);
            obj->unicode[n++] = (int)code;
        }
        obj->unicode[n] = 0;
        obj->unicodeLength = n;
    }
    if (length) *length = obj->unicodeLength;
    return obj->unicode;
}

Tcl_UniChar *Tcl_GetUnicode(Tcl_Obj *obj) { return Tcl_GetUnicodeFromObj(obj, NULL); }

int Tcl_GetUniChar(Tcl_Obj *obj, Tcl_Size index) {
    if (obj && obj->byteArray && obj->stringInvalid) {
        return index >= 0 && index < obj->byteArrayLength ? obj->byteArray[index] : -1;
    }
    Tcl_Size length;
    Tcl_UniChar *unicode = Tcl_GetUnicodeFromObj(obj, &length);
    return unicode && index >= 0 && index < length ? unicode[index] : -1;
}

Tcl_Size Tcl_GetCharLength(Tcl_Obj *obj) {
    if (obj && obj->byteArray && obj->stringInvalid) return obj->byteArrayLength;
    Tcl_Size length = 0;
    Tcl_GetUnicodeFromObj(obj, &length);
    return length;
}

Tcl_Obj *Tcl_GetRange(Tcl_Obj *obj, Tcl_Size first, Tcl_Size last) {
    if (obj && obj->byteArray && obj->stringInvalid) {
        Tcl_Size length = obj->byteArrayLength;
        if (first < 0) first = 0;
        if (last < 0 || last >= length) last = length - 1;
        if (last < first) return Tcl_NewObj();
        return Tcl_NewByteArrayObj(obj->byteArray + first, last - first + 1);
    }
    Tcl_Size length;
    Tcl_UniChar *unicode = Tcl_GetUnicodeFromObj(obj, &length);
    if (!unicode) return NULL;
    if (first < 0) first = 0;
    if (last < 0 || last >= length) last = length - 1;
    if (last < first) return Tcl_NewObj();
    return Tcl_NewUnicodeObj(unicode + first, last - first + 1);
}

int Tcl_IsEmpty(Tcl_Obj *obj) {
    if (!obj) return 1;
    if (obj->byteArray) return obj->byteArrayLength == 0;
    Xtl_GetString(obj);
    return obj->length == 0;
}

static Xtl_Obj *NewByteArray(const unsigned char *bytes, Tcl_Size length) {
    if (length < 0 || length > INT_MAX / 2) return NULL;
    Xtl_Obj *obj = Xtl_NewStringObj(NULL, (int)length * 2);
    if (!obj) return NULL;
    obj->byteArray = dt_calloc((size_t)length + 1, 1);
    if (!obj->byteArray) {
        Xtl_DecrRefCount(obj);
        return NULL;
    }
    if (bytes && length) memcpy(obj->byteArray, bytes, (size_t)length);
    obj->byteArrayLength = (int)length;
    obj->byteArrayDirty = 1;
    SyncByteArray(obj);
    obj->stringInvalid = 1;
    return obj;
}

Tcl_Obj *Tcl_NewByteArrayObj(const unsigned char *bytes, Tcl_Size length) {
    return Unowned(NewByteArray(bytes, length));
}

void Tcl_SetByteArrayObj(Tcl_Obj *obj, const unsigned char *bytes, Tcl_Size length) {
    ReplaceValue(obj, NewByteArray(bytes, length));
}

unsigned char *Tcl_GetBytesFromObj(Tcl_Interp *ip, Tcl_Obj *obj, Tcl_Size *length) {
    if (!obj) return NULL;
    if (!obj->byteArray) {
        const char *s = Xtl_GetString(obj);
        unsigned char *bytes = dt_malloc((size_t)obj->length + 1);
        if (!bytes) {
            Xtl_SetError(ip, "out of memory");
            return NULL;
        }
        int n = 0;
        for (int i = 0; i < obj->length;) {
            unsigned code;
            i += DecodeUtf(s + i, (size_t)(obj->length - i), &code);
            if (code > UCHAR_MAX) {
                dt_free(bytes);
                Xtl_SetError(ip, "string contains non-byte character");
                return NULL;
            }
            bytes[n++] = (unsigned char)code;
        }
        if (n > INT_MAX / 2) {
            dt_free(bytes);
            Xtl_SetError(ip, "byte array too large");
            return NULL;
        }
        bytes[n] = 0;
        obj->byteArray = bytes;
        obj->byteArrayLength = n;
    }
    if (length) *length = obj->byteArrayLength;
    return obj->byteArray;
}

unsigned char *Tcl_GetByteArrayFromObj(Tcl_Obj *obj, Tcl_Size *length) {
    return Tcl_GetBytesFromObj(NULL, obj, length);
}

unsigned char *Tcl_SetByteArrayLength(Tcl_Obj *obj, Tcl_Size length) {
    if (CanChange(NULL, obj) != TCL_OK) abort();
    if (length < 0 || length > INT_MAX / 2) return NULL;
    Xtl_Obj *replacement = NewByteArray(NULL, length);
    if (!replacement) return NULL;
    if (obj->byteArray) {
        Tcl_Size count = obj->byteArrayLength < length ? obj->byteArrayLength : length;
        memcpy(replacement->byteArray, obj->byteArray, (size_t)count);
    } else {
        const char *s = Xtl_GetString(obj);
        int i = 0;
        for (Tcl_Size n = 0; n < length && i < obj->length; ++n) {
            unsigned code;
            i += DecodeUtf(s + i, (size_t)(obj->length - i), &code);
            if (code > UCHAR_MAX) {
                Xtl_DecrRefCount(replacement);
                return NULL;
            }
            replacement->byteArray[n] = (unsigned char)code;
        }
    }
    replacement->byteArrayDirty = 1;
    ReplaceValue(obj, replacement);
    return obj->byteArray;
}

void Tcl_AppendToObj(Tcl_Obj *obj, const char *bytes, Tcl_Size length) {
    length = StringLength(bytes, length);
    if (!length) return;
    const char *src = Xtl_GetString(obj);
    if (!obj || obj->refCount > 1 || length > INT_MAX - obj->length) abort();
    Xtl_Obj *replacement = Xtl_NewStringObj(NULL, obj->length + (int)length);
    if (!replacement) abort();
    memcpy(replacement->bytes, src, (size_t)obj->length);
    if (bytes) memcpy(replacement->bytes + obj->length, bytes, (size_t)length);
    ReplaceValue(obj, replacement);
}

void Tcl_AppendUnicodeToObj(Tcl_Obj *obj, const Tcl_UniChar *unicode, Tcl_Size length) {
    Xtl_Obj *append = NewUnicode(unicode, length);
    if (!append) abort();
    Tcl_AppendToObj(obj, append->bytes, append->length);
    Xtl_DecrRefCount(append);
}

void Tcl_AppendObjToObj(Tcl_Obj *obj, Tcl_Obj *append) {
    if (obj && obj->byteArray && append && append->byteArray) {
        Tcl_Size oldLength = obj->byteArrayLength;
        Tcl_Size appendLength = append->byteArrayLength;
        int same = obj == append;
        unsigned char *bytes = Tcl_SetByteArrayLength(obj, oldLength + appendLength);
        if (!bytes) abort();
        memcpy(bytes + oldLength, same ? bytes : append->byteArray, (size_t)appendLength);
        return;
    }
    int length;
    const char *s = Xtl_GetStringFromObj(append, &length);
    Tcl_AppendToObj(obj, s, length);
}

void Tcl_AppendStringsToObj(Tcl_Obj *obj, ...) {
    va_list ap;
    va_start(ap, obj);
    const char *s;
    while ((s = va_arg(ap, const char *)) != NULL) Tcl_AppendToObj(obj, s, -1);
    va_end(ap);
}

static Tcl_Size UtfPrefix(const char *s, Tcl_Size length, Tcl_Size wanted) {
    Tcl_Size i = 0;
    while (i < wanted) {
        unsigned code;
        int n = DecodeUtf(s + i, (size_t)(length - i), &code);
        if (n > wanted - i) break;
        i += n;
    }
    return i;
}

void Tcl_AppendLimitedToObj(Tcl_Obj *obj, const char *bytes, Tcl_Size length,
                            Tcl_Size limit, const char *ellipsis) {
    length = StringLength(bytes, length);
    if (limit <= 0) return;
    if (length <= limit) {
        Tcl_AppendToObj(obj, bytes, length);
        return;
    }
    if (!ellipsis) ellipsis = "...";
    Tcl_Size dots = (Tcl_Size)strlen(ellipsis);
    if (dots > limit) dots = UtfPrefix(ellipsis, dots, limit);
    Xtl_Obj *part = NewString(bytes, UtfPrefix(bytes, length, limit - dots));
    if (!part) abort();
    Tcl_AppendToObj(part, ellipsis, dots);
    Tcl_AppendObjToObj(obj, part);
    Xtl_DecrRefCount(part);
}

int Tcl_AttemptSetObjLength(Tcl_Obj *obj, Tcl_Size length) {
    if (!obj || obj->refCount > 1 || length < 0 || length > INT_MAX) return 0;
    const char *src = Xtl_GetString(obj);
    Xtl_Obj *replacement = Xtl_NewStringObj(NULL, (int)length);
    if (!replacement) return 0;
    int used = obj->length < length ? obj->length : (int)length;
    if (used) memcpy(replacement->bytes, src, (size_t)used);
    ReplaceValue(obj, replacement);
    return 1;
}

void Tcl_SetObjLength(Tcl_Obj *obj, Tcl_Size length) {
    if (!Tcl_AttemptSetObjLength(obj, length)) abort();
}

static Xtl_Obj *VPrintfObj(const char *fmt, va_list args) {
    va_list copy;
    va_copy(copy, args);
    int n = vsnprintf(NULL, 0, fmt, copy);
    va_end(copy);
    if (n < 0) return NULL;
    Xtl_Obj *obj = Xtl_NewStringObj(NULL, n);
    if (obj) vsnprintf(obj->bytes, (size_t)n + 1, fmt, args);
    return obj;
}

Tcl_Obj *Tcl_ObjPrintf(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    Xtl_Obj *obj = VPrintfObj(fmt, ap);
    va_end(ap);
    return Unowned(obj);
}

void Tcl_AppendPrintfToObj(Tcl_Obj *obj, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    Xtl_Obj *text = VPrintfObj(fmt, ap);
    va_end(ap);
    if (!text) abort();
    Tcl_AppendObjToObj(obj, text);
    Xtl_DecrRefCount(text);
}

static int EqualFolded(const char *s, Tcl_Size length, const char *word) {
    if ((Tcl_Size)strlen(word) != length) return 0;
    for (Tcl_Size i = 0; i < length; ++i) {
        if (tolower((unsigned char)s[i]) != word[i]) return 0;
    }
    return 1;
}

static int IntegerBase(const char **begin, const char *end) {
    const char *s = *begin;
    int base = 10;
    if (end - s >= 2 && s[0] == '0') {
        switch (tolower((unsigned char)s[1])) {
        case 'b': base = 2; break;
        case 'o': base = 8; break;
        case 'x': base = 16; break;
        case 'd': break;
        default: return base;
        }
        *begin += 2;
    }
    return base;
}

static int ParseInteger(const char *begin, const char *end, mp_int *out) {
    int negative = begin < end && *begin == '-';
    if (begin < end && (*begin == '+' || *begin == '-')) ++begin;
    int base = IntegerBase(&begin, end);
    if (begin == end || *begin == '_' || end[-1] == '_') return 0;
    for (const char *p = begin; p < end; ++p) {
        int digit = HexDigit((unsigned char)*p);
        if (*p != '_' && (digit < 0 || digit >= base)) return 0;
    }
    char *digits = dt_malloc((size_t)(end - begin) + 2);
    if (!digits) return 0;
    char *dst = digits;
    if (negative) *dst++ = '-';
    while (begin < end) {
        if (*begin != '_') *dst++ = *begin;
        ++begin;
    }
    *dst = '\0';
    int ok = mp_read_radix(out, digits, base) == MP_OKAY;
    dt_free(digits);
    return ok;
}

static int ParseDouble(const char *begin, const char *end, double *out) {
    const char *body = begin;
    if (body < end && (*body == '+' || *body == '-')) ++body;
    if (EqualFolded(body, end - body, "inf") || EqualFolded(body, end - body, "infinity")) {
        *out = *begin == '-' ? -INFINITY : INFINITY;
        return 1;
    }
    if (EqualFolded(body, end - body, "nan") ||
        (end - body >= 6 && EqualFolded(body, 3, "nan") && body[3] == '(' && end[-1] == ')')) {
        for (const char *p = body + 4; end - body > 3 && p < end - 1; ++p) {
            if (HexDigit((unsigned char)*p) < 0) return 0;
        }
        *out = *begin == '-' ? -NAN : NAN;
        return 1;
    }
    char *decimal = dt_malloc((size_t)(end - begin) + 1);
    if (!decimal) return 0;
    char *dst = decimal;
    int previousDigit = 0;
    for (const char *p = begin; p < end; ++p) {
        if (*p == '_' && previousDigit) {
            while (p + 1 < end && p[1] == '_') ++p;
            if (p + 1 < end && p[1] >= '0' && p[1] <= '9') continue;
        }
        previousDigit = *p >= '0' && *p <= '9';
        if (!previousDigit && *p != '+' && *p != '-' && *p != '.' && *p != 'e' && *p != 'E') {
            dt_free(decimal);
            return 0;
        }
        *dst++ = *p;
    }
    *dst = '\0';
    char *tail;
    double value = strtod(decimal, &tail);
    int valid = tail == dst && tail != decimal;
    dt_free(decimal);
    if (valid) *out = value;
    return valid;
}

static int FitsWide(const mp_int *big, Tcl_WideInt *out) {
    if (mp_count_bits(big) > 64) return 0;
    Tcl_WideUInt magnitude = mp_get_mag_u64(big);
    if (mp_isneg(big) == MP_YES) {
        if (magnitude > (Tcl_WideUInt)LLONG_MAX + 1) return 0;
        *out = -(Tcl_WideInt)(magnitude - 1) - 1;
    } else {
        if (magnitude > LLONG_MAX) return 0;
        *out = (Tcl_WideInt)magnitude;
    }
    return 1;
}

static int ObjectNumber(Tcl_Obj *obj, int integerOnly) {
    if (!obj) return 0;
    if (obj->bigValue) return TCL_NUMBER_BIG;
    if (obj->hasInt) return TCL_NUMBER_INT;
    if (obj->hasDouble) {
        return integerOnly ? 0 : (isnan(obj->doubleVal) ? TCL_NUMBER_NAN : TCL_NUMBER_DOUBLE);
    }
    const char *begin = Tcl_GetString(obj);
    const char *end = begin + obj->length;
    while (begin < end && ListSpace(*begin)) ++begin;
    while (end > begin && ListSpace(end[-1])) --end;
    if (begin == end) return 0;
    mp_int big;
    if (mp_init(&big) != MP_OKAY) return 0;
    if (ParseInteger(begin, end, &big)) {
        if (FitsWide(&big, &obj->wideValue)) {
            obj->hasInt = 1;
            mp_clear(&big);
            return TCL_NUMBER_INT;
        }
        obj->bigValue = dt_malloc(sizeof(*obj->bigValue));
        if (obj->bigValue) {
            *obj->bigValue = big;
            return TCL_NUMBER_BIG;
        }
    }
    mp_clear(&big);
    if (!integerOnly && ParseDouble(begin, end, &obj->doubleVal)) {
        obj->hasDouble = 1;
        return isnan(obj->doubleVal) ? TCL_NUMBER_NAN : TCL_NUMBER_DOUBLE;
    }
    return 0;
}

static int NumberError(Tcl_Interp *ip, Tcl_Obj *obj, const char *expected, const char *type) {
    Xtl_SetError(ip, "expected %s but got \"%s\"", expected, Tcl_GetString(obj));
    if (ip) Tcl_SetErrorCode(ip, "TCL", "VALUE", type, (const char *)NULL);
    return TCL_ERROR;
}

static int IntegerOverflow(Tcl_Interp *ip) {
    const char *message = "integer value too large to represent";
    Xtl_SetError(ip, "%s", message);
    if (ip) Tcl_SetErrorCode(ip, "ARITH", "IOVERFLOW", message, (const char *)NULL);
    return TCL_ERROR;
}

static Xtl_Obj *NewWide(Tcl_WideInt value) {
    Xtl_Obj *obj = Xtl_ObjPrintf("%lld", value);
    if (obj) {
        obj->wideValue = value;
        obj->hasInt = 1;
        obj->stringInvalid = 1;
    }
    return obj;
}

static Xtl_Obj *NewBig(mp_int *value) {
    Tcl_WideInt small;
    if (FitsWide(value, &small)) {
        Xtl_Obj *obj = NewWide(small);
        if (obj) mp_clear(value);
        return obj;
    }
    int size;
    if (mp_radix_size(value, 10, &size) != MP_OKAY || size < 1) return NULL;
    Xtl_Obj *obj = Xtl_NewStringObj(NULL, size - 1);
    if (!obj) return NULL;
    size_t written;
    if (mp_to_radix(value, obj->bytes, (size_t)size, &written, 10) != MP_OKAY) {
        Xtl_DecrRefCount(obj);
        return NULL;
    }
    obj->length = (int)written - 1;
    obj->stringInvalid = 1;
    obj->bigValue = dt_malloc(sizeof(*value));
    if (!obj->bigValue) {
        Xtl_DecrRefCount(obj);
        return NULL;
    }
    *obj->bigValue = *value;
    *value = (mp_int){0};
    return obj;
}

static Xtl_Obj *NewWideUnsigned(Tcl_WideUInt value) {
    if (value <= LLONG_MAX) return NewWide((Tcl_WideInt)value);
    mp_int big;
    if (mp_init_u64(&big, value) != MP_OKAY) return NULL;
    Xtl_Obj *obj = NewBig(&big);
    mp_clear(&big);
    return obj;
}

Tcl_Obj *Tcl_NewWideIntObj(Tcl_WideInt value) { return Unowned(NewWide(value)); }
Tcl_Obj *Tcl_NewWideUIntObj(Tcl_WideUInt value) { return Unowned(NewWideUnsigned(value)); }
Tcl_Obj *Tcl_NewIntObj(int value) { return Tcl_NewWideIntObj(value); }
Tcl_Obj *Tcl_NewLongObj(long value) { return Tcl_NewWideIntObj(value); }
Tcl_Obj *Tcl_NewBooleanObj(int value) { return Tcl_NewWideIntObj(value != 0); }
static Xtl_Obj *NewDouble(double value) {
    Xtl_Obj *obj = Xtl_NewDoubleObj(value);
    if (obj) obj->stringInvalid = 1;
    return obj;
}

Tcl_Obj *Tcl_NewDoubleObj(double value) { return Unowned(NewDouble(value)); }
Tcl_Obj *Tcl_NewBignumObj(mp_int *value) { return Unowned(NewBig(value)); }

void Tcl_SetWideIntObj(Tcl_Obj *obj, Tcl_WideInt value) { ReplaceValue(obj, NewWide(value)); }
void Tcl_SetIntObj(Tcl_Obj *obj, int value) { Tcl_SetWideIntObj(obj, value); }
void Tcl_SetLongObj(Tcl_Obj *obj, long value) { Tcl_SetWideIntObj(obj, value); }
void Tcl_SetBooleanObj(Tcl_Obj *obj, int value) { Tcl_SetWideIntObj(obj, value != 0); }
void Tcl_SetWideUIntObj(Tcl_Obj *obj, Tcl_WideUInt value) { ReplaceValue(obj, NewWideUnsigned(value)); }
void Tcl_SetDoubleObj(Tcl_Obj *obj, double value) { ReplaceValue(obj, NewDouble(value)); }
void Tcl_SetBignumObj(Tcl_Obj *obj, mp_int *value) { ReplaceValue(obj, NewBig(value)); }

static int IntegerMagnitude(Tcl_Obj *obj, Tcl_WideUInt *magnitude, int *negative) {
    switch (ObjectNumber(obj, 1)) {
    case TCL_NUMBER_INT:
        *negative = obj->wideValue < 0;
        *magnitude = *negative ? -(Tcl_WideUInt)obj->wideValue : (Tcl_WideUInt)obj->wideValue;
        return TCL_NUMBER_INT;
    case TCL_NUMBER_BIG:
        *negative = mp_isneg(obj->bigValue) == MP_YES;
        if (mp_count_bits(obj->bigValue) > 64) return TCL_NUMBER_BIG;
        *magnitude = mp_get_mag_u64(obj->bigValue);
        return TCL_NUMBER_INT;
    default:
        return 0;
    }
}

static int GetBoundedInteger(Tcl_Interp *ip, Tcl_Obj *obj, Tcl_WideUInt negLimit,
                             Tcl_WideUInt posLimit, Tcl_WideUInt *out) {
    Tcl_WideUInt magnitude;
    int negative;
    int type = IntegerMagnitude(obj, &magnitude, &negative);
    if (!type) return NumberError(ip, obj, "integer", "INTEGER");
    if (type == TCL_NUMBER_BIG || magnitude > (negative ? negLimit : posLimit)) {
        return IntegerOverflow(ip);
    }
    *out = negative ? -magnitude : magnitude;
    return TCL_OK;
}

#define DEFINE_INT_GETTER(name, type, neg, pos)                                 \
    int name(Tcl_Interp *ip, Tcl_Obj *obj, type *out) {                          \
        Tcl_WideUInt value;                                                     \
        int rc = GetBoundedInteger(ip, obj, (Tcl_WideUInt)(neg) + 1, pos, &value);\
        if (rc == TCL_OK) *out = (type)value;                                    \
        return rc;                                                              \
    }
DEFINE_INT_GETTER(Tcl_GetIntFromObj, int, INT_MAX, UINT_MAX)
DEFINE_INT_GETTER(Tcl_GetLongFromObj, long, LONG_MAX, ULONG_MAX)
DEFINE_INT_GETTER(Tcl_GetWideIntFromObj, Tcl_WideInt, LLONG_MAX, LLONG_MAX)
DEFINE_INT_GETTER(Tcl_GetSizeIntFromObj, Tcl_Size, PTRDIFF_MAX, PTRDIFF_MAX)
#undef DEFINE_INT_GETTER

int Tcl_GetWideUIntFromObj(Tcl_Interp *ip, Tcl_Obj *obj, Tcl_WideUInt *out) {
    Tcl_WideUInt magnitude;
    int negative;
    int type = IntegerMagnitude(obj, &magnitude, &negative);
    if (!type || negative) return NumberError(ip, obj, "unsigned integer", "INTEGER");
    if (type == TCL_NUMBER_BIG) return IntegerOverflow(ip);
    *out = magnitude;
    return TCL_OK;
}

int Tcl_GetBignumFromObj(Tcl_Interp *ip, Tcl_Obj *obj, mp_int *out) {
    mp_err rc;
    switch (ObjectNumber(obj, 1)) {
    case TCL_NUMBER_INT: rc = mp_init_i64(out, obj->wideValue); break;
    case TCL_NUMBER_BIG: rc = mp_init_copy(out, obj->bigValue); break;
    default: return NumberError(ip, obj, "integer", "INTEGER");
    }
    return rc == MP_OKAY ? TCL_OK : Xtl_SetError(ip, "out of memory");
}

int Tcl_TakeBignumFromObj(Tcl_Interp *ip, Tcl_Obj *obj, mp_int *out) {
    if (!Tcl_IsShared(obj) && ObjectNumber(obj, 1) == TCL_NUMBER_BIG) {
        *out = *obj->bigValue;
        dt_free(obj->bigValue);
        obj->bigValue = NULL;
        return TCL_OK;
    }
    return Tcl_GetBignumFromObj(ip, obj, out);
}

int Tcl_InitBignumFromDouble(Tcl_Interp *ip, double value, mp_int *out) {
    if (!isfinite(value)) return Xtl_SetError(ip, "can't convert non-finite floating-point value to integer");
    if (mp_init(out) != MP_OKAY) return Xtl_SetError(ip, "out of memory");
    if (mp_set_double(out, value) == MP_OKAY) return TCL_OK;
    mp_clear(out);
    return Xtl_SetError(ip, "cannot convert floating-point value to integer");
}

int Tcl_GetNumberFromObj(Tcl_Interp *ip, Tcl_Obj *obj, void **number, int *type) {
    int found = ObjectNumber(obj, 0);
    if (!found) return NumberError(ip, obj, "number", "NUMBER");
    if (number) {
        switch (found) {
        case TCL_NUMBER_INT: *number = &obj->wideValue; break;
        case TCL_NUMBER_BIG: *number = obj->bigValue; break;
        default: *number = &obj->doubleVal; break;
        }
    }
    if (type) *type = found;
    return TCL_OK;
}

int Tcl_GetNumber(Tcl_Interp *ip, const char *bytes, Tcl_Size length, void **number, int *type) {
    static _Thread_local Tcl_Obj *lastNumber;
    Tcl_Obj *obj = NewString(bytes, length);
    if (!obj) return Xtl_SetError(ip, "out of memory");
    int rc = Tcl_GetNumberFromObj(ip, obj, number, type);
    Xtl_DecrRefCount(lastNumber);
    lastNumber = NULL;
    if (rc == TCL_OK && number) lastNumber = obj;
    else Xtl_DecrRefCount(obj);
    return rc;
}

int Tcl_GetDoubleFromObj(Tcl_Interp *ip, Tcl_Obj *obj, double *out) {
    switch (ObjectNumber(obj, 0)) {
    case TCL_NUMBER_INT: *out = (double)obj->wideValue; return TCL_OK;
    case TCL_NUMBER_BIG: *out = mp_get_double(obj->bigValue); return TCL_OK;
    case TCL_NUMBER_DOUBLE: *out = obj->doubleVal; return TCL_OK;
    case TCL_NUMBER_NAN:
        Xtl_SetError(ip, "floating point value is Not a Number");
        if (ip) Tcl_SetErrorCode(ip, "ARITH", "DOMAIN", "floating point value is Not a Number",
                                 (const char *)NULL);
        return TCL_ERROR;
    default: return NumberError(ip, obj, "floating-point number", "DOUBLE");
    }
}

static int ParseBool(const char *s, Tcl_Size length, int *value) {
    static const char *const words[] = {"false", "true", "no", "yes", "off", "on"};
    if (length == 1 && (*s == '0' || *s == '1')) {
        *value = *s - '0';
        return 1;
    }
    if (length <= 0 || length > 5 || (length == 1 && (*s == 'o' || *s == 'O'))) return 0;
    for (size_t j = 0; j < sizeof(words) / sizeof(*words); ++j) {
        Tcl_Size i = 0;
        while (i < length && words[j][i] && tolower((unsigned char)s[i]) == words[j][i]) ++i;
        if (i == length) {
            *value = (int)(j % 2);
            return 1;
        }
    }
    return 0;
}

static void StoreBool(int value, int flags, char *out) {
    if (!out) return;
    int size = flags & (TCL_NULL_OK - 2);
    if (size == (int)sizeof(int)) memcpy(out, &value, sizeof(value));
    else if (size == (int)sizeof(short)) {
        short small = (short)value;
        memcpy(out, &small, sizeof(small));
    } else *out = (char)value;
}

int Tcl_GetBoolFromObj(Tcl_Interp *ip, Tcl_Obj *obj, int flags, char *out) {
    Tcl_Size length;
    const char *s = Tcl_GetStringFromObj(obj, &length);
    int value;
    if (!length && (flags & TCL_NULL_OK)) value = -1;
    else if (!ParseBool(s, length, &value)) {
        switch (ObjectNumber(obj, 0)) {
        case TCL_NUMBER_INT: value = obj->wideValue != 0; break;
        case TCL_NUMBER_BIG: value = 1; break;
        case TCL_NUMBER_DOUBLE: value = obj->doubleVal != 0.0; break;
        case TCL_NUMBER_NAN: {
            double unused;
            return Tcl_GetDoubleFromObj(ip, obj, &unused);
        }
        default:
            return NumberError(ip, obj, flags & TCL_NULL_OK ? "boolean value or \"\"" :
                               "boolean value", "BOOLEAN");
        }
    }
    StoreBool(value, flags, out);
    return TCL_OK;
}

int Tcl_GetBooleanFromObj(Tcl_Interp *ip, Tcl_Obj *obj, int *out) {
    return Tcl_GetBoolFromObj(ip, obj, (int)sizeof(*out), (char *)out);
}

int Tcl_GetBool(Tcl_Interp *ip, const char *src, int flags, char *out) {
    Tcl_Size length = StringLength(src, -1);
    int value;
    if (!length && (flags & TCL_NULL_OK)) value = -1;
    else if (!ParseBool(src, length, &value)) {
        Tcl_Obj *obj = Tcl_NewStringObj(src, length);
        int rc = NumberError(ip, obj, "boolean value", "BOOLEAN");
        Tcl_BounceRefCount(obj);
        return rc;
    }
    StoreBool(value, flags, out);
    return TCL_OK;
}

int Tcl_GetBoolean(Tcl_Interp *ip, const char *src, int *out) {
    return Tcl_GetBool(ip, src, (int)sizeof(*out), (char *)out);
}

int Tcl_GetInt(Tcl_Interp *ip, const char *src, int *out) {
    Tcl_Obj *obj = Tcl_NewStringObj(src, -1);
    int rc = Tcl_GetIntFromObj(ip, obj, out);
    Tcl_BounceRefCount(obj);
    return rc;
}

int Tcl_GetDouble(Tcl_Interp *ip, const char *src, double *out) {
    Tcl_Obj *obj = Tcl_NewStringObj(src, -1);
    int rc = Tcl_GetDoubleFromObj(ip, obj, out);
    Tcl_BounceRefCount(obj);
    return rc;
}

void Tcl_PrintDouble(Tcl_Interp *ip, double value, char *dst) {
    (void)ip;
    Xtl_FormatDouble(dst, TCL_DOUBLE_SPACE, value);
}

int Tcl_GetIntForIndex(Tcl_Interp *ip, Tcl_Obj *obj, Tcl_Size endValue, Tcl_Size *out) {
    Tcl_Size length;
    const char *begin = Tcl_GetStringFromObj(obj, &length);
    const char *end = begin + length;
    const char *split;
    mp_int base, offset;
    if (mp_init_multi(&base, &offset, NULL) != MP_OKAY) return Xtl_SetError(ip, "out of memory");
    int ok;
    if (length >= 3 && !memcmp(begin, "end", 3)) {
        split = begin + 3;
        mp_set_i64(&base, endValue);
        ok = 1;
    } else {
        while (begin < end && ListSpace(*begin)) ++begin;
        if (begin < end) while (end > begin && ListSpace(end[-1])) --end;
        split = begin < end ? begin + 1 : end;
        while (split < end && *split != '+' && *split != '-') ++split;
        ok = ParseInteger(begin, split, &base);
    }
    if (ok && split < end) {
        ok = (*split == '+' || *split == '-') && ParseInteger(split + 1, end, &offset);
        if (ok) ok = (*split == '+' ? mp_add(&base, &offset, &base) :
                       mp_sub(&base, &offset, &base)) == MP_OKAY;
    }
    Tcl_WideInt index;
    if (!FitsWide(&base, &index)) index = mp_isneg(&base) == MP_YES ? LLONG_MIN : LLONG_MAX;
    mp_clear_multi(&base, &offset, NULL);
    if (!ok) {
        Xtl_SetError(ip, "bad index \"%s\": must be integer?[+-]integer? or end?[+-]integer?",
                     Tcl_GetString(obj));
        if (ip) Tcl_SetErrorCode(ip, "TCL", "VALUE", "INDEX", (const char *)NULL);
        return TCL_ERROR;
    }
    if (out) {
        if (index > PTRDIFF_MAX) *out = PTRDIFF_MAX;
        else if (index < PTRDIFF_MIN) *out = PTRDIFF_MIN;
        else if (index < 0 && endValue >= 0) *out = -1;
        else *out = (Tcl_Size)index;
    }
    return TCL_OK;
}

int Tcl_SplitList(Tcl_Interp *ip, const char *list, Tcl_Size *argc, const char ***argv) {
    Tcl_Size length = StringLength(list, -1);
    if (length > INT_MAX) return Xtl_SetError(ip, "list too large");
    int count;
    Tcl_Obj **items;
    if (Xtl_SplitList(ip, list, (int)length, &items, &count) != XTL_OK) return TCL_ERROR;
    size_t size = 0;
    if ((size_t)count + 1 <= (size_t)PTRDIFF_MAX / sizeof(char *)) {
        size = ((size_t)count + 1) * sizeof(char *);
    }
    for (int i = 0; size && i < count; ++i) {
        size_t n = (size_t)items[i]->length + 1;
        if (n > (size_t)PTRDIFF_MAX - size) size = 0;
        else size += n;
    }
    const char **words = size ? Tcl_AttemptAlloc(size) : NULL;
    char *dst = words ? (char *)(words + count + 1) : NULL;
    for (int i = 0; i < count; ++i) {
        if (dst) {
            size_t n = (size_t)items[i]->length + 1;
            words[i] = dst;
            memcpy(dst, items[i]->bytes, n);
            dst += n;
        }
        Xtl_DecrRefCount(items[i]);
    }
    dt_free(items);
    if (!words) return Xtl_SetError(ip, "list too large or out of memory");
    words[count] = NULL;
    *argc = count;
    *argv = words;
    return TCL_OK;
}

Tcl_Size Tcl_ScanCountedElement(const char *src, Tcl_Size length, int *flags) {
    length = StringLength(src, length);
    if (length > (PTRDIFF_MAX - 2) / 2) Tcl_Panic("list element too large");
    if (flags) *flags = ElementQuote(src, length, 0);
    /* A caller can request a different quoting mode after scanning. */
    return length < 2 ? length + 2 : length * 2;
}

Tcl_Size Tcl_ScanElement(const char *src, int *flags) {
    return Tcl_ScanCountedElement(src, -1, flags);
}

Tcl_Size Tcl_ConvertCountedElement(const char *src, Tcl_Size length, char *dst, int flags) {
    length = StringLength(src, length);
    if (length > (PTRDIFF_MAX - 2) / 2) Tcl_Panic("list element too large");
    return WriteElement(src, length, dst, flags);
}

Tcl_Size Tcl_ConvertElement(const char *src, char *dst, int flags) {
    return Tcl_ConvertCountedElement(src, -1, dst, flags);
}

char *Tcl_Merge(Tcl_Size count, const char *const *items) {
    Tcl_Size size = 0;
    for (Tcl_Size i = 0; i < count; ++i) {
        Tcl_Size len = Tcl_ScanElement(items[i], NULL);
        if (len >= PTRDIFF_MAX - size - !!i) Tcl_Panic("list too large");
        size += len + !!i;
    }
    char *merged = Tcl_Alloc((size_t)size + 1);
    char *dst = merged;
    for (Tcl_Size i = 0; i < count; ++i) {
        if (i) *dst++ = ' ';
        dst += Tcl_ConvertElement(items[i], dst, i ? TCL_DONT_QUOTE_HASH : 0);
    }
    *dst = '\0';
    return merged;
}

static void AppendConcat(Tcl_DString *string, const char *bytes, Tcl_Size size) {
    const char *end = bytes + size;
    while (bytes < end && ListSpace(*bytes)) ++bytes;
    const char *last = end;
    while (last > bytes && ListSpace(last[-1])) --last;
    if (last == bytes) return;
    if (last < end && last[-1] == '\\') ++last;
    if (Tcl_DStringLength(string)) Tcl_DStringAppend(string, " ", 1);
    Tcl_DStringAppend(string, bytes, last - bytes);
}

const char *Tcl_Concat(Tcl_Size count, const char *const *items) {
    Tcl_DString string;
    Tcl_DStringInit(&string);
    for (Tcl_Size i = 0; i < count; ++i) {
        AppendConcat(&string, items[i], StringLength(items[i], -1));
    }
    size_t size = (size_t)Tcl_DStringLength(&string) + 1;
    char *joined = Tcl_Alloc(size);
    memcpy(joined, Tcl_DStringValue(&string), size);
    Tcl_DStringFree(&string);
    return joined;
}

Tcl_Obj *Tcl_ConcatObj(Tcl_Size count, Tcl_Obj *const *items) {
    Tcl_DString string;
    Tcl_DStringInit(&string);
    for (Tcl_Size i = 0; i < count; ++i) {
        Tcl_Size size;
        const char *bytes = Tcl_GetStringFromObj(items[i], &size);
        AppendConcat(&string, bytes, size);
    }
    return Tcl_DStringToObj(&string);
}

static void StoreIndex(Tcl_Size index, int flags, void *out) {
    if (!out) return;
    switch ((flags & 30) >> 1) {
    case 1: { uint8_t n = (uint8_t)index; memcpy(out, &n, sizeof(n)); break; }
    case 2: { uint16_t n = (uint16_t)index; memcpy(out, &n, sizeof(n)); break; }
    case 4: { uint32_t n = (uint32_t)index; memcpy(out, &n, sizeof(n)); break; }
    case 8: { int64_t n = (int64_t)index; memcpy(out, &n, sizeof(n)); break; }
    default: { int n = (int)index; memcpy(out, &n, sizeof(n)); break; }
    }
}

int Tcl_GetIndexFromObjStruct(Tcl_Interp *ip, Tcl_Obj *obj, const void *table,
                              Tcl_Size stride, const char *msg, int flags, void *out) {
    if (stride < (Tcl_Size)sizeof(char *)) return Xtl_SetError(ip, "invalid keyword table stride");
    Tcl_Size length;
    const char *key = Tcl_GetStringFromObj(obj, &length);
    if (!length && (flags & TCL_NULL_OK)) {
        StoreIndex(-1, flags, out);
        return TCL_OK;
    }
    const char *p = table;
    const char *entry;
    Tcl_Size found = -1, count = 0;
    int ambiguous = 0;
    for (;; ++count, p += stride) {
        memcpy(&entry, p, sizeof(entry));
        if (!entry) break;
        if (!strncmp(entry, key, (size_t)length)) {
            if (strlen(entry) == (size_t)length) {
                StoreIndex(count, flags, out);
                return TCL_OK;
            }
            if (length && !(flags & TCL_EXACT)) {
                ambiguous |= found >= 0;
                found = count;
            }
        }
    }
    if (found >= 0 && !ambiguous) {
        StoreIndex(found, flags, out);
        return TCL_OK;
    }
    if (ip) {
        Tcl_Obj *error = Tcl_ObjPrintf("%s %s \"%s\"", ambiguous ? "ambiguous" : "bad",
                                       msg ? msg : "option", key);
        if (count) Tcl_AppendToObj(error, ": must be ", -1);
        p = table;
        for (Tcl_Size i = 0; i < count; ++i, p += stride) {
            memcpy(&entry, p, sizeof(entry));
            if (i) Tcl_AppendToObj(error, i == count - 1 ? (i == 1 ? " or " : ", or ") : ", ", -1);
            Tcl_AppendToObj(error, entry, -1);
        }
        Xtl_SetError(ip, "%s", Tcl_GetString(error));
        Tcl_BounceRefCount(error);
        Tcl_SetErrorCode(ip, "TCL", "LOOKUP", "INDEX", msg ? msg : "option", (const char *)NULL);
    }
    return TCL_ERROR;
}

int Tcl_GetIndexFromObj(Tcl_Interp *ip, Tcl_Obj *obj, const char *const *table,
                        const char *msg, int flags, int *out) {
    return Tcl_GetIndexFromObjStruct(ip, obj, table, sizeof(*table), msg, flags, out);
}

static int ConvertInt(Tcl_Interp *ip, Tcl_Obj *obj) {
    mp_int value;
    int rc = Tcl_GetBignumFromObj(ip, obj, &value);
    if (rc == TCL_OK) mp_clear(&value);
    return rc;
}

static int ConvertDouble(Tcl_Interp *ip, Tcl_Obj *obj) {
    double value;
    return Tcl_GetDoubleFromObj(ip, obj, &value);
}

static int ConvertBoolean(Tcl_Interp *ip, Tcl_Obj *obj) {
    return Tcl_GetBooleanFromObj(ip, obj, NULL);
}

static int ConvertDict(Tcl_Interp *ip, Tcl_Obj *obj) {
    Tcl_Size length;
    return Tcl_DictObjSize(ip, obj, &length);
}

static int ConvertBytes(Tcl_Interp *ip, Tcl_Obj *obj) {
    return Tcl_GetBytesFromObj(ip, obj, NULL) ? TCL_OK : TCL_ERROR;
}

static int ConvertString(Tcl_Interp *ip, Tcl_Obj *obj) {
    return Tcl_GetUnicode(obj) ? TCL_OK : Xtl_SetError(ip, "cannot convert to string");
}

static const Tcl_ObjType builtinTypes[] = {
    {.name = "int", .setFromAnyProc = ConvertInt},
    {.name = "bignum", .setFromAnyProc = ConvertInt},
    {.name = "double", .setFromAnyProc = ConvertDouble},
    {.name = "boolean", .setFromAnyProc = ConvertBoolean},
    {.name = "list", .setFromAnyProc = EnsureList},
    {.name = "dict", .setFromAnyProc = ConvertDict},
    {.name = "bytearray", .setFromAnyProc = ConvertBytes},
    {.name = "string", .setFromAnyProc = ConvertString},
};

struct TypeRegistration {
    const Tcl_ObjType *type;
    struct TypeRegistration *next;
};

static atomic_flag typeLock = ATOMIC_FLAG_INIT;
static struct TypeRegistration *registeredTypes;

static void LockTypes(void) {
    while (atomic_flag_test_and_set_explicit(&typeLock, memory_order_acquire)) {}
}

static void UnlockTypes(void) {
    atomic_flag_clear_explicit(&typeLock, memory_order_release);
}

void Tcl_RegisterObjType(const Tcl_ObjType *type) {
    LockTypes();
    for (struct TypeRegistration *reg = registeredTypes; reg; reg = reg->next) {
        if (!strcmp(reg->type->name, type->name)) {
            reg->type = type;
            UnlockTypes();
            return;
        }
    }
    struct TypeRegistration *reg = Tcl_AttemptAlloc(sizeof(*reg));
    if (!reg) {
        UnlockTypes();
        Tcl_Panic("unable to register object type");
    }
    *reg = (struct TypeRegistration){type, registeredTypes};
    registeredTypes = reg;
    UnlockTypes();
}

const Tcl_ObjType *Tcl_GetObjType(const char *name) {
    LockTypes();
    for (const struct TypeRegistration *reg = registeredTypes; reg; reg = reg->next) {
        if (!strcmp(reg->type->name, name)) {
            const Tcl_ObjType *type = reg->type;
            UnlockTypes();
            return type;
        }
    }
    UnlockTypes();
    for (size_t i = 0; i < sizeof(builtinTypes) / sizeof(*builtinTypes); ++i) {
        if (!strcmp(builtinTypes[i].name, name)) return &builtinTypes[i];
    }
    return NULL;
}

int Tcl_AppendAllObjTypes(Tcl_Interp *ip, Tcl_Obj *obj) {
    Tcl_DString names;
    Tcl_DStringInit(&names);
    LockTypes();
    for (size_t i = 0; i < sizeof(builtinTypes) / sizeof(*builtinTypes); ++i) {
        const char *name = builtinTypes[i].name;
        const struct TypeRegistration *reg = registeredTypes;
        while (reg && strcmp(reg->type->name, name)) reg = reg->next;
        if (!reg) Tcl_DStringAppendElement(&names, name);
    }
    for (const struct TypeRegistration *reg = registeredTypes; reg; reg = reg->next) {
        Tcl_DStringAppendElement(&names, reg->type->name);
    }
    UnlockTypes();
    Tcl_Obj *types = Tcl_DStringToObj(&names);
    Tcl_IncrRefCount(types);
    int rc = Tcl_ListObjAppendList(ip, obj, types);
    Tcl_DecrRefCount(types);
    return rc;
}

int Tcl_ConvertToType(Tcl_Interp *ip, Tcl_Obj *obj, const Tcl_ObjType *type) {
    if (Tcl_FetchInternalRep(obj, type)) return TCL_OK;
    if (!type || !type->setFromAnyProc) {
        return Xtl_SetError(ip, "cannot convert to object type \"%s\"", type ? type->name : "");
    }
    return type->setFromAnyProc(ip, obj);
}

static unsigned FoldChar(unsigned c, int nocase) {
    if (!nocase) return c;
    if (c < 0x80) return (unsigned)tolower((unsigned char)c);
#ifndef _WIN32
    static _Thread_local locale_t utfLocale;
    if (!utfLocale) utfLocale = newlocale(LC_CTYPE_MASK, "C.UTF-8", (locale_t)0);
    if (utfLocale) return (unsigned)towlower_l((wint_t)c, utfLocale);
#endif
    return (unsigned)towlower((wint_t)c);
}

static unsigned ReadMatchChar(const char **s, const char *end, int nocase) {
    unsigned c;
    *s += DecodeUtf(*s, (size_t)(end - *s), &c);
    return FoldChar(c, nocase);
}

static int MatchBracket(const char **pat, const char *end, unsigned c, int nocase) {
    while (*pat < end && **pat != ']') {
        unsigned start = ReadMatchChar(pat, end, nocase);
        unsigned finish = start;
        if (*pat < end && **pat == '-') {
            if (++*pat == end) return 0;
            finish = ReadMatchChar(pat, end, nocase);
        }
        if ((start <= c && c <= finish) || (finish <= c && c <= start)) {
            while (*pat < end && **pat != ']') ++*pat;
            if (*pat < end) ++*pat;
            return 1;
        }
    }
    return 0;
}

int Tcl_StringCaseMatch(const char *s, const char *pat, int flags) {
    const char *end = s + strlen(s);
    const char *patEnd = pat + strlen(pat);
    const char *starPat = NULL, *starString = NULL;
    int nocase = flags & TCL_MATCH_NOCASE;
    while (s < end || pat < patEnd) {
        if (pat < patEnd && *pat == '*') {
            starPat = ++pat;
            starString = s;
            continue;
        }
        if (s < end && pat < patEnd) {
            unsigned c = ReadMatchChar(&s, end, nocase);
            if (*pat == '?') {
                ++pat;
                continue;
            }
            if (*pat == '[') {
                ++pat;
                if (MatchBracket(&pat, patEnd, c, nocase)) continue;
            } else {
                if (*pat == '\\') ++pat;
                if (pat < patEnd && ReadMatchChar(&pat, patEnd, nocase) == c) continue;
            }
        }
        if (!starPat || starString == end) return 0;
        ReadMatchChar(&starString, end, 0);
        s = starString;
        pat = starPat;
    }
    return 1;
}

int Tcl_StringMatch(const char *s, const char *pattern) {
    return Tcl_StringCaseMatch(s, pattern, 0);
}

Tcl_Size Tcl_UniCharToUtf(int code, char *bytes) {
    return EncodeUtf((unsigned)code, bytes);
}

Tcl_Size Tcl_UtfToUniChar(const char *bytes, int *code) {
    size_t available = 1;
    size_t expected = (size_t)UtfWidth((unsigned char)bytes[0]);
    while (available < expected && bytes[available]) ++available;
    unsigned value;
    int size = DecodeUtf(bytes, available, &value);
    *code = (int)value;
    return size;
}

Tcl_Size Tcl_NumUtfChars(const char *bytes, Tcl_Size length) {
    length = StringLength(bytes, length);
    Tcl_Size chars = 0;
    for (Tcl_Size i = 0; i < length; ++chars) {
        unsigned value;
        i += DecodeUtf(bytes + i, (size_t)(length - i), &value);
    }
    return chars;
}

Tcl_Size Tcl_UniCharLen(const Tcl_UniChar *unicode) {
    const Tcl_UniChar *end = unicode;
    while (*end) ++end;
    return end - unicode;
}

char *Tcl_UniCharToUtfDString(const Tcl_UniChar *unicode, Tcl_Size length, Tcl_DString *string) {
    if (!unicode) return NULL;
    if (length < 0) length = Tcl_UniCharLen(unicode);
    Tcl_Size oldLength = Tcl_DStringLength(string);
    for (Tcl_Size i = 0; i < length; ++i) {
        char bytes[4];
        int n = EncodeUtf((unsigned)unicode[i], bytes);
        Tcl_DStringAppend(string, bytes, n);
    }
    return Tcl_DStringValue(string) + oldLength;
}

Tcl_UniChar *Tcl_UtfToUniCharDString(const char *bytes, Tcl_Size length, Tcl_DString *string) {
    if (!bytes) return NULL;
    length = StringLength(bytes, length);
    Tcl_Size chars = Tcl_NumUtfChars(bytes, length);
    Tcl_Size oldLength = Tcl_DStringLength(string);
    if (chars >= (PTRDIFF_MAX - oldLength) / (Tcl_Size)sizeof(Tcl_UniChar)) {
        Tcl_Panic("Unicode string too large");
    }
    Tcl_Size size = chars * (Tcl_Size)sizeof(Tcl_UniChar);
    Tcl_DStringSetLength(string, oldLength + size + (Tcl_Size)sizeof(Tcl_UniChar));
    char *out = Tcl_DStringValue(string) + oldLength;
    for (Tcl_Size i = 0; i < length; out += sizeof(Tcl_UniChar)) {
        unsigned value;
        i += DecodeUtf(bytes + i, (size_t)(length - i), &value);
        Tcl_UniChar code = (Tcl_UniChar)value;
        memcpy(out, &code, sizeof(code));
    }
    memset(out, 0, sizeof(Tcl_UniChar));
    Tcl_DStringSetLength(string, oldLength + size);
    return (Tcl_UniChar *)(Tcl_DStringValue(string) + oldLength);
}

static int UtfCompare(const char *left, const char *right, size_t count, int nocase) {
    while (count--) {
        int a, b;
        left += Tcl_UtfToUniChar(left, &a);
        right += Tcl_UtfToUniChar(right, &b);
        int order = (int)FoldChar((unsigned)a, nocase) - (int)FoldChar((unsigned)b, nocase);
        if (order) return order;
    }
    return 0;
}

int Tcl_UtfNcmp(const char *left, const char *right, size_t count) {
    return UtfCompare(left, right, count, 0);
}

int Tcl_UtfNcasecmp(const char *left, const char *right, size_t count) {
    return UtfCompare(left, right, count, 1);
}

int Tcl_UtfCharComplete(const char *bytes, Tcl_Size length) {
    return length > 0 && length >= UtfWidth((unsigned char)bytes[0]);
}

const char *Tcl_UtfNext(const char *bytes) {
    int code;
    return bytes + Tcl_UtfToUniChar(bytes, &code);
}

const char *Tcl_UtfPrev(const char *bytes, const char *start) {
    if (bytes <= start) return start;
    const char *lead = bytes - 1;
    while (lead > start && bytes - lead < 4 && ((unsigned char)*lead & 0xc0) == 0x80) --lead;
    unsigned code;
    return DecodeUtf(lead, (size_t)(bytes - lead), &code) == bytes - lead ? lead : bytes - 1;
}

const char *Tcl_UtfFindFirst(const char *bytes, int code) {
    for (;;) {
        int value;
        Tcl_Size n = Tcl_UtfToUniChar(bytes, &value);
        if (value == code) return bytes;
        if (!*bytes) return NULL;
        bytes += n;
    }
}

const char *Tcl_UtfFindLast(const char *bytes, int code) {
    const char *last = NULL;
    for (;;) {
        int value;
        Tcl_Size n = Tcl_UtfToUniChar(bytes, &value);
        if (value == code) last = bytes;
        if (!*bytes) return last;
        bytes += n;
    }
}

const char *Tcl_UtfAtIndex(const char *bytes, Tcl_Size index) {
    while (index-- > 0) bytes = Tcl_UtfNext(bytes);
    return bytes;
}

int Tcl_UniCharAtIndex(const char *bytes, Tcl_Size index) {
    if (index < 0) return -1;
    int code;
    Tcl_UtfToUniChar(Tcl_UtfAtIndex(bytes, index), &code);
    return code;
}

Tcl_Size Tcl_UtfBackslash(const char *bytes, int *read, char *out) {
    size_t length = strlen(bytes);
    if (length > INT_MAX) length = INT_MAX;
    int used = 0;
    char local[4];
    int written = length ? ListEscape(bytes, (int)length, &used, out ? out : local) : 0;
    if (read) *read = used;
    return written;
}

/* ---------- Tcl index parsing ---------- */

int Xtl_ParseTclIndex(const char *s, int len, int strLen, int *out, int *ok) {
    *ok = 0;
    if (!s) return XTL_ERROR;
    if (len < 0) len = (int)strlen(s);
    if (len == 0) { *out = strLen; *ok = 1; return XTL_OK; }
    int base = 0;
    if (strncmp(s, "end", (size_t)(len > 3 ? 3 : len)) == 0) {
        base = strLen - 1;
        if (len > 3 && s[3] != '-' && s[3] != '+') return XTL_ERROR;
        if (len == 3) { *out = base; *ok = 1; return XTL_OK; }
        int sign = (s[3] == '+') ? 1 : -1;
        char *e = NULL;
        long off = strtol(s + 4, &e, 10);
        if (e == s + 4 || (e && *e != '\0')) return XTL_ERROR;
        *out = base + (int)(sign * off);
        *ok = 1;
        return XTL_OK;
    }
    char tmp[64];
    if (len >= (int)sizeof(tmp)) return XTL_ERROR;
    memcpy(tmp, s, (size_t)len);
    tmp[len] = '\0';
    char *e = NULL;
    long v = strtol(tmp, &e, 10);
    if (e == tmp || (e && *e != '\0')) return XTL_ERROR;
    if (v < 0) v += strLen;
    *out = (int)v;
    *ok = 1;
    return XTL_OK;
}

/* ---------- glob matching ---------- */

int Xtl_GlobMatch(const char *pat, const char *str, int nocase) {
    const char *p = pat;
    const char *s = str;
    while (*p) {
        if (*p == '*') {
            p++;
            if (!*p) return 1;
            while (1) {
                if (Xtl_GlobMatch(p, s, nocase)) return 1;
                if (!*s) return 0;
                s++;
            }
        } else if (*p == '?') {
            if (!*s) return 0;
            p++;
            s++;
        } else if (*p == '[' && p[1]) {
            p++;
            int neg = 0;
            if (*p == '!' || *p == '^') { neg = 1; p++; }
            int matched = 0;
            int first = 1;
            while (*p && (first || *p != ']')) {
                first = 0;
                char c1 = *p;
                if (c1 == '\\' && p[1]) { p++; c1 = *p; }
                char c2 = c1;
                if (p[1] == '-' && p[2] && p[2] != ']') {
                    p += 2;
                    c2 = *p;
                    if (c2 == '\\' && p[1]) { p++; c2 = *p; }
                }
                char sc = *s;
                char lc1 = nocase ? (char)tolower((unsigned char)c1) : c1;
                char lc2 = nocase ? (char)tolower((unsigned char)c2) : c2;
                char lsc = nocase ? (char)tolower((unsigned char)sc) : sc;
                if (c1 == c2) { if (sc == c1) matched = 1; }
                else { if (lsc >= lc1 && lsc <= lc2) matched = 1; }
                if (!*p) break;
                p++;
            }
            if (*p) p++;
            if (matched == neg) return 0;
            if (!*s) return 0;
            s++;
        } else if (*p == '\\') {
            if (!*s) return 0;
            p++;
            if (!*p) return 0;
            char pc = *p++, sc = *s;
            if (pc != sc && (!nocase || tolower((unsigned char)pc) != tolower((unsigned char)sc))) return 0;
            s++;
        } else {
            if (!*s) return 0;
            char pc = *p++, sc = *s;
            if (pc != sc && (!nocase || tolower((unsigned char)pc) != tolower((unsigned char)sc))) return 0;
            s++;
        }
    }
    return *s == '\0';
}
