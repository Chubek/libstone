#include "xtl_dialect.h"
#include "../runtime/internal.h"

#include <limits.h>
#include <stdint.h>

static int HasNul(const char *bytes, size_t length) {
    /* Tcl encodes U+0000 as C0 80, including for a list escape like \x00. */
    for (size_t i = 0; i < length; ++i) {
        if (bytes[i] == '\0' ||
            ((unsigned char)bytes[i] == 0xc0 && i + 1 < length &&
             (unsigned char)bytes[i + 1] == 0x80))
            return 1;
    }
    return 0;
}

int Xtl_DialectSerialize(Xtl_Interp *interp, const Xtl_Dialect *dialect,
                         Xtl_Obj **out) {
    if (!out) return Xtl_SetError(interp, "missing serialized dialect output");
    *out = NULL;
    if (!dialect || !dialect->Grammar || !dialect->Summary)
        return Xtl_SetError(interp, "dialect serialization requires a grammar and summary");
    if (dialect->Type != XTL_DIALECT_EBNF)
        return Xtl_SetError(interp, "unsupported dialect type");

    const char *fields[] = {"ebnf", dialect->Summary, dialect->Grammar};
    int lengths[3];
    for (int i = 0; i < 3; ++i) {
        size_t length = strlen(fields[i]);
        if (length > INT_MAX) return Xtl_SetError(interp, "dialect field is too long");
        if (HasNul(fields[i], length))
            return Xtl_SetError(interp, "dialect fields must not contain NUL bytes");
        lengths[i] = (int)length;
    }

    Xtl_Obj *items[3] = {NULL};
    for (int i = 0; i < 3; ++i) {
        items[i] = Xtl_NewStringObj(fields[i], lengths[i]);
        if (!items[i]) break;
    }
    if (items[2]) *out = Xtl_ListFromObjs(3, items);
    for (int i = 0; i < 3; ++i) Xtl_DecrRefCount(items[i]);
    if (!*out) return Xtl_SetError(interp, "could not allocate serialized dialect list");
    return XTL_OK;
}

void Xtl_DialectFree(Xtl_Dialect *dialect) {
    dt_free(dialect);
}

int Xtl_DialectDeserialize(Xtl_Interp *interp, Xtl_Obj *obj, Xtl_Dialect **out) {
    if (!out) return Xtl_SetError(interp, "missing dialect output");
    *out = NULL;
    if (!obj) return Xtl_SetError(interp, "missing serialized dialect");

    int length;
    const char *bytes = Xtl_GetStringFromObj(obj, &length);
    if (HasNul(bytes, (size_t)length))
        return Xtl_SetError(interp, "serialized dialect must not contain NUL bytes");

    int count;
    Xtl_Obj **items;
    if (Xtl_SplitList(interp, bytes, length, &items, &count) != XTL_OK) return XTL_ERROR;
    if (count != 3) {
        Xtl_SetError(interp, "expected a dialect list with type, summary and grammar");
        goto cleanup;
    }

    int typeLength, summaryLength, grammarLength;
    const char *type = Xtl_GetStringFromObj(items[0], &typeLength);
    const char *summary = Xtl_GetStringFromObj(items[1], &summaryLength);
    const char *grammar = Xtl_GetStringFromObj(items[2], &grammarLength);
    if (typeLength != 4 || memcmp(type, "ebnf", 4) != 0) {
        Xtl_SetError(interp, "unsupported dialect type");
        goto cleanup;
    }
    if (HasNul(summary, (size_t)summaryLength) || HasNul(grammar, (size_t)grammarLength)) {
        Xtl_SetError(interp, "dialect fields must not contain NUL bytes");
        goto cleanup;
    }

    size_t summarySize = (size_t)summaryLength + 1;
    size_t grammarSize = (size_t)grammarLength + 1;
    if (summarySize > SIZE_MAX - sizeof(Xtl_Dialect) ||
        grammarSize > SIZE_MAX - sizeof(Xtl_Dialect) - summarySize) {
        Xtl_SetError(interp, "serialized dialect is too large");
        goto cleanup;
    }
    Xtl_Dialect *dialect = dt_malloc(sizeof(*dialect) + summarySize + grammarSize);
    if (!dialect) {
        Xtl_SetError(interp, "out of memory deserializing dialect");
        goto cleanup;
    }

    char *fields = (char *)(dialect + 1);
    dialect->Type = XTL_DIALECT_EBNF;
    dialect->Summary = memcpy(fields, summary, summarySize);
    dialect->Grammar = memcpy(fields + summarySize, grammar, grammarSize);
    *out = dialect;

cleanup:
    for (int i = 0; i < count; ++i) Xtl_DecrRefCount(items[i]);
    dt_free(items);
    return *out ? XTL_OK : XTL_ERROR;
}
