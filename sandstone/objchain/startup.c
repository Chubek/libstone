#include "objchain.h"
#include "objchain_api.h"
#include "objchain_plugin.h"
#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

static int usage(FILE *f) {
    fputs("usage: objchain identify INPUT\n"
          "       objchain dump|to-sexp INPUT.o\n"
          "       objchain source IMAGE ADDRESS\n"
          "       objchain from-sexp INPUT.sexp OUTPUT.o\n"
          "       objchain spec INPUT.txl OUTPUT.o\n"
          "       objchain link-spec PLAN.txl OUTPUT\n"
          "       objchain link-script SCRIPT.ld OUTPUT\n"
          "       objchain link-rel OUTPUT.o INPUT.o...\n"
          "       objchain link-static ENTRY OUTPUT INPUT.o...\n"
          "       objchain link-static-gc ENTRY OUTPUT INPUT.o...\n"
          "       objchain link-plugin PLUGIN MODE ENTRY|- OUTPUT INPUT... [-- TOOL OPTIONS...]\n"
          "       objchain kernel-ld PLUGIN -o OUTPUT [LD-ARGS...]\n"
          "       objchain link-dynamic ENTRY|- OUTPUT OBJECT... [-- NEEDED...]\n"
          "       objchain emit-text elf32|macho64|coff64 SYMBOL RAW OUTPUT\n"
          "       objchain host-link TOOL [TOOL-ARGS...]\n",f);
    return 2;
}

static int source(const char *path, const char *text, OcError *error) {
    int base = 10;
    if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
        if (!isxdigit((unsigned char)text[2]))
            return oc_error(error, "invalid ELF virtual address: %s", text);
        base = 16;
    } else if (text[0] < '0' || text[0] > '9') {
        return oc_error(error, "invalid ELF virtual address: %s", text);
    }
    char *end;
    errno = 0;
    uintmax_t value = strtoumax(text, &end, base);
    if (errno || *end || value > UINT64_MAX)
        return oc_error(error, "invalid ELF virtual address: %s", text);
    ObjChainSourceLocation location;
    ObjChainError diagnostic;
    if (objchain_lookup_source(path, (uint64_t)value, &location, &diagnostic))
        return oc_error(error, "%s", diagnostic.message);
    if (printf("%s:%u:%u\n", location.file, location.line, location.column) < 0 || fflush(stdout))
        return oc_error(error, "could not write output");
    return 0;
}

static int kernel_ld(const char *plugin, char *const *argv, size_t count, OcError *error) {
    if (count == 1 && (!strcmp(argv[0], "--version") || !strcmp(argv[0], "-v"))) {
        return puts("ObjChain native Linux kernel linker (AMD64)") == EOF
                   ? oc_error(error, "could not write version") : 0;
    }

    const char **options = calloc(count + 1, sizeof *options);
    if (!options) return oc_error(error, "out of memory");
    const char *output = NULL;
    size_t kept = 0;
    int operands = 0, rc = -1;
    for (size_t i = 0; i < count; ++i) {
        const char *arg = argv[i];
        if (!operands && (!strcmp(arg, "-o") || !strcmp(arg, "--output"))) {
            if (i + 1 == count || !*argv[i + 1]) {
                oc_error(error, "missing filename after %s", arg);
                goto done;
            }
            output = argv[++i];
        } else if (!operands && !strncmp(arg, "--output=", 9)) {
            output = arg + 9;
        } else if (!operands && !strncmp(arg, "-o", 2) && strcmp(arg, "-omagic") &&
                   strncmp(arg, "-oformat", 8) && strncmp(arg, "-orphan-handling", 16)) {
            output = arg + 2;
        } else {
            options[kept++] = arg;
            if (!strcmp(arg, "--"))
                operands = 1;
            if (!operands && i + 1 < count &&
                (!strcmp(arg, "-T") || !strcmp(arg, "--script") ||
                 !strcmp(arg, "-e") || !strcmp(arg, "--entry") ||
                 !strcmp(arg, "-u") || !strcmp(arg, "--undefined") ||
                 !strcmp(arg, "-m") || !strcmp(arg, "-z") ||
                 !strcmp(arg, "-Map") || !strcmp(arg, "--orphan-handling")))
                options[kept++] = argv[++i];
        }
    }
    if (!output || !*output) {
        oc_error(error, "kernel links require an output path (-o OUTPUT)");
        goto done;
    }

    ObjChainError diagnostic;
    rc = objchain_plugin_link(plugin, OBJCHAIN_LINK_EXEC, NULL, output,
                              NULL, 0, options, kept, &diagnostic);
    if (rc) oc_error(error, "%s", diagnostic.message);
done:
    free(options);
    return rc;
}

int main(int argc,char **argv) {
    if(argc==2 && !strcmp(argv[1],"--help")) { usage(stdout); return 0; }
    if(argc<2) return usage(stderr);
    OcObject o={0}; OcError e={0};
    const char *cmd=argv[1]; int rc=0;
    if(!strcmp(cmd,"identify") && argc==3) {
        OcBytes data={0};
        rc=oc_read(argv[2],&data,&e);
        if(!rc) {
            const char *target=oc_identify(data.p,data.n);
            if(!target) rc=oc_error(&e,"%s: unrecognized or unsupported object target",argv[2]);
            else if(puts(target)==EOF || fflush(stdout)) rc=oc_error(&e,"could not write output");
        }
        free(data.p);
    } else if(!strcmp(cmd,"source") && argc==4) {
        rc=source(argv[2],argv[3],&e);
    } else if((!strcmp(cmd,"dump") || !strcmp(cmd,"to-sexp")) && argc==3) {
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
    } else if(!strcmp(cmd,"link-script") && argc==4) {
        rc=oc_link_script(argv[2],argv[3],&e);
    } else if(!strcmp(cmd,"link-rel") && argc>=4) {
        rc=oc_partial(argv[2],(const char *const *)(argv+3),(size_t)(argc-3),&e);
    } else if(!strcmp(cmd,"emit-text") && argc==6) {
        rc=oc_text_object(argv[2],argv[3],argv[4],argv[5],&e);
    } else if(!strcmp(cmd,"link-dynamic") && argc>=5) {
        rc=oc_dynamic(argv[3],argv[2],argc-4,argv+4,&e);
    } else if(!strcmp(cmd,"link-static") && argc>=5) {
        rc=oc_static(argv[3],argv[2],(const char *const *)(argv+4),(size_t)(argc-4),&e);
    } else if(!strcmp(cmd,"link-static-gc") && argc>=5) {
        ObjChainStaticOptions opt={.gc_sections=1};
        ObjChainError err;
        rc=objchain_link_static_ex(argv[3],argv[2],(const char *const *)(argv+4),(size_t)(argc-4),&opt,&err);
        if(rc) oc_error(&e,"%s",err.message);
    } else if(!strcmp(cmd,"link-plugin") && argc>=7) {
        ObjChainLinkMode mode=0;
        if(!strcmp(argv[3],"rel")) mode=OBJCHAIN_LINK_REL;
        else if(!strcmp(argv[3],"static")) mode=OBJCHAIN_LINK_STATIC;
        else if(!strcmp(argv[3],"shared")) mode=OBJCHAIN_LINK_SHARED;
        else if(!strcmp(argv[3],"pie")) mode=OBJCHAIN_LINK_PIE;
        else if(!strcmp(argv[3],"exec")) mode=OBJCHAIN_LINK_EXEC;
        int split=6;
        while(split<argc && strcmp(argv[split],"--")) ++split;
        ObjChainError error;
        rc=objchain_plugin_link(argv[2],mode,strcmp(argv[4],"-")?argv[4]:NULL,argv[5],
            (const char *const *)(argv+6),(size_t)(split-6),
            split<argc?(const char *const *)(argv+split+1):NULL,
            split<argc?(size_t)(argc-split-1):0,&error);
        if(rc) oc_error(&e,"%s",error.message);
    } else if(!strcmp(cmd,"kernel-ld") && argc>=4) {
        rc=kernel_ld(argv[2],argv+3,(size_t)(argc-3),&e);
    } else if(!strcmp(cmd,"host-link") && argc>=3) {
        rc=oc_host_link(argv[2],argv+2,&e);
    } else {
        if(!strcmp(cmd,"identify") || !strcmp(cmd,"dump") || !strcmp(cmd,"to-sexp") ||
           !strcmp(cmd,"source") ||
           !strcmp(cmd,"from-sexp") || !strcmp(cmd,"spec") ||
           !strcmp(cmd,"link-spec") || !strcmp(cmd,"link-script") || !strcmp(cmd,"link-rel") ||
           !strcmp(cmd,"link-static") || !strcmp(cmd,"link-static-gc") || !strcmp(cmd,"link-plugin") ||
           !strcmp(cmd,"kernel-ld") || !strcmp(cmd,"host-link"))
            fprintf(stderr,"objchain: wrong number of arguments for '%s'\n",cmd);
        else
            fprintf(stderr,"objchain: unknown command '%s'\n",cmd);
        return usage(stderr);
    }
    oc_free(&o);
    if(rc) fprintf(stderr,"objchain: %s\n",e.text[0]?e.text:"operation failed");
    return rc?1:0;
}
