/* Additional Tcl Unicode helpers. The core UTF routines live in value.c. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "tcl.h"
#include "xtl_tcl_unicode.h"

#include <locale.h>
#include <string.h>
#include <utf8proc.h>
#include <wctype.h>

int Tcl_UtfToNormalizedDString(Tcl_Interp *interp, const char *src, Tcl_Size numBytes,
        Tcl_UnicodeNormalizationForm normForm, int profile, Tcl_DString *dstPtr) {
    Tcl_DStringInit(dstPtr);
    if (profile != TCL_ENCODING_PROFILE_STRICT && profile != TCL_ENCODING_PROFILE_REPLACE) {
        if (interp) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf(
                "Invalid value %d passed for encoding profile.", profile));
            Tcl_SetErrorCode(interp, "TCL", "ENCODING", "PROFILEID", (char *)NULL);
        }
        return TCL_ERROR;
    }

    int options = UTF8PROC_STABLE;
    switch (normForm) {
    case TCL_NFC:  options |= UTF8PROC_COMPOSE; break;
    case TCL_NFD:  options |= UTF8PROC_DECOMPOSE; break;
    case TCL_NFKC: options |= UTF8PROC_COMPOSE | UTF8PROC_COMPAT; break;
    case TCL_NFKD: options |= UTF8PROC_DECOMPOSE | UTF8PROC_COMPAT; break;
    default:
        if (interp) {
            Tcl_SetObjResult(interp, Tcl_ObjPrintf(
                "Invalid value %d passed for normalization form.", (int)normForm));
            Tcl_SetErrorCode(interp, "TCL", "ENCODING", "NORMFORM", (char *)NULL);
        }
        return TCL_ERROR;
    }

    Tcl_Encoding utf8 = Tcl_GetEncoding(interp, "utf-8");
    Tcl_DString input;
    int code = Tcl_UtfToExternalDStringEx(interp, utf8, src, numBytes, profile, &input, NULL);
    utf8proc_uint8_t *normalized = NULL;
    if (code == TCL_OK) {
        utf8proc_ssize_t length = utf8proc_map((const utf8proc_uint8_t *)Tcl_DStringValue(&input),
            Tcl_DStringLength(&input), &normalized, (utf8proc_option_t)options);
        if (length >= 0) {
            code = Tcl_ExternalToUtfDStringEx(interp, utf8, (const char *)normalized,
                length, profile, dstPtr, NULL);
        } else {
            if (interp) Tcl_SetObjResult(interp, Tcl_NewStringObj(utf8proc_errmsg(length), -1));
            code = TCL_ERROR;
        }
    }
    utf8proc_free(normalized);
    Tcl_DStringFree(&input);
    Tcl_FreeEncoding(utf8);
    return code == TCL_OK ? TCL_OK : TCL_ERROR;
}

int Tcl_UtfToNormalized(Tcl_Interp *interp, const char *src, Tcl_Size numBytes,
        Tcl_UnicodeNormalizationForm normForm, int profile, char *dst,
        Tcl_Size dstLen, Tcl_Size *dstWrotePtr) {
    Tcl_DString result;
    int code = Tcl_UtfToNormalizedDString(interp, src, numBytes, normForm, profile, &result);
    if (code == TCL_OK) {
        Tcl_Size length = Tcl_DStringLength(&result);
        if (dstLen <= length) {
            if (dstLen > 1) memcpy(dst, Tcl_DStringValue(&result), (size_t)dstLen - 1);
            if (interp) Tcl_SetObjResult(interp, Tcl_NewStringObj("Output buffer too small.", -1));
            code = TCL_CONVERT_NOSPACE;
        } else {
            memcpy(dst, Tcl_DStringValue(&result), (size_t)length + 1);
            if (dstWrotePtr) *dstWrotePtr = length;
        }
    }
    Tcl_DStringFree(&result);
    return code;
}

/* Use an explicit locale, never alter the application's process locale. */
static locale_t unicode_locale(void) {
    locale_t loc = newlocale(LC_CTYPE_MASK, "C.UTF-8", (locale_t)0);
    if (!loc) loc = newlocale(LC_CTYPE_MASK, "C", (locale_t)0);
    return loc;
}

#define CLASS(name, fn) \
int Tcl_UniCharIs##name(int ch) { \
    if (ch < 0 || ch > 0x10ffff) return 0; \
    locale_t loc = unicode_locale(); \
    if (!loc) return 0; \
    int result = !!fn((wint_t)ch, loc); \
    freelocale(loc); \
    return result; \
}
CLASS(Alnum, iswalnum_l)
CLASS(Alpha, iswalpha_l)
CLASS(Control, iswcntrl_l)
CLASS(Digit, iswdigit_l)
CLASS(Graph, iswgraph_l)
CLASS(Lower, iswlower_l)
CLASS(Print, iswprint_l)
CLASS(Punct, iswpunct_l)
CLASS(Space, iswspace_l)
CLASS(Upper, iswupper_l)
#undef CLASS

int Tcl_UniCharIsWordChar(int ch) {
    return ch == '_' || Tcl_UniCharIsAlnum(ch) ||
        ch == 0x203f || ch == 0x2040 || ch == 0x2054 ||
        (ch >= 0xfe33 && ch <= 0xfe34) ||
        (ch >= 0xfe4d && ch <= 0xfe4f) || ch == 0xff3f;
}

static int map_case(int ch, int upper) {
    if (ch < 0 || ch > 0x10ffff) return ch;
    locale_t loc = unicode_locale();
    if (!loc) return ch;
    wint_t result = upper ? towupper_l((wint_t)ch, loc)
                          : towlower_l((wint_t)ch, loc);
    freelocale(loc);
    return result == WEOF ? ch : (int)result;
}
int Tcl_UniCharToUpper(int ch) { return map_case(ch, 1); }
int Tcl_UniCharToLower(int ch) { return map_case(ch, 0); }
int Tcl_UniCharToTitle(int ch) {
    if (ch >= 0x1c4 && ch <= 0x1cc) return 0x1c5 + 3 * ((ch - 0x1c4) / 3);
    if (ch >= 0x1f1 && ch <= 0x1f3) return 0x1f2;
    return Tcl_UniCharToUpper(ch);
}

static Tcl_Size convert_case(char *s, int mode) {
    char *read = s, *write = s;
    int first = 1;
    while (*read) {
        int ch;
        Tcl_Size n = Tcl_UtfToUniChar(read, &ch);
        int mapped = mode == 0 ? Tcl_UniCharToUpper(ch) :
            mode == 1 || !first ? Tcl_UniCharToLower(ch) : Tcl_UniCharToTitle(ch);
        char tmp[4];
        Tcl_Size m = Tcl_UniCharToUtf(mapped, tmp);
        /* Tcl's in-place operations never expand the input. */
        if (m > n) { memmove(write, read, (size_t)n); m = n; }
        else memcpy(write, tmp, (size_t)m);
        read += n; write += m; first = 0;
    }
    *write = 0;
    return write - s;
}
Tcl_Size Tcl_UtfToUpper(char *s) { return convert_case(s, 0); }
Tcl_Size Tcl_UtfToLower(char *s) { return convert_case(s, 1); }
Tcl_Size Tcl_UtfToTitle(char *s) { return convert_case(s, 2); }

Tcl_Size Tcl_Char16Len(const unsigned short *s) {
    const unsigned short *p = s; while (*p) ++p; return p - s;
}
Tcl_Size Tcl_WCharLen(const wchar_t *s) {
    const wchar_t *p = s; while (*p) ++p; return p - s;
}

Tcl_Size Tcl_UtfToChar16(const char *s, unsigned short *out) {
    const unsigned char *p = (const unsigned char *)s;
    if (p[0] >= 0x80 && p[0] < 0xc0) {
        /* A caller consuming a supplementary character passes the high
         * surrogate back in with the pointer now on the first trail byte. */
        if ((p[1] & 0xc0) == 0x80 && (p[2] & 0xc0) == 0x80 &&
            *out >= 0xd800 && *out <= 0xdbff) {
            unsigned high = (unsigned)(*out - 0xd800) + 0x40;
            if ((p[0] & 0x3f) == ((high >> 2) & 0x3f) &&
                ((p[1] >> 4) & 3) == (high & 3)) {
                *out = (unsigned short)(0xdc00 + ((p[1] & 0x0f) << 6) + (p[2] & 0x3f));
                return 3;
            }
        }
        static const unsigned short c1[] = {
            0x20ac, 0x0081, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021,
            0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008d, 0x017d, 0x008f,
            0x0090, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014,
            0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0x009d, 0x017e, 0x0178
        };
        *out = p[0] < 0xa0 ? c1[p[0] - 0x80] : p[0];
        return 1;
    }
    if (p[0] >= 0xf0 && p[0] <= 0xf4 &&
        (p[1] & 0xc0) == 0x80 && (p[2] & 0xc0) == 0x80) {
        unsigned high = ((unsigned)(p[0] & 7) << 8) | ((unsigned)(p[1] & 0x3f) << 2) |
                        ((p[2] & 0x3f) >> 4);
        if (high >= 0x40 && high < 0x440) {
            *out = (unsigned short)(0xd800 + high - 0x40);
            return 1;
        }
    }
    int ch;
    Tcl_Size n = Tcl_UtfToUniChar(s, &ch);
    *out = (unsigned short)ch;
    return n;
}
Tcl_Size Tcl_UtfToWChar(const char *s, wchar_t *out) {
    if (sizeof(wchar_t) == 2) {
        unsigned short c = 0;
        if ((unsigned char)s[0] >= 0x80 && (unsigned char)s[0] < 0xc0 &&
            ((unsigned char)s[1] & 0xc0) == 0x80 && ((unsigned char)s[2] & 0xc0) == 0x80)
            c = (unsigned short)*out;
        Tcl_Size n = Tcl_UtfToChar16(s, &c);
        *out = (wchar_t)c;
        return n;
    }
    int c; Tcl_Size n = Tcl_UtfToUniChar(s, &c); *out = (wchar_t)c; return n;
}

char *Tcl_Char16ToUtfDString(const unsigned short *s, Tcl_Size len, Tcl_DString *ds) {
    if (len < 0) len = Tcl_Char16Len(s);
    Tcl_Size start = Tcl_DStringLength(ds);
    for (Tcl_Size i = 0; i < len; ++i) {
        int ch = s[i];
        if (ch >= 0xd800 && ch <= 0xdbff && i + 1 < len &&
            s[i+1] >= 0xdc00 && s[i+1] <= 0xdfff) {
            ch = 0x10000 + ((ch - 0xd800) << 10) + (s[++i] - 0xdc00);
        }
        char buf[4]; Tcl_Size n = Tcl_UniCharToUtf(ch, buf);
        Tcl_DStringAppend(ds, buf, n);
    }
    return Tcl_DStringValue(ds) + start;
}

char *Tcl_WCharToUtfDString(const wchar_t *s, Tcl_Size len, Tcl_DString *ds) {
    if (len < 0) len = Tcl_WCharLen(s);
    if (sizeof(wchar_t) == 2) return Tcl_Char16ToUtfDString((const unsigned short *)s, len, ds);
    Tcl_Size start = Tcl_DStringLength(ds);
    for (Tcl_Size i = 0; i < len; ++i) {
        char buf[4]; Tcl_Size n = Tcl_UniCharToUtf((int)s[i], buf);
        Tcl_DStringAppend(ds, buf, n);
    }
    return Tcl_DStringValue(ds) + start;
}

unsigned short *Tcl_UtfToChar16DString(const char *s, Tcl_Size len, Tcl_DString *ds) {
    if (len < 0) len = (Tcl_Size)strlen(s);
    Tcl_Size start = Tcl_DStringLength(ds);
    for (Tcl_Size i = 0; i < len;) {
        char buf[5] = {0};
        Tcl_Size avail = len - i < 4 ? len - i : 4;
        memcpy(buf, s + i, (size_t)avail);
        int ch; Tcl_Size n = Tcl_UtfToUniChar(buf, &ch);
        unsigned short u[2]; int count = 1;
        if (ch > 0xffff && ch <= 0x10ffff) {
            ch -= 0x10000; u[0] = (unsigned short)(0xd800 + (ch >> 10));
            u[1] = (unsigned short)(0xdc00 + (ch & 1023)); count = 2;
        } else if (n == 1 && ch >= 0x80 && ch < 0xa0) {
            char single[] = {(char)ch, 0};
            Tcl_UtfToChar16(single, u);
        } else u[0] = (unsigned short)ch;
        Tcl_DStringAppend(ds, (const char *)u, count * (Tcl_Size)sizeof(*u));
        i += n;
    }
    Tcl_Size end = Tcl_DStringLength(ds);
    Tcl_DStringSetLength(ds, end + (Tcl_Size)sizeof(unsigned short));
    memset(Tcl_DStringValue(ds) + end, 0, sizeof(unsigned short));
    Tcl_DStringSetLength(ds, end);
    return (unsigned short *)(void *)(Tcl_DStringValue(ds) + start);
}
wchar_t *Tcl_UtfToWCharDString(const char *s, Tcl_Size len, Tcl_DString *ds) {
    if (sizeof(wchar_t) == 2)
        return (wchar_t *)(void *)Tcl_UtfToChar16DString(s, len, ds);
    return (wchar_t *)(void *)Tcl_UtfToUniCharDString(s, len, ds);
}
