#include "sequentir/xtl.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>
struct buffer {char *p;size_t n;int failed;};
static int append(void *ptr,const char *s,size_t n){
    struct buffer *b=(struct buffer*)ptr;char *p;
    /* Xtl's Tcl_NewStringObj currently accepts at most INT_MAX bytes. */
    if(b->failed||(n && !s)||n>(size_t)INT_MAX-b->n){b->failed=1;return 1;}
    if(!n)return 0;
    p=(char*)realloc(b->p,b->n+n+1);if(!p){b->failed=1;return 1;}
    memcpy(p+b->n,s,n);b->n+=n;p[b->n]=0;b->p=p;return 0;
}
static int invoke(ClientData data,Tcl_Interp *interp,int objc,Tcl_Obj *const *objv){
    struct buffer b={0};Tcl_Size n,m;const char *name,*input;int status;
    if(objc!=3){Tcl_SetObjResult(interp,Tcl_NewStringObj("usage: seq_native operation input",-1));return TCL_ERROR;}
    name=Tcl_GetStringFromObj(objv[1],&n);input=Tcl_GetStringFromObj(objv[2],&m);
    if((size_t)n!=strlen(name)||(size_t)m!=strlen(input)){Tcl_SetObjResult(interp,Tcl_NewStringObj("NUL in request",-1));return TCL_ERROR;}
    status=seq_invoke((seq_context*)data,name,input,append,&b);
    if(status)Tcl_SetObjResult(interp,Tcl_NewStringObj(seq_error((seq_context*)data),-1));
    else if(b.failed){status=1;Tcl_SetObjResult(interp,Tcl_NewStringObj("SequentIR output collection failed",-1));}
    else Tcl_SetObjResult(interp,Tcl_NewStringObj(b.p?b.p:"",(Tcl_Size)b.n));
    free(b.p);return status?TCL_ERROR:TCL_OK;
}
int seq_xtl_install(Tcl_Interp *interp,seq_context *context){
    if(!interp||!context)return TCL_ERROR;
    return Tcl_CreateObjCommand(interp,"seq_native",invoke,context,NULL)?TCL_OK:TCL_ERROR;
}
