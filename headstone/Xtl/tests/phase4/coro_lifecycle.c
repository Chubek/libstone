#include "tcl.h"
#include <stdio.h>
#include <string.h>
int main(void) {
    for(int i=0;i<32;i++) {
        Tcl_Interp *ip=Tcl_CreateInterp();
        if(!ip)return 1;
        if(Tcl_Eval(ip,"proc suspend {} {yield [list a b]; error cancelled}; coroutine c suspend")!=TCL_OK ||
           strcmp(Tcl_GetStringResult(ip),"a b")) {
            fprintf(stderr,"creation failed: %s\n",Tcl_GetStringResult(ip));return 2;
        }
        /* A suspended evaluation owns preserves; interp deletion must
         * resume cancellation and release them without abandoning the stack. */
        Tcl_DeleteInterp(ip);
    }
    return 0;
}
