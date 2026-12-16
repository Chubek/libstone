#if !defined(_WIN32) && !defined(_XOPEN_SOURCE)
#define _XOPEN_SOURCE 700
#endif
#include "internal.h"

#include <ctype.h>
#include <limits.h>
#include <locale.h>
#include <string.h>
#include <wctype.h>

int Xtl_CommandIndex(Xtl_Interp *ip, Xtl_Obj *obj, int end, int *index);
int Xtl_CommandVar(Xtl_Interp *ip, const char *name, Xtl_Obj **value, int write, int flags);

typedef struct {
    char *bytes;
    int length, capacity;
} StringBuffer;

static int buffer_append(StringBuffer *buffer, const char *bytes, int length)
{
    if (length > INT_MAX - buffer->length - 1) return XTL_ERROR;
    int needed = buffer->length + length + 1;
    if (needed > buffer->capacity) {
        int capacity = needed < 32 ? 32 : needed;
        if (buffer->capacity <= INT_MAX / 2 && capacity < buffer->capacity * 2)
            capacity = buffer->capacity * 2;
        char *grown = dt_realloc(buffer->bytes, (size_t)capacity);
        if (!grown) return XTL_ERROR;
        buffer->bytes = grown;
        buffer->capacity = capacity;
    }
    if (length) memcpy(buffer->bytes + buffer->length, bytes, (size_t)length);
    buffer->length += length;
    return XTL_OK;
}

static int result_obj(Xtl_Interp *ip, Xtl_Obj *obj)
{
    if (!obj) return XTL_ERROR;
    Xtl_SetObjResult(ip, obj);
    Xtl_DecrRefCount(obj);
    return XTL_OK;
}

static int buffer_result(Xtl_Interp *ip, StringBuffer *buffer, int rc)
{
    if (rc == XTL_OK)
        rc = result_obj(ip, Xtl_NewStringObj(buffer->bytes ? buffer->bytes : "", buffer->length));
    dt_free(buffer->bytes);
    return rc;
}

/* Preserve unrecognized bytes as distinct single-byte characters; command
 * arguments can also come from the C API and need not be well-formed UTF-8. */
static unsigned utf_next(const char **at, const char *end)
{
    const unsigned char *p = (const unsigned char *)*at;
    unsigned first = *p;
    int length = first < 0x80 ? 1 : first >= 0xc2 && first <= 0xdf ? 2
               : first >= 0xe0 && first <= 0xef ? 3 : first >= 0xf0 && first <= 0xf4 ? 4 : 0;
    unsigned value = first;
    (*at)++;
    if (first == 0xc0 && end - *at > 0 && p[1] == 0x80) {
        (*at)++;
        return 0;
    }
    if (length <= 1 || end - *at < length - 1)
        return length == 1 ? first : 0x110000 + first;
    value &= 0x7f >> length;
    for (int i = 1; i < length; i++) {
        if ((p[i] & 0xc0) != 0x80) return 0x110000 + first;
        value = (value << 6) | (p[i] & 0x3f);
    }
    if ((length == 3 && value < 0x800) || (length == 4 && value < 0x10000) || value > 0x10ffff)
        return 0x110000 + first;
    *at += length - 1;
    return value;
}

static const char *utf_at(Xtl_Obj *obj, int index)
{
    const char *at = obj->bytes, *end = at + obj->length;
    while (at < end && index-- > 0) utf_next(&at, end);
    return at;
}

static int utf_length(Xtl_Obj *obj)
{
    int count = 0;
    const char *at = obj->bytes, *end = at + obj->length;
    while (at < end) {
        utf_next(&at, end);
        count++;
    }
    return count;
}

static int utf_append(StringBuffer *buffer, unsigned value)
{
    char bytes[4];
    if (value >= 0x110000) {
        bytes[0] = (char)(value - 0x110000);
        return buffer_append(buffer, bytes, 1);
    }
    if (value < 0x80) {
        bytes[0] = (char)value;
        return buffer_append(buffer, bytes, 1);
    }
    int length = value < 0x800 ? 2 : value < 0x10000 ? 3 : 4;
    for (int i = length - 1; i > 0; i--) {
        bytes[i] = (char)(0x80 | (value & 0x3f));
        value >>= 6;
    }
    static const unsigned lead[] = {0, 0, 0xc0, 0xe0, 0xf0};
    bytes[0] = (char)(lead[length] | value);
    return buffer_append(buffer, bytes, length);
}

/* Use a per-operation locale so case handling is independent of the host
 * application's global locale. */
#ifndef _WIN32
typedef locale_t UnicodeLocale;
static UnicodeLocale unicode_locale(void)
{
    locale_t locale = newlocale(LC_CTYPE_MASK, "C.UTF-8", (locale_t)0);
    if (!locale) locale = newlocale(LC_CTYPE_MASK, "en_US.UTF-8", (locale_t)0);
    return locale;
}
static void release_locale(UnicodeLocale locale) { if (locale) freelocale(locale); }
#define UNICODE_CALL(fn, ch, locale) ((locale) ? fn##_l((ch), (locale)) : fn(ch))
#else
typedef int UnicodeLocale;
static UnicodeLocale unicode_locale(void) { return 0; }
static void release_locale(UnicodeLocale locale) { (void)locale; }
#define UNICODE_CALL(fn, ch, locale) ((void)(locale), fn(ch))
#endif

static unsigned fold(unsigned ch, UnicodeLocale locale)
{
    return ch <= 0x10ffff ? UNICODE_CALL(towlower, ch, locale) : ch;
}

int Xtl_CompareStrings(Xtl_Obj *a, Xtl_Obj *b, int nocase, Tcl_Size limit)
{
    const char *p = Xtl_GetString(a), *q = Xtl_GetString(b);
    const char *pe = p + a->length, *qe = q + b->length;
    UnicodeLocale locale = nocase ? unicode_locale() : 0;
    int result = 0;
    while (p < pe && q < qe && limit != 0) {
        unsigned av = utf_next(&p, pe), bv = utf_next(&q, qe);
        if (nocase) {
            av = fold(av, locale);
            bv = fold(bv, locale);
        }
        if (av != bv) {
            result = av < bv ? -1 : 1;
            break;
        }
        if (limit > 0) limit--;
    }
    if (!result && limit != 0) result = (p < pe) - (q < qe);
    release_locale(locale);
    return result;
}

static int match_atom(const char **at, const char *end, unsigned value,
                      int nocase, UnicodeLocale locale)
{
    unsigned ch = utf_next(at, end);
    if (nocase) value = fold(value, locale);
    if (ch == '?') return 1;
    if (ch == '[') {
        int match = 0;
        while (*at < end && **at != ']') {
            unsigned first = utf_next(at, end), last = first;
            if (*at < end && **at == '-') {
                (*at)++;
                if (*at == end) return 0;
                last = utf_next(at, end);
            }
            if (nocase) {
                first = fold(first, locale);
                last = fold(last, locale);
            }
            if ((first <= value && value <= last) || (last <= value && value <= first))
                match = 1;
            if (match) {
                while (*at < end && **at != ']') utf_next(at, end);
                break;
            }
        }
        if (*at < end) (*at)++;
        return match;
    }
    if (ch == '\\') {
        if (*at == end) return 0;
        ch = utf_next(at, end);
    }
    return (nocase ? fold(ch, locale) : ch) == value;
}

int Xtl_MatchStrings(Xtl_Obj *pattern, Xtl_Obj *string, int nocase)
{
    const char *p = Xtl_GetString(pattern), *pe = p + pattern->length;
    const char *s = Xtl_GetString(string), *se = s + string->length;
    const char *star = NULL, *retry = NULL;
    UnicodeLocale locale = nocase ? unicode_locale() : 0;
    while (s < se) {
        if (p < pe && *p == '*') {
            while (p < pe && *p == '*') p++;
            star = p;
            retry = s;
        } else if (p < pe && match_atom(&p, pe, utf_next(&s, se), nocase, locale)) {
            continue;
        } else if (star && retry < se) {
            utf_next(&retry, se);
            s = retry;
            p = star;
        } else {
            release_locale(locale);
            return 0;
        }
    }
    while (p < pe && *p == '*') p++;
    release_locale(locale);
    return p == pe;
}

static int string_compare(Xtl_Interp *ip, int objc, Xtl_Obj *const *objv, int equal)
{
    const char *usage = equal ? "string equal ?-nocase? ?-length int? string1 string2"
                              : "string compare ?-nocase? ?-length int? string1 string2";
    if (objc < 4) return Xtl_WrongArgs(ip, usage);
    int nocase = 0;
    Tcl_Size length = -1;
    for (int i = 2; i < objc - 2; i++) {
        const char *opt = objv[i]->bytes;
        if (objv[i]->length > 1 && !strncmp("-nocase", opt, (size_t)objv[i]->length)) nocase = 1;
        else if (objv[i]->length > 1 && !strncmp("-length", opt, (size_t)objv[i]->length)) {
            if (i + 1 >= objc - 2) return Xtl_WrongArgs(ip, usage);
            if (Tcl_GetSizeIntFromObj(ip, objv[++i], &length) != XTL_OK) return XTL_ERROR;
        } else return Xtl_SetError(ip, "bad option \"%s\": must be -nocase or -length", opt);
    }
    int cmp = Xtl_CompareStrings(objv[objc - 2], objv[objc - 1], nocase, length);
    return result_obj(ip, Xtl_NewIntObj(equal ? cmp == 0 : cmp));
}

static int string_find(Xtl_Interp *ip, int objc, Xtl_Obj *const *objv, int last)
{
    if (objc != 4 && objc != 5)
        return Xtl_WrongArgs(ip, last ? "string last needleString haystackString ?lastIndex?"
                                     : "string first needleString haystackString ?startIndex?");
    Xtl_Obj *needle = objv[2], *haystack = objv[3];
    int length = utf_length(haystack), bound = last ? length - 1 : 0, found = -1;
    if (objc == 5 && Xtl_CommandIndex(ip, objv[4], length - 1, &bound) != XTL_OK) return XTL_ERROR;
    if (needle->length && needle->length <= haystack->length) {
        const char *p = haystack->bytes, *end = p + haystack->length;
        int needleLength = utf_length(needle);
        for (int i = 0; end - p >= needle->length; i++) {
            if (last && (i > bound || needleLength - 1 > bound - i)) break;
            if ((last || i >= bound) && !memcmp(p, needle->bytes, (size_t)needle->length)) {
                found = i;
                if (!last) break;
            }
            utf_next(&p, end);
        }
    }
    return result_obj(ip, Xtl_NewIntObj(found));
}

static int utf_contains(Xtl_Obj *set, unsigned ch)
{
    const char *p = set->bytes, *end = p + set->length;
    while (p < end) {
        if (utf_next(&p, end) == ch) return 1;
    }
    return 0;
}

static int unicode_space(unsigned ch, UnicodeLocale locale)
{
    return ch == 0x85 || ch == 0xa0 || ch == 0x180e || ch == 0x2007 || ch == 0x200b ||
           ch == 0x202f || ch == 0x2060 || ch == 0xfeff || UNICODE_CALL(iswspace, ch, locale);
}

enum StringOp {
    CAT, COMPARE, EQUAL, FIRST, INDEX, INSERT, IS, LAST, LENGTH, MAP,
    MATCH, RANGE, REPEAT, REPLACE, REVERSE, TOLOWER, TOTITLE, TOUPPER, TRIM,
    TRIMLEFT, TRIMRIGHT, WORDEND, WORDSTART
};

static int string_trim(Xtl_Interp *ip, Xtl_Obj *string, Xtl_Obj *set, enum StringOp op)
{
    const char *start = string->bytes, *end = start + string->length;
    const char *at = start, *first = NULL, *last = start;
    UnicodeLocale locale = set ? 0 : unicode_locale();
    while (at < end) {
        const char *before = at;
        unsigned ch = utf_next(&at, end);
        if (!(set ? utf_contains(set, ch) : ch == 0 || unicode_space(ch, locale))) {
            if (!first) first = before;
            last = at;
            if (op == TRIMLEFT) break;
        }
    }
    if (op != TRIMRIGHT) start = first ? first : end;
    if (op != TRIMLEFT) end = first ? last : start;
    release_locale(locale);
    return result_obj(ip, Xtl_NewStringObj(start, (int)(end - start)));
}

static int string_case(Xtl_Interp *ip, int objc, Xtl_Obj *const *objv, enum StringOp op)
{
    Xtl_Obj *string = objv[2];
    int length = utf_length(string), first = 0, last = length - 1;
    if (objc > 3) {
        if (Xtl_CommandIndex(ip, objv[3], length - 1, &first) != XTL_OK) return XTL_ERROR;
        last = first;
    }
    if (objc > 4 && Xtl_CommandIndex(ip, objv[4], length - 1, &last) != XTL_OK) return XTL_ERROR;
    if (first < 0) first = 0;
    const char *p = utf_at(string, first), *end = string->bytes + string->length;
    StringBuffer buffer = {0};
    int rc = buffer_append(&buffer, string->bytes, (int)(p - string->bytes));
    UnicodeLocale locale = unicode_locale();
    for (int i = first; p < end && i <= last && rc == XTL_OK; i++) {
        const char *before = p;
        unsigned ch = utf_next(&p, end), converted = ch;
        if (ch <= 0x10ffff) {
            if (op == TOUPPER || (op == TOTITLE && i == first)) {
                converted = UNICODE_CALL(towupper, ch, locale);
                if (op == TOTITLE && converted >= 0x1c4 && converted <= 0x1f1) {
                    if (converted == 0x1c4 || converted == 0x1c7 || converted == 0x1ca || converted == 0x1f1)
                        converted++;
                }
            } else converted = fold(ch, locale);
        }
        rc = converted == ch ? buffer_append(&buffer, before, (int)(p - before))
                             : utf_append(&buffer, converted);
    }
    release_locale(locale);
    if (rc == XTL_OK) rc = buffer_append(&buffer, p, (int)(end - p));
    return buffer_result(ip, &buffer, rc);
}

static int string_map(Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    if (objc != 4 && objc != 5) return Xtl_WrongArgs(ip, "string map ?-nocase? mapping string");
    int nocase = objc == 5;
    if (nocase && (objv[2]->length <= 1 ||
                   strncmp("-nocase", objv[2]->bytes, (size_t)objv[2]->length)))
        return Xtl_SetError(ip, "bad option \"%s\": must be -nocase", objv[2]->bytes);
    Xtl_Obj *mapping = objv[objc - 2], *input = objv[objc - 1];
    Xtl_Obj **items;
    int count;
    if (Xtl_SplitList(ip, mapping->bytes, mapping->length, &items, &count) != XTL_OK) return XTL_ERROR;
    StringBuffer buffer = {0};
    int rc = count % 2 ? Xtl_SetError(ip, "char map list unbalanced") : XTL_OK;
    UnicodeLocale locale = nocase ? unicode_locale() : 0;
    const char *p = input->bytes, *end = p + input->length;
    while (p < end && rc == XTL_OK) {
        const char *next = p;
        Xtl_Obj *replacement = NULL;
        for (int i = 0; i < count; i += 2) {
            const char *key = items[i]->bytes, *keyEnd = key + items[i]->length;
            if (key == keyEnd) continue;
            next = p;
            while (key < keyEnd && next < end) {
                unsigned a = utf_next(&key, keyEnd), b = utf_next(&next, end);
                if ((nocase ? fold(a, locale) != fold(b, locale) : a != b)) {
                    next = p;
                    break;
                }
            }
            if (key == keyEnd && next > p) {
                replacement = items[i + 1];
                break;
            }
        }
        if (replacement) rc = buffer_append(&buffer, replacement->bytes, replacement->length);
        else {
            next = p;
            utf_next(&next, end);
            rc = buffer_append(&buffer, p, (int)(next - p));
        }
        p = next;
    }
    release_locale(locale);
    for (int i = 0; i < count; i++) Xtl_DecrRefCount(items[i]);
    dt_free(items);
    return buffer_result(ip, &buffer, rc);
}

enum CharacterClass {
    ALNUM, ALPHA, ASCII, BOOL, CONTROL, DICT, DIGIT, DOUBLE, ENTIER, FALSE_VALUE,
    GRAPH, INTEGER, LIST, LOWER, PRINT, PUNCT, SPACE, TRUE_VALUE, UPPER,
    WIDEINTEGER, WORDCHAR, XDIGIT
};

static int unicode_digit(unsigned ch)
{
    /* Decimal digit blocks, each containing exactly the digits zero to nine. */
    static const unsigned zeros[] = {
        0x30, 0x660, 0x6f0, 0x7c0, 0x966, 0x9e6, 0xa66, 0xae6, 0xb66,
        0xbe6, 0xc66, 0xce6, 0xd66, 0xde6, 0xe50, 0xed0, 0xf20, 0x1040,
        0x1090, 0x17e0, 0x1810, 0x1946, 0x19d0, 0x1a80, 0x1a90, 0x1b50, 0x1bb0,
        0x1c40, 0x1c50, 0xa620, 0xa8d0, 0xa900, 0xa9d0, 0xa9f0, 0xaa50, 0xabf0,
        0xff10, 0x104a0, 0x10d30, 0x10d40, 0x11066, 0x110f0, 0x11136, 0x111d0, 0x112f0,
        0x11450, 0x114d0, 0x11650, 0x116c0, 0x116d0, 0x116da, 0x11730, 0x118e0, 0x11950,
        0x11bf0, 0x11c50, 0x11d50, 0x11da0, 0x11f50, 0x16130, 0x16a60, 0x16ac0, 0x16b50,
        0x16d70, 0x1ccf0, 0x1d7ce, 0x1d7d8, 0x1d7e2, 0x1d7ec, 0x1d7f6, 0x1e140, 0x1e2f0,
        0x1e4f0, 0x1e5f1, 0x1e950, 0x1fbf0,
    };
    if (ch < 0x80) return ch >= '0' && ch <= '9';
    for (size_t i = 1; i < sizeof(zeros) / sizeof(*zeros) && zeros[i] <= ch; i++) {
        if (ch - zeros[i] < 10) return 1;
    }
    return 0;
}

static int unicode_word(unsigned ch, UnicodeLocale locale)
{
    return ch == '_' || ch == 0x203f || ch == 0x2040 || ch == 0x2054 ||
           (ch >= 0xfe33 && ch <= 0xfe34) || (ch >= 0xfe4d && ch <= 0xfe4f) ||
           ch == 0xff3f || UNICODE_CALL(iswalnum, ch, locale) || unicode_digit(ch);
}

static int character_in_class(unsigned ch, enum CharacterClass cls, UnicodeLocale locale)
{
    switch (cls) {
    case ALNUM: return UNICODE_CALL(iswalnum, ch, locale) || unicode_digit(ch);
    case ALPHA: return UNICODE_CALL(iswalpha, ch, locale) && !unicode_digit(ch);
    case ASCII: return ch <= 0x7f;
    case CONTROL: return UNICODE_CALL(iswcntrl, ch, locale);
    case DIGIT: return unicode_digit(ch);
    case GRAPH: return UNICODE_CALL(iswgraph, ch, locale);
    case LOWER: return UNICODE_CALL(iswlower, ch, locale);
    case PRINT: return UNICODE_CALL(iswprint, ch, locale);
    case PUNCT: return UNICODE_CALL(iswpunct, ch, locale);
    case SPACE: return unicode_space(ch, locale);
    case UPPER: return UNICODE_CALL(iswupper, ch, locale);
    case WORDCHAR: return unicode_word(ch, locale);
    case XDIGIT: return ch <= 0x7f && isxdigit((int)ch);
    default: return 0;
    }
}

static int numeric_failure_index(Xtl_Obj *arg, int integer)
{
    const char *start = arg->bytes, *p = start;
    while (isspace((unsigned char)*p)) p++;
    if (*p == '+' || *p == '-') p++;
    int base = 10, prefixed = 0;
    if (*p == '0') {
        switch (tolower((unsigned char)p[1])) {
        case 'x': base = 16; prefixed = 1; break;
        case 'o': base = 8; prefixed = 1; break;
        case 'b': base = 2; prefixed = 1; break;
        default: if (integer) base = 8; break;
        }
    }
    if (prefixed) p += 2;
    const char *digits = p;
    if (integer || base != 10) {
        while (*p) {
            unsigned char ch = (unsigned char)tolower((unsigned char)*p);
            int digit = isdigit(ch) ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : base;
            if (digit >= base) break;
            p++;
        }
        if (p == digits) return prefixed ? (int)(digits - start) - 1 : 0;
    } else {
        char *end;
        strtod(start, &end);
        if (end == start) return 0;
        p = end;
    }
    while (isspace((unsigned char)*p)) p++;
    return (int)(p - start);
}

static int string_is(Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    static const char *const classes[] = {
        "alnum", "alpha", "ascii", "boolean", "control", "dict", "digit", "double", "entier",
        "false", "graph", "integer", "list", "lower", "print", "punct", "space", "true",
        "upper", "wideinteger", "wordchar", "xdigit", NULL
    };
    const char *usage = "string is class ?-strict? ?-failindex varName? string";
    if (objc < 4) return Xtl_WrongArgs(ip, usage);
    int cls;
    if (Tcl_GetIndexFromObj(ip, objv[2], classes, "class", 0, &cls) != XTL_OK) return XTL_ERROR;
    const char *failVar = NULL;
    int strict = 0, valid = 1, fail = 0;
    for (int i = 3; i < objc - 1; i++) {
        const char *opt = objv[i]->bytes;
        if (objv[i]->length == 1 && *opt == '-')
            return Xtl_SetError(ip, "ambiguous option \"-\": must be -strict or -failindex");
        if (objv[i]->length > 1 && !strncmp("-strict", opt, (size_t)objv[i]->length)) strict = 1;
        else if (objv[i]->length > 1 && !strncmp("-failindex", opt, (size_t)objv[i]->length)) {
            if (i + 1 >= objc - 1)
                return Xtl_SetError(ip, "wrong # args: should be \"string is %s ?-strict? ?-failindex var? str\"", objv[2]->bytes);
            failVar = objv[++i]->bytes;
        }
        else return Xtl_SetError(ip, "bad option \"%s\": must be -strict or -failindex", opt);
    }
    Xtl_Obj *arg = objv[objc - 1];
    if (!arg->length) valid = !strict || cls == LIST || cls == DICT;
    else if (cls == BOOL || cls == TRUE_VALUE || cls == FALSE_VALUE) {
        int value;
        valid = !memchr(arg->bytes, '\0', (size_t)arg->length) &&
                Tcl_GetBoolean(NULL, arg->bytes, &value) == XTL_OK &&
                (cls == BOOL || value == (cls == TRUE_VALUE));
    } else if (cls == DOUBLE) {
        valid = Tcl_GetNumberFromObj(NULL, arg, NULL, NULL) == XTL_OK;
        if (!valid && failVar) fail = numeric_failure_index(arg, 0);
    } else if (cls == INTEGER || cls == WIDEINTEGER || cls == ENTIER) {
        int type = 0;
        valid = Tcl_GetNumberFromObj(NULL, arg, NULL, &type) == XTL_OK &&
                (type == TCL_NUMBER_INT || type == TCL_NUMBER_BIG);
        if (valid && cls == WIDEINTEGER) {
            Tcl_WideInt value;
            valid = Tcl_GetWideIntFromObj(NULL, arg, &value) == XTL_OK;
            if (!valid) fail = -1;
        }
        if (!valid && !fail && failVar) fail = numeric_failure_index(arg, 1);
    } else if (cls == LIST || cls == DICT) {
        Tcl_Size length;
        valid = (cls == LIST ? Tcl_ListObjLength(NULL, arg, &length)
                             : Tcl_DictObjSize(NULL, arg, &length)) == XTL_OK;
        if (cls == DICT && !valid && Tcl_ListObjLength(NULL, arg, &length) == XTL_OK) fail = -1;
    } else {
        const char *p = arg->bytes, *end = p + arg->length;
        UnicodeLocale locale = unicode_locale();
        for (fail = 0; p < end; fail++) {
            if (!character_in_class(utf_next(&p, end), (enum CharacterClass)cls, locale)) {
                valid = 0;
                break;
            }
        }
        release_locale(locale);
    }
    if (!valid && failVar) {
        Xtl_Obj *index = Xtl_NewIntObj(fail);
        if (!index) return XTL_ERROR;
        int rc = Xtl_CommandVar(ip, failVar, &index, 1, XTL_LEAVE_ERR_MSG);
        Xtl_DecrRefCount(index);
        if (rc != XTL_OK) return rc;
    }
    return result_obj(ip, Xtl_NewIntObj(valid));
}

static int string_word(Xtl_Interp *ip, Xtl_Obj *string, Xtl_Obj *arg, int ending)
{
    int length = utf_length(string), index;
    if (Xtl_CommandIndex(ip, arg, length - 1, &index) != XTL_OK) return XTL_ERROR;
    if (!length || (ending && index >= length)) return result_obj(ip, Xtl_NewIntObj(length));
    if (index < 0) index = 0;
    if (index >= length) index = length - 1;
    UnicodeLocale locale = unicode_locale();
    const char *p = string->bytes, *end = p + string->length;
    int position = 0, bound = 0;
    while (position <= index) {
        unsigned ch = utf_next(&p, end);
        if (!unicode_word(ch, locale)) bound = position + 1;
        position++;
    }
    int result = bound > index ? index : bound;
    if (ending) {
        if (bound <= index) {
            while (p < end && unicode_word(utf_next(&p, end), locale)) position++;
        }
        result = position;
    }
    release_locale(locale);
    return result_obj(ip, Xtl_NewIntObj(result));
}

static int string_slice(Xtl_Interp *ip, int objc, Xtl_Obj *const *objv, enum StringOp op)
{
    Xtl_Obj *string = objv[2];
    int length = utf_length(string), first, last;
    if (Xtl_CommandIndex(ip, objv[3], op == INSERT ? length : length - 1, &first) != XTL_OK)
        return XTL_ERROR;
    last = first;
    if ((op == RANGE || op == REPLACE) && Xtl_CommandIndex(ip, objv[4], length - 1, &last) != XTL_OK)
        return XTL_ERROR;
    if (first < 0 && op != INDEX) first = 0;
    if (last >= length) last = length - 1;
    if (op != INSERT && (first < 0 || first > last)) {
        if (op == REPLACE) {
            Xtl_SetObjResult(ip, string);
            return XTL_OK;
        }
        return result_obj(ip, Xtl_NewStringObj("", 0));
    }
    const char *start = utf_at(string, first);
    if (op == INDEX || op == RANGE) {
        const char *end = op == INDEX ? start : utf_at(string, last + 1);
        if (op == INDEX) utf_next(&end, string->bytes + string->length);
        return result_obj(ip, Xtl_NewStringObj(start, (int)(end - start)));
    }
    const char *rest = op == INSERT ? start : utf_at(string, last + 1);
    Xtl_Obj *insertion = op == INSERT ? objv[4] : objc == 6 ? objv[5] : NULL;
    StringBuffer buffer = {0};
    int rc = buffer_append(&buffer, string->bytes, (int)(start - string->bytes));
    if (rc == XTL_OK && insertion) rc = buffer_append(&buffer, insertion->bytes, insertion->length);
    if (rc == XTL_OK) rc = buffer_append(&buffer, rest, (int)(string->bytes + string->length - rest));
    return buffer_result(ip, &buffer, rc);
}

static int cmd_string(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    (void)cd;
    static const char *const names[] = {
        "cat", "compare", "equal", "first", "index", "insert", "is", "last", "length",
        "map", "match", "range", "repeat", "replace", "reverse", "tolower", "totitle", "toupper",
        "trim", "trimleft", "trimright", "wordend", "wordstart", NULL
    };
    static const char *const usages[] = {
        NULL, NULL, NULL, NULL, "string index string charIndex",
        "string insert string index insertString", NULL, NULL, "string length string", NULL,
        "string match ?-nocase? pattern string", "string range string first last",
        "string repeat string count", "string replace string first last ?newString?",
        "string reverse string", "string tolower string ?first? ?last?", "string totitle string ?first? ?last?",
        "string toupper string ?first? ?last?", "string trim string ?chars?", "string trimleft string ?chars?",
        "string trimright string ?chars?", "string wordend string index", "string wordstart string index"
    };
    if (objc < 2) return Xtl_WrongArgs(ip, "string option ?arg ...?");
    for (int i = 1; i < objc; i++) Xtl_GetString(objv[i]);
    int op;
    if (Tcl_GetIndexFromObj(ip, objv[1], names, "option", 0, &op) != XTL_OK) return XTL_ERROR;
    switch (op) {
    case COMPARE: case EQUAL: return string_compare(ip, objc, objv, op == EQUAL);
    case FIRST: case LAST: return string_find(ip, objc, objv, op == LAST);
    case IS: return string_is(ip, objc, objv);
    case MAP: return string_map(ip, objc, objv);
    case CAT: {
        StringBuffer buffer = {0};
        int rc = XTL_OK;
        for (int i = 2; i < objc && rc == XTL_OK; i++)
            rc = buffer_append(&buffer, objv[i]->bytes, objv[i]->length);
        return buffer_result(ip, &buffer, rc);
    }
    case MATCH: {
        if (objc != 4 && objc != 5) return Xtl_WrongArgs(ip, usages[op]);
        int nocase = objc == 5;
        if (nocase && (objv[2]->length <= 1 ||
                       strncmp("-nocase", objv[2]->bytes, (size_t)objv[2]->length)))
            return Xtl_SetError(ip, "bad option \"%s\": must be -nocase", objv[2]->bytes);
        return result_obj(ip, Xtl_NewIntObj(Xtl_MatchStrings(objv[objc - 2], objv[objc - 1], nocase)));
    }
    case INDEX: case INSERT: case RANGE: case REPLACE:
        if (objc != (op == INDEX ? 4 : 5) && !(op == REPLACE && objc == 6))
            return Xtl_WrongArgs(ip, usages[op]);
        return string_slice(ip, objc, objv, (enum StringOp)op);
    case LENGTH:
        if (objc != 3) return Xtl_WrongArgs(ip, usages[op]);
        return result_obj(ip, Xtl_NewIntObj(utf_length(objv[2])));
    case TRIM: case TRIMLEFT: case TRIMRIGHT:
        if (objc != 3 && objc != 4) return Xtl_WrongArgs(ip, usages[op]);
        return string_trim(ip, objv[2], objc == 4 ? objv[3] : NULL, (enum StringOp)op);
    case TOLOWER: case TOUPPER: case TOTITLE:
        if (objc < 3 || objc > 5) return Xtl_WrongArgs(ip, usages[op]);
        return string_case(ip, objc, objv, (enum StringOp)op);
    case WORDEND: case WORDSTART:
        if (objc != 4) return Xtl_WrongArgs(ip, usages[op]);
        return string_word(ip, objv[2], objv[3], op == WORDEND);
    case REPEAT: {
        Tcl_Size count;
        if (objc != 4) return Xtl_WrongArgs(ip, usages[op]);
        if (Tcl_GetSizeIntFromObj(ip, objv[3], &count) != XTL_OK) return XTL_ERROR;
        if (count <= 0 || !objv[2]->length) return result_obj(ip, Xtl_NewStringObj("", 0));
        if (count > (INT_MAX - 1) / objv[2]->length) return Xtl_SetError(ip, "resulting string too large");
        StringBuffer buffer = {0};
        int rc = XTL_OK;
        for (Tcl_Size i = 0; i < count && rc == XTL_OK; i++)
            rc = buffer_append(&buffer, objv[2]->bytes, objv[2]->length);
        return buffer_result(ip, &buffer, rc);
    }
    case REVERSE: {
        if (objc != 3) return Xtl_WrongArgs(ip, usages[op]);
        Xtl_Obj *string = objv[2];
        char *buffer = dt_malloc((size_t)string->length + 1);
        if (!buffer) return XTL_ERROR;
        const char *p = string->bytes, *end = p + string->length;
        char *out = buffer + string->length;
        while (p < end) {
            const char *before = p;
            utf_next(&p, end);
            out -= p - before;
            memcpy(out, before, (size_t)(p - before));
        }
        Xtl_Obj *result = Xtl_NewStringObj(buffer, string->length);
        dt_free(buffer);
        return result_obj(ip, result);
    }
    }
    return XTL_ERROR;
}

static int cmd_join(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    (void)cd;
    if (objc != 2 && objc != 3) return Xtl_WrongArgs(ip, "join list ?joinString?");
    Xtl_Obj **items;
    int count;
    const char *list = Xtl_GetString(objv[1]);
    if (Xtl_SplitList(ip, list, objv[1]->length, &items, &count) != XTL_OK) return XTL_ERROR;
    if (objc == 3) Xtl_GetString(objv[2]);
    const char *separator = objc == 3 ? objv[2]->bytes : " ";
    int sepLength = objc == 3 ? objv[2]->length : 1, rc = XTL_OK;
    StringBuffer buffer = {0};
    for (int i = 0; i < count; i++) {
        if (rc == XTL_OK && i) rc = buffer_append(&buffer, separator, sepLength);
        if (rc == XTL_OK) rc = buffer_append(&buffer, items[i]->bytes, items[i]->length);
        Xtl_DecrRefCount(items[i]);
    }
    dt_free(items);
    return buffer_result(ip, &buffer, rc);
}

static int append_field(Xtl_Obj *list, const char *start, const char *end)
{
    Xtl_Obj *field = Xtl_NewStringObj(start, (int)(end - start));
    int rc = Xtl_ListAppendObj(list, field);
    Xtl_DecrRefCount(field);
    return rc;
}

static int cmd_split(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    (void)cd;
    if (objc != 2 && objc != 3) return Xtl_WrongArgs(ip, "split string ?splitChars?");
    Xtl_Obj *result = Xtl_NewListObj(), *set = objc == 3 ? objv[2] : NULL;
    if (!result) return XTL_ERROR;
    if (set) Xtl_GetString(set);
    const char *p = Xtl_GetString(objv[1]), *end = p + objv[1]->length, *start = p;
    int rc = XTL_OK;
    if (set && !set->length) {
        while (p < end && rc == XTL_OK) {
            start = p;
            utf_next(&p, end);
            rc = append_field(result, start, p);
        }
    } else if (p < end) {
        while (p < end && rc == XTL_OK) {
            const char *previous = p;
            unsigned ch = utf_next(&p, end);
            if (set ? utf_contains(set, ch) : ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r') {
                rc = append_field(result, start, previous);
                start = p;
            }
        }
        if (rc == XTL_OK) rc = append_field(result, start, end);
    }
    if (rc == XTL_OK) return result_obj(ip, result);
    Xtl_DecrRefCount(result);
    return rc;
}

static int cmd_concat(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const *objv)
{
    (void)cd;
    StringBuffer buffer = {0};
    int rc = XTL_OK;
    for (int i = 1; i < objc && rc == XTL_OK; i++) {
        const char *p = Xtl_GetString(objv[i]), *end = p + objv[i]->length, *originalEnd = end;
        while (p < end && strchr(" \t\n\r\v\f", *p) && *p) p++;
        while (p < end && strchr(" \t\n\r\v\f", end[-1]) && end[-1]) end--;
        if (p < end && end < originalEnd && end[-1] == '\\') end++;
        if (p == end) continue;
        if (buffer.length) rc = buffer_append(&buffer, " ", 1);
        if (rc == XTL_OK) rc = buffer_append(&buffer, p, (int)(end - p));
    }
    return buffer_result(ip, &buffer, rc);
}

int Xtl_StringInit(Xtl_Interp *ip)
{
    if (Xtl_CreateObjCommand(ip, "string", cmd_string, NULL, NULL) != XTL_OK ||
            Xtl_CreateObjCommand(ip, "join", cmd_join, NULL, NULL) != XTL_OK ||
            Xtl_CreateObjCommand(ip, "split", cmd_split, NULL, NULL) != XTL_OK ||
            Xtl_CreateObjCommand(ip, "concat", cmd_concat, NULL, NULL) != XTL_OK)
        return XTL_ERROR;
    return XTL_OK;
}
