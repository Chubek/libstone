#include "internal.h"
#include <dyncall.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void *Xtl_DynaloOpen(const char *path, char *err, unsigned long errsz);
void *Xtl_DynaloSymbol(void *handle, const char *name, char *err, unsigned long errsz);
void Xtl_DynaloClose(void *handle);
void Xtl_RegisterBuiltins_Base(Xtl_Interp *ip);

typedef struct FfiHandle {
    char *token;
    void *lib;
    struct FfiHandle *next;
} FfiHandle;

static FfiHandle *g_handles;
static unsigned long g_nextHandle = 1;

static FfiHandle *findHandle(const char *token) {
    for (FfiHandle *h = g_handles; h; h = h->next) {
        if (strcmp(h->token, token) == 0) return h;
    }
    return NULL;
}

static char *makeToken(const char *prefix, unsigned long id) {
    char buf[64];
    snprintf(buf, sizeof(buf), "%s%lu", prefix, id);
    return dt_strdup(buf);
}

static int ffiLoadCmd(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const objv[]) {
    (void)cd;
    if (objc != 2) return Xtl_WrongArgs(ip, "ffi_load libraryPath");
    char err[512] = {0};
    void *lib = Xtl_DynaloOpen(objv[1]->bytes, err, sizeof(err));
    if (!lib) return Xtl_SetError(ip, "could not load library \"%s\": %s", objv[1]->bytes, err[0] ? err : "unknown error");

    FfiHandle *h = (FfiHandle *)dt_calloc(1, sizeof(*h));
    if (!h) {
        Xtl_DynaloClose(lib);
        return Xtl_SetError(ip, "out of memory");
    }
    h->token = makeToken("ffi", g_nextHandle++);
    if (!h->token) {
        dt_free(h);
        Xtl_DynaloClose(lib);
        return Xtl_SetError(ip, "out of memory");
    }
    h->lib = lib;
    h->next = g_handles;
    g_handles = h;
    Xtl_SetResultStr(ip, h->token);
    return XTL_OK;
}

static int ffiUnloadCmd(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const objv[]) {
    (void)cd;
    if (objc != 2) return Xtl_WrongArgs(ip, "ffi_unload handle");
    FfiHandle **slot = &g_handles;
    while (*slot) {
        FfiHandle *h = *slot;
        if (strcmp(h->token, objv[1]->bytes) == 0) {
            *slot = h->next;
            Xtl_DynaloClose(h->lib);
            dt_free(h->token);
            dt_free(h);
            Xtl_ResetResult(ip);
            return XTL_OK;
        }
        slot = &h->next;
    }
    return Xtl_SetError(ip, "invalid FFI handle \"%s\"", objv[1]->bytes);
}

static int parsePointer(const char *s, void **out) {
    if (!s || strncmp(s, "0x", 2) != 0) return 0;
    char *end = NULL;
    uintptr_t v = (uintptr_t)strtoull(s + 2, &end, 16);
    if (!end || *end != '\0') return 0;
    *out = (void *)v;
    return 1;
}

static int ffiSymbolCmd(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const objv[]) {
    (void)cd;
    if (objc != 3) return Xtl_WrongArgs(ip, "ffi_symbol handle symbolName");
    FfiHandle *h = findHandle(objv[1]->bytes);
    if (!h) return Xtl_SetError(ip, "invalid FFI handle \"%s\"", objv[1]->bytes);
    char err[512] = {0};
    void *sym = Xtl_DynaloSymbol(h->lib, objv[2]->bytes, err, sizeof(err));
    if (!sym) return Xtl_SetError(ip, "could not resolve symbol \"%s\": %s", objv[2]->bytes, err[0] ? err : "unknown error");
    char buf[64];
    snprintf(buf, sizeof(buf), "0x%llx", (unsigned long long)(uintptr_t)sym);
    Xtl_SetResultStr(ip, buf);
    return XTL_OK;
}

static int pushArg(Xtl_Interp *ip, DCCallVM *vm, char type, Xtl_Obj *obj) {
    long i = 0;
    double d = 0.0;
    void *p = NULL;
    switch (type) {
    case 'i':
        if (Xtl_GetIntFromObj(ip, obj, &i) != XTL_OK) return XTL_ERROR;
        dcArgInt(vm, (int)i);
        return XTL_OK;
    case 'l':
        if (Xtl_GetIntFromObj(ip, obj, &i) != XTL_OK) return XTL_ERROR;
        dcArgLongLong(vm, (DClonglong)i);
        return XTL_OK;
    case 'd':
        if (Xtl_GetDoubleFromObj(ip, obj, &d) != XTL_OK) return XTL_ERROR;
        dcArgDouble(vm, d);
        return XTL_OK;
    case 's':
        dcArgPointer(vm, obj->bytes);
        return XTL_OK;
    case 'p':
        if (!parsePointer(obj->bytes, &p)) return Xtl_SetError(ip, "expected pointer token, got \"%s\"", obj->bytes);
        dcArgPointer(vm, p);
        return XTL_OK;
    default:
        return Xtl_SetError(ip, "unsupported FFI argument type '%c'", type);
    }
}

static int ffiCallCmd(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const objv[]) {
    (void)cd;
    if (objc < 3) return Xtl_WrongArgs(ip, "ffi_call signature pointer ?arg ...?");
    const char *sig = objv[1]->bytes;
    const char *colon = strchr(sig, ':');
    char ret = sig[0];
    const char *args = colon ? colon + 1 : sig + 1;
    int argc = (int)strlen(args);
    if (objc != argc + 3) return Xtl_SetError(ip, "wrong # args for FFI signature \"%s\"", sig);
    void *fn = NULL;
    if (!parsePointer(objv[2]->bytes, &fn)) return Xtl_SetError(ip, "expected pointer token, got \"%s\"", objv[2]->bytes);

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
    switch (ret) {
    case 'v':
        dcCallVoid(vm, fn);
        Xtl_ResetResult(ip);
        break;
    case 'i':
        { Xtl_Obj *o = Xtl_NewIntObj((long)dcCallInt(vm, fn)); Xtl_SetObjResult(ip, o); Xtl_DecrRefCount(o); }
        break;
    case 'l':
        { Xtl_Obj *o = Xtl_NewIntObj((long)dcCallLongLong(vm, fn)); Xtl_SetObjResult(ip, o); Xtl_DecrRefCount(o); }
        break;
    case 'd':
        { Xtl_Obj *o = Xtl_NewDoubleObj(dcCallDouble(vm, fn)); Xtl_SetObjResult(ip, o); Xtl_DecrRefCount(o); }
        break;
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
        dcFree(vm);
        return Xtl_SetError(ip, "unsupported FFI return type '%c'", ret);
    }
    dcFree(vm);
    return XTL_OK;
}

static int loadCmd(void *cd, Xtl_Interp *ip, int objc, Xtl_Obj *const objv[]) {
    (void)cd;
    if (objc != 2 && objc != 3) return Xtl_WrongArgs(ip, "load libraryPath ?initSymbol?");
    int rc = ffiLoadCmd(NULL, ip, 2, objv);
    if (rc != XTL_OK || objc == 2) return rc;

    const char *handle = Xtl_GetStringResult(ip);
    FfiHandle *h = findHandle(handle);
    if (!h) return Xtl_SetError(ip, "internal FFI handle lookup failed");
    char err[512] = {0};
    void *sym = Xtl_DynaloSymbol(h->lib, objv[2]->bytes, err, sizeof(err));
    if (!sym) return Xtl_SetError(ip, "could not resolve load initializer \"%s\": %s", objv[2]->bytes, err[0] ? err : "unknown error");

    DCCallVM *vm = dcNewCallVM(4096);
    if (!vm) return Xtl_SetError(ip, "could not create dyncall VM");
    dcMode(vm, DC_CALL_C_DEFAULT);
    dcReset(vm);
    dcArgPointer(vm, ip);
    int initRc = dcCallInt(vm, sym);
    dcFree(vm);
    if (initRc != XTL_OK) return initRc;
    Xtl_SetResultStr(ip, handle);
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
