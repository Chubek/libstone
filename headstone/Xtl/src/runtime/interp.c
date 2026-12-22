#include "scope.h"
#include "../frontend/syntax.h"
#include <stdlib.h>
#include <string.h>
#include <limits.h>

void Xtl_PackageDiscoveryInit(Xtl_Interp *ip);

#ifdef XTL_HAS_MILLSTONE_GRAPH
int Xtl_MillstoneGraphInit(Xtl_Interp *);
#endif

Xtl_Interp *Xtl_CreateInterp(void){
    Xtl_Interp *ip=(Xtl_Interp*)dt_calloc(1,sizeof(*ip));
    if(!ip) return NULL;
    if(Xtl_NsInit(ip) != XTL_OK){ dt_free(ip); return NULL; }
    ip->recursionLimit = 1000;
    ip->result=Xtl_NewStringObj("",0);
    if (!ip->result) {
        Xtl_NsFree(ip->globalNs);
        dt_free(ip);
        return NULL;
    }
    Xtl_RegisterBuiltins(ip);
    Xtl_TclPackageInit(ip);
    extern int Xtl_ProtocolInit(Xtl_Interp *);
    if (Xtl_AliasInit(ip) != XTL_OK || Xtl_CoroutineInit(ip) != XTL_OK || Xtl_ProcJitInit(ip) != XTL_OK || Xtl_ProtocolInit(ip) != XTL_OK) { Xtl_DeleteInterp(ip); return NULL; }
    extern int Xtl_ScriptDslInit(Xtl_Interp *);
    if (Xtl_ScriptDslInit(ip) != XTL_OK) { Xtl_DeleteInterp(ip); return NULL; }
    Xtl_PackageDiscoveryInit(ip);
#ifdef XTL_HAS_MILLSTONE_GRAPH
    if (Xtl_MillstoneGraphInit(ip) != XTL_OK) { Xtl_DeleteInterp(ip); return NULL; }
#endif
    return ip;
}
static void DeleteInterpStorage(void *data) {
    Xtl_Interp *ip = data;
    Xtl_TclDeleteAssocData(ip);
    while (ip->frame) Xtl_PopFrame(ip);
    if(ip->globalNs) Xtl_NsFree(ip->globalNs);
    Xtl_FreeRetiredNamespaces(ip);
    Xtl_TclPackageFree(ip);
    if(ip->result) Xtl_DecrRefCount(ip->result);
    Xtl_DecrRefCount(ip->returnOptions);
    Xtl_DecrRefCount(ip->scriptFile);
    Xtl_ClearErrorState(ip);
    Xtl_ProfileReset(ip);
#ifdef XTL_HAS_FFI
    extern void Xtl_FfiFree(Xtl_Interp *);
    Xtl_FfiFree(ip);
#endif
    dt_free(ip);
}

void Xtl_DeleteInterp(Xtl_Interp *ip) {
    if (!ip || ip->deleted) return;
    Tcl_Preserve(ip);
    ip->deleted = 1;
    Xtl_CoroutineShutdown(ip);
    Tcl_EventuallyFree(ip, DeleteInterpStorage);
    Tcl_Release(ip);
}

int Xtl_EvalBegin(Xtl_Interp *ip) {
    if (ip->deleted) return Xtl_SetError(ip, "attempt to evaluate in a deleted interpreter");
    if (ip->evalDepth >= ip->recursionLimit)
        return Xtl_SetError(ip, "too many nested evaluations (infinite loop?)");
    Tcl_Preserve(ip);
    ip->evalDepth++;
    Tcl_ResetResult(ip);
    return XTL_OK;
}

int Xtl_EvalEnd(Xtl_Interp *ip, int code) {
    ip->evalDepth--;
    Tcl_Release(ip);
    return code;
}

int Xtl_Eval(Xtl_Interp *ip,const char *script){ return Xtl_EvalEx(ip,script,-1,0); }
int Xtl_EvalEx(Xtl_Interp *ip,const char *script,int len,int flags){
    (void)flags;
    if (!ip) return XTL_ERROR;
    if (!script) { script = ""; len = 0; }
    size_t size = len < 0 ? strlen(script) : (size_t)len;
    if (size > INT_MAX) return Xtl_SetError(ip, "script exceeds Xtl's maximum size");
    /* EvalBegin resets the result. Commands may also replace objects backing
     * the input buffer. Snapshot before either can invalidate borrowed bytes. */
    char *copy = dt_malloc(size + 1);
    if (!copy) return Xtl_SetError(ip, "out of memory");
    memcpy(copy, script, size);
    copy[size] = '\0';
    int status = Xtl_EvalText(ip, copy, size, 1);
    dt_free(copy);
    return status;
}
int Xtl_EvalObjEx(Xtl_Interp *ip, Xtl_Obj *obj, int flags) {
    if (!obj) return XTL_OK;
    Xtl_IncrRefCount(obj);
    int length;
    const char *script = Xtl_GetStringFromObj(obj, &length);
    int status = Xtl_EvalEx(ip, script, length, flags);
    Xtl_DecrRefCount(obj);
    return status;
}
