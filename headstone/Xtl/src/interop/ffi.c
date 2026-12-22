#include "internal.h"
#include <dyncall.h>
#include <stdint.h>
#include <errno.h>
#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void *Xtl_DynaloOpen(const char *path, char *err, unsigned long errsz);
void *Xtl_DynaloSymbol(void *handle, const char *name, char *err, unsigned long errsz);
void Xtl_DynaloClose(void *handle);
void Xtl_RegisterBuiltins_Base(Xtl_Interp *ip);

typedef struct FfiSymbol {
    void *address;
    struct FfiSymbol *next;
} FfiSymbol;

typedef struct FfiHandle {
    char *token;
    void *lib;
    int pinned;
    int initialized;
    void *initializer;
    unsigned active;
    FfiSymbol *symbols;
    struct FfiHandle *next;
} FfiHandle;

struct Xtl_FfiState {
    FfiHandle *handles;
    unsigned long nextHandle;
};

static void freeHandle(FfiHandle *h) {
    while (h->symbols) {
        FfiSymbol *s = h->symbols;
        h->symbols = s->next;
        dt_free(s);
    }
    /* Initializers can publish native object types and callbacks whose lifetime
     * is not bounded by the interpreter. Keep initialized modules mapped. */
    if (!h->pinned) Xtl_DynaloClose(h->lib);
    dt_free(h->token);
    dt_free(h);
}

/* Must be called after interpreter-owned commands and callbacks are freed.
 * Native extension callbacks can point into these libraries. */
void Xtl_FfiFree(Xtl_Interp *ip) {
    struct Xtl_FfiState *state = ip->ffiState;
    if (!state) return;
    ip->ffiState = NULL;
    while (state->handles) {
        FfiHandle *h = state->handles;
        state->handles = h->next;
        freeHandle(h);
    }
    dt_free(state);
}

static FfiHandle *findHandle(Xtl_Interp *ip, const char *token) {
    for (FfiHandle *h = ip->ffiState ? ip->ffiState->handles : NULL; h; h = h->next) {
        if (strcmp(h->token, token) == 0) return h;
    }
    return NULL;
}

static FfiHandle *findSymbol(Xtl_Interp *ip, void *address) {
    for (FfiHandle *h = ip->ffiState ? ip->ffiState->handles : NULL; h; h = h->next)
        for (FfiSymbol *s = h->symbols; s; s = s->next)
            if (s->address == address) return h;
    return NULL;
}

static int isCString(Xtl_Obj *o) {
    const char *s = Xtl_GetString(o);
    return strlen(s) == (size_t)o->length;
}

static char *makeToken(const char *prefix, unsigned long id) {
    char buf[64];
    snprintf(buf, sizeof(buf), "%s%lu", prefix, id);
    return dt_strdup(buf);
}

static int ffiLoadCmd(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const objv[]) {
    (void)cd;
    if (objc != 2) return Xtl_WrongArgs(ip, "ffi_load libraryPath");
    if (!isCString(objv[1])) return Xtl_SetError(ip, "embedded NUL in library path");
    if (!ip->ffiState) {
        ip->ffiState = dt_calloc(1, sizeof(*ip->ffiState));
        if (!ip->ffiState) return Xtl_SetError(ip, "out of memory");
        ip->ffiState->nextHandle = 1;
    }
    if (ip->ffiState->nextHandle == ULONG_MAX) return Xtl_SetError(ip, "FFI handle limit");
    char err[512] = {0};
    void *lib = Xtl_DynaloOpen(objv[1]->bytes, err, sizeof(err));
    if (!lib) return Xtl_SetError(ip, "could not load library \"%s\": %s", objv[1]->bytes, err[0] ? err : "unknown error");

    FfiHandle *h = (FfiHandle *)dt_calloc(1, sizeof(*h));
    if (!h) {
        Xtl_DynaloClose(lib);
        return Xtl_SetError(ip, "out of memory");
    }
    h->token = makeToken("ffi", ip->ffiState->nextHandle++);
    if (!h->token) {
        dt_free(h);
        Xtl_DynaloClose(lib);
        return Xtl_SetError(ip, "out of memory");
    }
    h->lib = lib;
    h->next = ip->ffiState->handles;
    ip->ffiState->handles = h;
    Xtl_SetResultStr(ip, h->token);
    return XTL_OK;
}

static int ffiUnloadCmd(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const objv[]) {
    (void)cd;
    if (objc != 2) return Xtl_WrongArgs(ip, "ffi_unload handle");
    if (!isCString(objv[1]) || !ip->ffiState)
        return Xtl_SetError(ip, "invalid FFI handle");
    FfiHandle **slot = &ip->ffiState->handles;
    while (*slot) {
        FfiHandle *h = *slot;
        if (strcmp(h->token, objv[1]->bytes) == 0) {
            if (h->pinned || h->active)
                return Xtl_SetError(ip, "cannot unload active or initialized library");
            *slot = h->next;
            freeHandle(h);
            Xtl_ResetResult(ip);
            return XTL_OK;
        }
        slot = &h->next;
    }
    return Xtl_SetError(ip, "invalid FFI handle \"%s\"", objv[1]->bytes);
}

static int parsePointer(const char *s, void **out) {
    if (!s || strncmp(s, "0x", 2) != 0 || !s[2]) return 0;
    for (const char *p = s + 2; *p; ++p)
        if (!strchr("0123456789abcdefABCDEF", *p)) return 0;
    char *end = NULL;
    errno = 0;
    unsigned long long v = strtoull(s + 2, &end, 16);
    if (errno == ERANGE || !end || *end != '\0' || v > UINTPTR_MAX) return 0;
    *out = (void *)(uintptr_t)v;
    return 1;
}

static int ffiSymbolCmd(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const objv[]) {
    (void)cd;
    if (objc != 3) return Xtl_WrongArgs(ip, "ffi_symbol handle symbolName");
    if (!isCString(objv[1]) || !isCString(objv[2]))
        return Xtl_SetError(ip, "embedded NUL in FFI handle or symbol");
    FfiHandle *h = findHandle(ip, objv[1]->bytes);
    if (!h) return Xtl_SetError(ip, "invalid FFI handle \"%s\"", objv[1]->bytes);
    char err[512] = {0};
    void *sym = Xtl_DynaloSymbol(h->lib, objv[2]->bytes, err, sizeof(err));
    if (!sym) return Xtl_SetError(ip, "could not resolve symbol \"%s\": %s", objv[2]->bytes, err[0] ? err : "unknown error");
    FfiSymbol *entry = h->symbols;
    while (entry && entry->address != sym) entry = entry->next;
    if (!entry) {
        entry = dt_malloc(sizeof(*entry));
        if (!entry) return Xtl_SetError(ip, "out of memory");
        entry->address = sym;
        entry->next = h->symbols;
        h->symbols = entry;
    }
    char buf[64];
    snprintf(buf, sizeof(buf), "0x%llx", (unsigned long long)(uintptr_t)sym);
    Xtl_SetResultStr(ip, buf);
    return XTL_OK;
}

static int pushArg(Xtl_Interp *ip, DCCallVM *vm, char type, Xtl_Obj *obj) {
    int i = 0;
    Tcl_WideInt wide = 0;
    double d = 0.0;
    void *p = NULL;
    switch (type) {
    case 'i':
        if (Tcl_GetIntFromObj(ip, obj, &i) != XTL_OK) return XTL_ERROR;
        dcArgInt(vm, i);
        return XTL_OK;
    case 'l':
        if (Tcl_GetWideIntFromObj(ip, obj, &wide) != XTL_OK) return XTL_ERROR;
        dcArgLongLong(vm, (DClonglong)wide);
        return XTL_OK;
    case 'c': case 'h': case 'b':
        if (Tcl_GetIntFromObj(ip, obj, &i) != XTL_OK) return XTL_ERROR;
        if (type == 'c' && (i < SCHAR_MIN || i > SCHAR_MAX))
            return Xtl_SetError(ip, "FFI char argument out of range");
        if (type == 'h' && (i < SHRT_MIN || i > SHRT_MAX))
            return Xtl_SetError(ip, "FFI short argument out of range");
        if (type == 'b' && i != 0 && i != 1)
            return Xtl_SetError(ip, "FFI boolean argument must be 0 or 1");
        if (type == 'c') dcArgChar(vm, (DCchar)i);
        else if (type == 'h') dcArgShort(vm, (DCshort)i);
        else dcArgBool(vm, (DCbool)i);
        return XTL_OK;
    case 'L':
        if (Tcl_GetWideIntFromObj(ip, obj, &wide) != XTL_OK) return XTL_ERROR;
        if (wide < LONG_MIN || wide > LONG_MAX)
            return Xtl_SetError(ip, "FFI long argument out of range");
        dcArgLong(vm, (DClong)wide);
        return XTL_OK;
    case 'f':
        if (Xtl_GetDoubleFromObj(ip, obj, &d) != XTL_OK) return XTL_ERROR;
        dcArgFloat(vm, (DCfloat)d);
        return XTL_OK;
    case 'd':
        if (Xtl_GetDoubleFromObj(ip, obj, &d) != XTL_OK) return XTL_ERROR;
        dcArgDouble(vm, d);
        return XTL_OK;
    case 's':
        if (!isCString(obj)) return Xtl_SetError(ip, "embedded NUL in FFI string");
        dcArgPointer(vm, obj->bytes);
        return XTL_OK;
    case 'p':
        if (!isCString(obj) || !parsePointer(obj->bytes, &p)) return Xtl_SetError(ip, "expected pointer token, got \"%s\"", obj->bytes);
        dcArgPointer(vm, p);
        return XTL_OK;
    default:
        return Xtl_SetError(ip, "unsupported FFI argument type '%c'", type);
    }
}

static int ffiCallCmd(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const objv[]) {
    (void)cd;
    if (objc < 3) return Xtl_WrongArgs(ip, "ffi_call signature pointer ?arg ...?");
    if (!isCString(objv[1]) || !isCString(objv[2])) return Xtl_SetError(ip, "embedded NUL in FFI call");
    const char *sig = objv[1]->bytes;
    const char *colon = strchr(sig, ':');
    char ret = sig[0];
    if (!ret || !strchr("vildspcbhLf", ret) || (colon && colon != sig + 1))
        return Xtl_SetError(ip, "invalid FFI signature");
    const char *args = colon ? colon + 1 : sig + 1;
    size_t nargs = strlen(args);
    /* The dyncall VM below has a fixed 4096-byte argument buffer. */
    if (nargs > 128) return Xtl_SetError(ip, "too many FFI arguments");
    int argc = (int)nargs;
    if (objc != argc + 3) return Xtl_SetError(ip, "wrong # args for FFI signature \"%s\"", sig);
    void *fn = NULL;
    if (!parsePointer(objv[2]->bytes, &fn) || !fn) return Xtl_SetError(ip, "expected non-null pointer token");

    FfiHandle *h = findSymbol(ip, fn);
    if (!h) return Xtl_SetError(ip, "unknown or unloaded FFI symbol; use ffi_symbol");

    DCCallVM *vm = dcNewCallVM(4096);
    if (!vm) return Xtl_SetError(ip, "could not create dyncall VM");
    dcMode(vm, DC_CALL_C_DEFAULT);
    dcReset(vm);
    for (int i = 0; i < argc; i++) {
        if (pushArg(ip, vm, args[i], objv[i + 3]) != XTL_OK) {
            dcFree(vm);
            return XTL_ERROR;
        }
    }

    char buf[128];
    int result = XTL_OK;
    ++h->active;
    switch (ret) {
    case 'v':
        dcCallVoid(vm, fn);
        Xtl_ResetResult(ip);
        break;
    case 'i': case 'c': case 'h': case 'b': case 'L': {
        long value = ret == 'i' ? (long)dcCallInt(vm, fn) :
                     ret == 'c' ? (long)dcCallChar(vm, fn) :
                     ret == 'h' ? (long)dcCallShort(vm, fn) :
                     ret == 'b' ? (long)dcCallBool(vm, fn) : dcCallLong(vm, fn);
        Xtl_Obj *o = Xtl_NewIntObj(value);
        if (!o) result = Xtl_SetError(ip, "out of memory");
        else { Xtl_SetObjResult(ip, o); Xtl_DecrRefCount(o); }
        break;
    }
    case 'l': {
        Tcl_Obj *o = Tcl_NewWideIntObj((Tcl_WideInt)dcCallLongLong(vm, fn));
        if (!o) result = Xtl_SetError(ip, "out of memory");
        else Tcl_SetObjResult(ip, o);
        break;
    }
    case 'd': case 'f': {
        Xtl_Obj *o = Xtl_NewDoubleObj(ret == 'd' ? dcCallDouble(vm, fn) : (double)dcCallFloat(vm, fn));
        if (!o) result = Xtl_SetError(ip, "out of memory");
        else { Xtl_SetObjResult(ip, o); Xtl_DecrRefCount(o); }
        break;
    }
    case 's': {
        const char *s = (const char *)dcCallPointer(vm, fn);
        Xtl_SetResultStr(ip, s ? s : "");
        break;
    }
    case 'p': {
        void *p = dcCallPointer(vm, fn);
        snprintf(buf, sizeof(buf), "0x%llx", (unsigned long long)(uintptr_t)p);
        Xtl_SetResultStr(ip, buf);
        break;
    }
    default:
        result = Xtl_SetError(ip, "unsupported FFI return type '%c'", ret);
    }
    --h->active;
    dcFree(vm);
    return result;
}

/* Tcl source extensions conventionally export Foo_Init for package "foo".
 * Preserve support for callers that supply the explicit *_Init symbol. */
static char *initializerName(Xtl_Interp *ip, int objc, Xtl_Obj *const *objv) {
    if (!isCString(objv[1]) || (objc == 3 && !isCString(objv[2]))) {
        Xtl_SetError(ip, "embedded NUL in library or initializer name");
        return NULL;
    }
    const char *name = objc == 3 ? objv[2]->bytes : "";
    size_t n = strlen(name);
    if (n >= 5 && !strcmp(name + n - 5, "_Init")) return dt_strdup(name);
    if (!n) {
        name = objv[1]->bytes;
        for (const char *p = name; *p; ++p)
            if (*p == '/' || *p == '\\') name = p + 1;
        if (!strncmp(name, "lib", 3)) name += 3;
        n = 0;
        while (isalpha((unsigned char)name[n]) || name[n] == '_') ++n;
    }
    if (!n || n > 1024) { Xtl_SetError(ip, "cannot infer package initializer"); return NULL; }
    for (size_t i = 0; i < n; ++i) {
        unsigned char c = (unsigned char)name[i];
        if (!isalnum(c) && c != '_') {
            Xtl_SetError(ip, "invalid package initializer name");
            return NULL;
        }
    }
    char *symbol = dt_malloc(n + 6);
    if (!symbol) { Xtl_SetError(ip, "out of memory"); return NULL; }
    for (size_t i = 0; i < n; ++i)
        symbol[i] = (char)(i ? tolower((unsigned char)name[i]) : toupper((unsigned char)name[i]));
    memcpy(symbol + n, "_Init", 6);
    return symbol;
}

static int loadCmd(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const objv[]) {
    (void)cd;
    if (objc != 2 && objc != 3) return Xtl_WrongArgs(ip, "load libraryPath ?packageName?");
    char *initializer = initializerName(ip, objc, objv);
    if (!initializer) return XTL_ERROR;
    int rc = ffiLoadCmd(NULL, ip, 2, objv);
    if (rc != XTL_OK) { dt_free(initializer); return rc; }
    FfiHandle *h = ip->ffiState->handles;
    char err[512] = {0};
    void *sym = Xtl_DynaloSymbol(h->lib, initializer, err, sizeof(err));
    if (!sym) {
        ip->ffiState->handles = h->next;
        freeHandle(h);
        rc = Xtl_SetError(ip, "could not resolve load initializer \"%s\": %s", initializer,
                          err[0] ? err : "unknown error");
        dt_free(initializer);
        return rc;
    }
    dt_free(initializer);
    for (FfiHandle *prior = h->next; prior; prior = prior->next) {
        if (prior->lib != h->lib || prior->initializer != sym) continue;
        if (prior->initialized || prior->active) {
            ip->ffiState->handles = h->next;
            freeHandle(h);
            if (prior->active) return Xtl_SetError(ip, "recursive native extension initialization");
            Xtl_ResetResult(ip);
            return XTL_OK;
        }
    }
    DCCallVM *vm = dcNewCallVM(4096);
    if (!vm) {
        ip->ffiState->handles = h->next;
        freeHandle(h);
        return Xtl_SetError(ip, "could not create dyncall VM");
    }
    dcMode(vm, DC_CALL_C_DEFAULT);
    dcReset(vm);
    dcArgPointer(vm, ip);
    /* Even failed initializers may leave registered functions or object types.
     * Keep the mapping alive for the process rather than risking stale code. */
    h->pinned = 1;
    h->initializer = sym;
    ++h->active;
    int initRc = dcCallInt(vm, sym);
    --h->active;
    dcFree(vm);
    if (initRc != XTL_OK) return initRc;
    h->initialized = 1;
    Xtl_ResetResult(ip);
    return XTL_OK;
}

static int ffiInit(Xtl_Interp *ip) {
    Xtl_CreateObjCommand(ip, "load", loadCmd, NULL, NULL);
    Xtl_CreateObjCommand(ip, "ffi_load", ffiLoadCmd, NULL, NULL);
    Xtl_CreateObjCommand(ip, "ffi_unload", ffiUnloadCmd, NULL, NULL);
    Xtl_CreateObjCommand(ip, "ffi_symbol", ffiSymbolCmd, NULL, NULL);
    Xtl_CreateObjCommand(ip, "ffi_call", ffiCallCmd, NULL, NULL);
    return XTL_OK;
}

void Xtl_RegisterBuiltins(Xtl_Interp *ip) {
    Xtl_RegisterBuiltins_Base(ip);
    (void)ffiInit(ip);
}
