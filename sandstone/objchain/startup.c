#include "objchain.h"
#include <string.h>

static int usage(FILE *f) {
    fputs("usage: objchain dump|to-sexp INPUT.o\n"
          "       objchain from-sexp INPUT.sexp OUTPUT.o\n"
          "       objchain spec INPUT.txl OUTPUT.o\n"
          "       objchain link-spec PLAN.txl OUTPUT\n"
          "       objchain link-rel OUTPUT.o INPUT.o...\n"
          "       objchain link-static ENTRY OUTPUT INPUT.o...\n"
          "       objchain host-link TOOL TOOL-ARGS...\n",f);
    return 2;
}
int main(int argc,char **argv) {
    if(argc==2 && !strcmp(argv[1],"--help")) { usage(stdout); return 0; }
    if(argc<3) return usage(stderr);
    OcObject o={0}; OcError e={0};
    const char *cmd=argv[1]; int rc=0;
    if((!strcmp(cmd,"dump") || !strcmp(cmd,"to-sexp")) && argc==3) {
        rc=oc_elf_read(argv[2],&o,&e);
        if(!rc) {
            rc=!strcmp(cmd,"dump")?oc_dump(stdout,&o):oc_sexp_write(stdout,&o);
            if(rc || fflush(stdout)) rc=oc_error(&e,"could not write output");
        }
    } else if((!strcmp(cmd,"from-sexp") || !strcmp(cmd,"spec")) && argc==4) {
        rc=!strcmp(cmd,"spec")?oc_spec_read(argv[2],&o,&e):oc_sexp_read(argv[2],&o,&e);
        if(!rc) rc=oc_elf_write(argv[3],&o,&e);
    } else if(!strcmp(cmd,"link-spec") && argc==4) {
        rc=oc_link_spec(argv[2],argv[3],&e);
    } else if(!strcmp(cmd,"link-rel") && argc>=4) {
        rc=oc_partial(argv[2],(const char *const *)(argv+3),(size_t)(argc-3),&e);
    } else if(!strcmp(cmd,"link-static") && argc>=5) {
        rc=oc_static(argv[3],argv[2],(const char *const *)(argv+4),(size_t)(argc-4),&e);
    } else if(!strcmp(cmd,"host-link") && argc>=4) {
        rc=oc_host_link(argv[2],argv+2,&e);
    } else return usage(stderr);
    oc_free(&o);
    if(rc) fprintf(stderr,"objchain: %s\n",e.text[0]?e.text:"operation failed");
    return rc?1:0;
}
