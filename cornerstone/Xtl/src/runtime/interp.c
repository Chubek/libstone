#include "scope.h"
#include "../frontend/syntax.h"
#include <stdlib.h>
#include <string.h>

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
    dt_free(ip);
}

void Xtl_DeleteInterp(Xtl_Interp *ip) {
    if (!ip || ip->deleted) return;
    ip->deleted = 1;
    Tcl_EventuallyFree(ip, DeleteInterpStorage);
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
    return Xtl_EvalText(ip, script, len < 0 ? strlen(script) : (size_t)len, 1);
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
