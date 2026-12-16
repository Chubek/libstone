#include "internal.h"
#include "tclTomMath.h"

#include <ctype.h>
#include <limits.h>
#include <stdint.h>

enum FormatFlag {
    F_LEFT = 1, F_PLUS = 2, F_SPACE = 4, F_ALT = 8, F_ZERO = 16
};

struct FormatField {
    int flags;
    int width;
    int precision;
    int size;
    char conversion;
};

struct FormatArgs {
    Tcl_Size count;
    Tcl_Obj *const *items;
    Tcl_Size next;
    int positional;
};

static int Decimal(const char **format) {
    int result = 0;
    while (**format >= '0' && **format <= '9') {
        int digit = *(*format)++ - '0';
        if (result > (INT_MAX - digit) / 10) result = INT_MAX;
        else result = result * 10 + digit;
    }
    return result;
}

static int ReadField(Tcl_Interp *ip, const char **format, struct FormatArgs *args,
                     struct FormatField *field, Tcl_Obj **value) {
    const char *position = *format;
    int ordinal = Decimal(&position);
    int positional = *position == '$';
    if (args->positional >= 0 && args->positional != positional) {
        return Xtl_SetError(ip, "cannot mix \"%s\" and \"%%n$\" conversion specifiers", "%");
    }
    args->positional = positional;
    if (positional) {
        if (!ordinal || ordinal > args->count) return Xtl_SetError(ip, "\"%%n$\" argument index out of range");
        args->next = ordinal - 1;
        *format = position + 1;
    }
    const char *s = *format;
    static const char flagChars[] = "-+ #0";
    const char *flag;
    while (*s && (flag = strchr(flagChars, *s)) != NULL) {
        field->flags |= 1 << (flag - flagChars);
        ++s;
    }
    if (*s == '*') {
        if (args->next >= args->count) return Xtl_SetError(ip, "not enough arguments for all format specifiers");
        if (Tcl_GetIntFromObj(ip, args->items[args->next++], &field->width) != TCL_OK) return TCL_ERROR;
        if (field->width < 0) {
            field->flags |= F_LEFT;
            field->width = field->width == INT_MIN ? INT_MAX : -field->width;
        }
        ++s;
    } else field->width = Decimal(&s);
    field->precision = -1;
    if (*s == '.') {
        ++s;
        if (*s == '*') {
            if (args->next >= args->count) return Xtl_SetError(ip, "not enough arguments for all format specifiers");
            if (Tcl_GetIntFromObj(ip, args->items[args->next++], &field->precision) != TCL_OK) return TCL_ERROR;
            if (field->precision < 0) field->precision = 0;
            ++s;
        } else field->precision = Decimal(&s);
    }
    if (*s == 'h') {
        field->size = 1;
        ++s;
    } else if (*s == 'l') {
        field->size = 2;
        if (*++s == 'l') {
            field->size = 3;
            ++s;
        }
    } else if (*s == 'L') {
        field->size = 3;
        ++s;
    }
    if (!*s) return Xtl_SetError(ip, "format string ended in middle of field specifier");
    if (!strchr("scdiuoxXbeEfFgGaA", *s)) return Xtl_SetError(ip, "bad field specifier \"%c\"", *s);
    if (args->next >= args->count) return Xtl_SetError(ip, "not enough arguments for all format specifiers");
    field->conversion = *s++;
    *format = s;
    *value = args->items[args->next++];
    return TCL_OK;
}

static void Pad(Tcl_DString *output, char byte, Tcl_Size count) {
    if (count <= 0) return;
    Tcl_Size oldLength = Tcl_DStringLength(output);
    Tcl_DStringSetLength(output, oldLength + count);
    memset(Tcl_DStringValue(output) + oldLength, byte, (size_t)count);
}

static int SizeCheck(Tcl_Interp *ip, Tcl_DString *output, Tcl_Size length) {
    if (length > INT_MAX - Tcl_DStringLength(output)) {
        return Xtl_SetError(ip, "formatted string too large");
    }
    return TCL_OK;
}

static int TextField(Tcl_Interp *ip, Tcl_DString *output, const struct FormatField *field,
                     Tcl_Obj *value) {
    Tcl_Size bytes, chars;
    char character[4];
    const char *text;
    if (field->conversion == 'c') {
        int code;
        if (Tcl_GetIntFromObj(ip, value, &code) != TCL_OK) return TCL_ERROR;
        bytes = Tcl_UniCharToUtf(code, character);
        chars = 1;
        text = character;
    } else {
        text = Tcl_GetStringFromObj(value, &bytes);
        chars = Tcl_NumUtfChars(text, bytes);
        if (field->precision >= 0 && field->precision < chars) {
            chars = field->precision;
            const char *end = text;
            for (Tcl_Size i = 0; i < chars; ++i) {
                int unused;
                end += Tcl_UtfToUniChar(end, &unused);
            }
            bytes = end - text;
        }
    }
    Tcl_Size pad = field->width > chars ? field->width - chars : 0;
    if (SizeCheck(ip, output, bytes + pad) != TCL_OK) return TCL_ERROR;
    if (!(field->flags & F_LEFT)) Pad(output, ' ', pad);
    Tcl_DStringAppend(output, text, bytes);
    if (field->flags & F_LEFT) Pad(output, ' ', pad);
    return TCL_OK;
}

static uint64_t LimitBits(mp_int *value, int bits) {
    uint64_t number = mp_get_u64(value);
    return bits == 64 ? number : number & ((UINT64_C(1) << bits) - 1);
}

static int IntegerField(Tcl_Interp *ip, Tcl_DString *output, const struct FormatField *field,
                        Tcl_Obj *value) {
    mp_int big;
    if (Tcl_GetBignumFromObj(ip, value, &big) != TCL_OK) return TCL_ERROR;
    int signedField = field->conversion == 'd' || field->conversion == 'i';
    char sign = 0;
    if (field->size < 3) {
        int bits = field->size == 2 ? 64 : field->size == 1 ? 16 : 32;
        uint64_t number = LimitBits(&big, bits);
        if (signedField && (number >> (bits - 1))) {
            sign = '-';
            number = bits == 64 ? -number : (UINT64_C(1) << bits) - number;
        }
        mp_set_u64(&big, number);
    } else if (mp_isneg(&big) == MP_YES) {
        if (field->conversion == 'u') {
            mp_clear(&big);
            return Xtl_SetError(ip, "unsigned bignum format is invalid");
        }
        sign = '-';
        big.sign = MP_ZPOS;
    }
    if (!sign && signedField) {
        if (field->flags & F_PLUS) sign = '+';
        else if (field->flags & F_SPACE) sign = ' ';
    }
    int radix = 10;
    const char *prefix = "";
    switch (field->conversion) {
    case 'b': radix = 2; prefix = "0b"; break;
    case 'o': radix = 8; prefix = "0"; break;
    case 'x': radix = 16; prefix = "0x"; break;
    case 'X': radix = 16; prefix = "0X"; break;
    }
    int prefixLength = field->flags & F_ALT && mp_iszero(&big) != MP_YES ? (int)strlen(prefix) : 0;
    int size;
    if (mp_radix_size(&big, radix, &size) != MP_OKAY || size < 2) {
        mp_clear(&big);
        return Xtl_SetError(ip, "cannot format integer");
    }
    char *digits = dt_malloc((size_t)size);
    size_t written;
    int ok = digits && mp_to_radix(&big, digits, (size_t)size, &written, radix) == MP_OKAY;
    mp_clear(&big);
    if (!ok) {
        dt_free(digits);
        return Xtl_SetError(ip, "cannot format integer");
    }
    if (field->conversion == 'x') {
        for (char *p = digits; *p; ++p) *p = (char)tolower((unsigned char)*p);
    }
    Tcl_Size length = (Tcl_Size)written - 1;
    Tcl_Size zeros = field->precision > length ? field->precision - length : 0;
    Tcl_Size total = length + zeros + !!sign + prefixLength;
    Tcl_Size pad = field->width > total ? field->width - total : 0;
    int rc = SizeCheck(ip, output, total + pad);
    if (rc == TCL_OK) {
        int left = field->flags & F_LEFT;
        if (!left && (field->flags & F_ZERO) && field->precision < 0) {
            zeros += pad;
            pad = 0;
        }
        if (!left) Pad(output, ' ', pad);
        if (sign) Tcl_DStringAppend(output, &sign, 1);
        Tcl_DStringAppend(output, prefix, prefixLength);
        Pad(output, '0', zeros);
        Tcl_DStringAppend(output, digits, length);
        if (left) Pad(output, ' ', pad);
    }
    dt_free(digits);
    return rc;
}

static int FloatField(Tcl_Interp *ip, Tcl_DString *output, const struct FormatField *field,
                      Tcl_Obj *value) {
    double number;
    if (Tcl_GetDoubleFromObj(ip, value, &number) != TCL_OK) return TCL_ERROR;
    char spec[12], *p = spec;
    *p++ = '%';
    static const char flags[] = "-+ #0";
    for (size_t i = 0; i < sizeof(flags) - 1; ++i) {
        if (field->flags & (1 << i)) *p++ = flags[i];
    }
    *p++ = '*';
    *p++ = '.';
    *p++ = '*';
    *p++ = field->conversion;
    *p = '\0';
    int length = snprintf(NULL, 0, spec, field->width, field->precision, number);
    if (length < 0) return Xtl_SetError(ip, "cannot format floating-point value");
    if (SizeCheck(ip, output, length) != TCL_OK) return TCL_ERROR;
    Tcl_Size oldLength = Tcl_DStringLength(output);
    Tcl_DStringSetLength(output, oldLength + length);
    snprintf(Tcl_DStringValue(output) + oldLength, (size_t)length + 1,
             spec, field->width, field->precision, number);
    return TCL_OK;
}

Tcl_Obj *Tcl_Format(Tcl_Interp *ip, const char *format, Tcl_Size objc, Tcl_Obj *const *objv) {
    Tcl_DString output;
    Tcl_DStringInit(&output);
    struct FormatArgs args = {.count = objc, .items = objv, .positional = -1};
    while (*format) {
        const char *percent = strchr(format, '%');
        Tcl_Size length = percent ? percent - format : (Tcl_Size)strlen(format);
        if (SizeCheck(ip, &output, length) != TCL_OK) goto fail;
        Tcl_DStringAppend(&output, format, length);
        if (!percent) break;
        format = percent + 1;
        if (*format == '%') {
            Tcl_DStringAppend(&output, format++, 1);
            continue;
        }
        struct FormatField field = {0};
        Tcl_Obj *value;
        if (ReadField(ip, &format, &args, &field, &value) != TCL_OK) goto fail;
        int rc;
        if (strchr("sc", field.conversion)) rc = TextField(ip, &output, &field, value);
        else if (strchr("diuoxXb", field.conversion)) rc = IntegerField(ip, &output, &field, value);
        else rc = FloatField(ip, &output, &field, value);
        if (rc != TCL_OK) goto fail;
    }
    return Tcl_DStringToObj(&output);
fail:
    Tcl_DStringFree(&output);
    return NULL;
}

int Tcl_AppendFormatToObj(Tcl_Interp *ip, Tcl_Obj *obj, const char *format,
                          Tcl_Size objc, Tcl_Obj *const *objv) {
    Tcl_Obj *append = Tcl_Format(ip, format, objc, objv);
    if (!append) return TCL_ERROR;
    Tcl_AppendObjToObj(obj, append);
    Tcl_BounceRefCount(append);
    return TCL_OK;
}
