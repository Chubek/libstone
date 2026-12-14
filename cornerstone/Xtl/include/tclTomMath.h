#ifndef XTL_TCL_TOMMATH_H
#define XTL_TCL_TOMMATH_H

#include "tcl.h"
#include <tommath.h>

#ifdef __cplusplus
extern "C" {
#endif

Tcl_Obj *Tcl_NewBignumObj(mp_int *value);
void Tcl_SetBignumObj(Tcl_Obj *obj, mp_int *value);
int Tcl_GetBignumFromObj(Tcl_Interp *interp, Tcl_Obj *obj, mp_int *value);
int Tcl_TakeBignumFromObj(Tcl_Interp *interp, Tcl_Obj *obj, mp_int *value);
int Tcl_InitBignumFromDouble(Tcl_Interp *interp, double value, mp_int *result);

#ifdef __cplusplus
}
#endif

#endif
