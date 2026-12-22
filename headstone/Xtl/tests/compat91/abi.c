/* This module is compiled using the actual upstream 9.1 headers and linked
 * ONLY to upstream stubs. Calling TclOO here checks its binary C stubs too. */
#include <tcl.h>
#include <tclOO.h>
#if defined(_WIN32)
#define EXPORT __declspec(dllexport)
#else
#define EXPORT __attribute__((visibility("default")))
#endif
static int inspect(ClientData data,Tcl_Interp *ip,Tcl_Size objc,Tcl_Obj *const *objv) {
    (void)data;
    if(objc!=2){Tcl_WrongNumArgs(ip,1,objv,"object");return TCL_ERROR;}
    Tcl_Object object=Tcl_GetObjectFromObj(ip,objv[1]);
    if(!object)return TCL_ERROR;
    Tcl_SetObjResult(ip,Tcl_NewBooleanObj(Tcl_GetObjectAsClass(object)!=NULL));
    return TCL_OK;
}
EXPORT int Xtl91abi_Init(Tcl_Interp *ip) {
    if(!Tcl_InitStubs(ip,"9.1",0) || !Tcl_OOInitStubs(ip))return TCL_ERROR;
    Tcl_CreateObjCommand2(ip,"xtl91_isclass",inspect,NULL,NULL);
    return Tcl_PkgProvide(ip,"xtl91abi","1.0");
}
