/* Reference compatibility executable. Use the upstream ABI, not Xtl's
 * different object layout or stand-in stubs. */
#include <stdio.h>
#ifdef _WIN32
#define UNICODE 1
#include <wchar.h>
#endif
#include <tcl.h>
#if TCL_MAJOR_VERSION != 9 || TCL_MINOR_VERSION != 1
#error "xtlsh-tcl91 requires real Tcl 9.1 development headers"
#endif
static int init_failed(Tcl_Interp *ip) {
    fprintf(stderr,"xtlsh-tcl91: %s\n",Tcl_GetStringResult(ip));
    Tcl_Exit(1);
    return TCL_ERROR;
}
static int app_init(Tcl_Interp *ip) {
    int major=0,minor=0;
    Tcl_GetVersion(&major,&minor,NULL,NULL);
    if(major!=9 || minor!=1) {
        Tcl_SetObjResult(ip,Tcl_NewStringObj("xtlsh-tcl91 requires a Tcl 9.1 runtime",-1));
        return init_failed(ip);
    }
    if(Tcl_Init(ip)!=TCL_OK)return init_failed(ip);
    if(!Tcl_PkgRequire(ip,"TclOO",NULL,0))return init_failed(ip);
    return Tcl_PkgProvide(ip,"xtl::reference-runtime","1.0");
}
#ifdef _WIN32
int wmain(int argc,wchar_t **argv) {
    unsigned short **wide=(unsigned short**)argv;
    TclZipfs_AppHook(&argc,&wide);
    Tcl_Main(argc,wide,app_init);
#else
int main(int argc,char **argv) {
    TclZipfs_AppHook(&argc,&argv);
    Tcl_Main(argc,argv,app_init);
#endif
    return 0;
}
