#include "sysml.h"
#include "interp.h"
#include "typecheck.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *read_file(const char *path) {
    FILE *f=fopen(path,"rb");
    if(!f){perror(path);return NULL;}
    size_t capacity=4096, length=0;
    char *s=xmalloc(capacity);
    for(;;) {
        size_t got=fread(s+length,1,capacity-length-1,f);
        length+=got;
        if(ferror(f)) {
            int saved=errno ? errno : EIO;
            fclose(f); free(s); errno=saved; perror(path); return NULL;
        }
        if(feof(f)) break;
        if(capacity>SIZE_MAX/2) {
            fprintf(stderr,"%s: source file too large\n",path);
            fclose(f); free(s); return NULL;
        }
        capacity*=2;
        s=xrealloc(s,capacity);
    }
    if(fclose(f)){perror(path);free(s);return NULL;}
    const char *nul=memchr(s,0,length);
    if(nul) {
        fprintf(stderr,"%s: embedded NUL at byte %zu in source\n",path,(size_t)(nul-s));
        free(s); return NULL;
    }
    s[length]=0; return s;
}
static void usage(FILE *out) {
    fputs("usage: sysml [--dump-ast|--check|--emit-c|--vm] [--] file.sysml\n"
          "  default     parse, type-check, and interpret\n"
          "  --dump-ast  print the parsed AST; do not type-check or execute\n"
          "  --check     parse and type-check; do not execute\n"
          "  --emit-c    unavailable C emitter; exit 2\n"
          "  --vm        unavailable VM; exit 2\n"
          "  --help, -h  show this help\n"
          "  --version   show the version\n"
          "Build output: ../build/sysml (relative to sysml/)\n",out);
}
int main(int argc,char **argv) {
    const char *file=NULL; enum {RUN,DUMP,CHECK,EMIT_C,VM} mode=RUN;
    int selected=0, options=1;
    for(int i=1;i<argc;++i) {
        if(options && !strcmp(argv[i],"--")) {options=0;continue;}
        if(options && (!strcmp(argv[i],"--dump-ast") || !strcmp(argv[i],"--check") ||
                       !strcmp(argv[i],"--emit-c") || !strcmp(argv[i],"--vm"))) {
            if(selected){fprintf(stderr,"sysml: select only one mode\n");return 2;}
            selected=1;
            if(!strcmp(argv[i],"--dump-ast")) mode=DUMP;
            else if(!strcmp(argv[i],"--check")) mode=CHECK;
            else if(!strcmp(argv[i],"--emit-c")) mode=EMIT_C;
            else mode=VM;
        }
        else if(options && !strcmp(argv[i],"--version")) { puts("sysml 0.1"); return 0; }
        else if(options && (!strcmp(argv[i],"--help")||!strcmp(argv[i],"-h"))) { usage(stdout); return 0; }
        else if(options && argv[i][0]=='-') { fprintf(stderr,"sysml: unknown option %s\n",argv[i]); return 2; }
        else {
            if(file){fprintf(stderr,"sysml: expected exactly one source file\n");return 2;}
            file=argv[i];
        }
    }
    if(!file){usage(stderr);return 2;}
    if(mode==EMIT_C || mode==VM) {
        fprintf(stderr,"sysml: %s backend is specified but not built in this reference\n",
                mode==EMIT_C?"C emitter":"VM");
        return 2;
    }
    char *s=read_file(file); if(!s) return 1;
    Arena a={0}; Diagnostics d; diagnostics_init(&d,&a);
    Program *p=parse_program(&a,&d,s);
    if(d.count){diagnostics_print(&d,stderr,file);arena_free(&a);free(s);return 1;}
    if(mode==DUMP){ast_dump_program(stdout,p);arena_free(&a);free(s);return 0;}
    Diagnostics warnings; diagnostics_init(&warnings,&a);
    if(!typecheck_program(p,&a,&d,&warnings)) {
        diagnostics_print(&d,stderr,file);
        arena_free(&a);free(s);return 1;
    }
    if(warnings.count) diagnostics_print(&warnings,stderr,file);
    if(mode==CHECK){arena_free(&a);free(s);return 0;}
    char err[512]; int code=0;
    int ok=interp_program(p,stdout,err,sizeof err,&code);
    if(!ok){fprintf(stderr,"%s: runtime error: %s\n",file,err);arena_free(&a);free(s);return 1;}
    arena_free(&a);free(s);return code;
}
