#include "internal.h"

Xtl_Obj *Xtl_GetObjResult(Xtl_Interp *ip) { return ip ? ip->result : NULL; }

void Xtl_SetObjResult(Xtl_Interp *ip, Xtl_Obj *obj) {
    if (!ip) return;
    if (obj) Xtl_IncrRefCount(obj);
    if (ip->result) Xtl_DecrRefCount(ip->result);
    ip->result = obj;
}

void Xtl_ResetResult(Xtl_Interp *ip) {
    if (!ip) return;
    if (ip->result) Xtl_DecrRefCount(ip->result);
    ip->result = Xtl_NewStringObj("", 0);
}

const char *Xtl_GetStringResult(Xtl_Interp *ip) { return Xtl_GetString(ip ? ip->result : NULL); }

void Xtl_SetResultStr(Xtl_Interp *ip, const char *s) {
    if (!ip) return;
    Xtl_Obj *o = Xtl_NewStringObj(s, -1);
    if (o) {
        Xtl_SetObjResult(ip, o);
        Xtl_DecrRefCount(o);
    }
}

Xtl_Obj *Xtl_ResultInt(long v) { return Xtl_NewIntObj(v); }
Xtl_Obj *Xtl_ResultDouble(double v) { return Xtl_NewDoubleObj(v); }

int Xtl_SetError(Xtl_Interp *ip, const char *fmt, ...) {
    if (!ip) return XTL_ERROR;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(ip->errorMsg, sizeof(ip->errorMsg), fmt, ap);
    va_end(ap);
    Xtl_SetResultStr(ip, ip->errorMsg);
    return XTL_ERROR;
}

int Xtl_WrongArgs(Xtl_Interp *ip, const char *usage) {
    return Xtl_SetError(ip, "wrong # args: should be \"%s\"", usage);
}

int Xtl_GetErrorLine(Xtl_Interp *ip) { return ip ? ip->errorLine : 0; }
