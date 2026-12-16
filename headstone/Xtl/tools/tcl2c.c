/* tcl2c - transpile a Tcl script to C via the Xtl C API.
 *
 * ORIGINAL Xtl tooling: the emitted C embeds the Tcl source and runs
 * it through Xtl's OWN runtime (xtl.h). This is transpilation to C
 * leveraging the Xtl C API, and `cc` turns it into a native binary:
 *
 *   tcl2c -e 'puts [expr {20+22}]' -o prog.c
 *   cc -I<xtl>/include prog.c <libxtl.a> <deps...> -o prog
 *
 * No third-party Tcl headers or libraries are referenced. `-e` takes a
 * script string; otherwise the first positional argument is a script
 * file, or stdin when absent. `--ansic` selects C89-clean output
 * (block comments, declarations first); the default is C99.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void c_escape(FILE *f, const char *s) {
    for (; *s; s++) {
        if (*s == '\\') fputs("\\\\", f);
        else if (*s == '"') fputs("\\\"", f);
        else if (*s == '\n') fputs("\\n\"\n\"", f);
        else fputc(*s, f);
    }
}

static char *read_all(FILE *f, const char *what) {
    size_t cap = 1 << 14, n = 0;
    char *buf = (char *)malloc(cap);
    size_t r;
    if (!buf) {
        fprintf(stderr, "tcl2c: out of memory reading %s\n", what);
        exit(1);
    }
    while ((r = fread(buf + n, 1, cap - n - 1, f)) > 0) {
        n += r;
        if (n + 1 >= cap) {
            cap *= 2;
            buf = (char *)realloc(buf, cap);
            if (!buf) {
                fprintf(stderr, "tcl2c: out of memory reading %s\n", what);
                exit(1);
            }
        }
    }
    buf[n] = '\0';
    return buf;
}

static void usage(const char *prog) {
    fprintf(stderr, "usage: %s [-e script | file] -o out.c [--ansic]\n", prog);
}

int main(int argc, char **argv) {
    const char *script = NULL;
    const char *outpath = NULL;
    const char *filepath = NULL;
    int ansic = 0;
    char *owned = NULL;
    FILE *out;
    int i;
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-e") == 0 && i + 1 < argc) {
            script = argv[++i];
        } else if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            outpath = argv[++i];
        } else if (strcmp(argv[i], "--ansic") == 0) {
            ansic = 1;
        } else if (argv[i][0] != '-') {
            filepath = argv[i];
        } else {
            usage(argv[0]);
            return 2;
        }
    }
    if (!outpath) {
        usage(argv[0]);
        return 2;
    }
    if (!script) {
        if (filepath) {
            FILE *f = fopen(filepath, "r");
            if (!f) {
                perror(filepath);
                return 1;
            }
            owned = read_all(f, filepath);
            fclose(f);
            script = owned;
        } else {
            owned = read_all(stdin, "<stdin>");
            script = owned;
        }
    }
    out = fopen(outpath, "w");
    if (!out) {
        perror(outpath);
        free(owned);
        return 1;
    }
    if (ansic) {
        fprintf(out, "/* Transpiled by Xtl tcl2c (ANSI C): runs the embedded\n");
        fprintf(out, "   script through Xtl's own runtime (xtl.h). */\n");
    } else {
        fprintf(out, "// Transpiled by Xtl tcl2c: runs the embedded script\n");
        fprintf(out, "// through Xtl's own runtime (xtl.h).\n");
    }
    fprintf(out, "#include <stdio.h>\n");
    fprintf(out, "#include <xtl.h>\n");
    fprintf(out, "static const char *tcl_source =\n\"");
    c_escape(out, script);
    fprintf(out, "\";\n");
    fprintf(out, "int main(int argc, char **argv)\n{\n");
    if (ansic) {
        fprintf(out, "Xtl_Interp *ip;\nint rc;\nconst char *r;\n");
        fprintf(out, "ip = Xtl_CreateInterp();\n");
        fprintf(out, "if (!ip) return 99;\n");
        fprintf(out, "rc = Xtl_Eval(ip, tcl_source);\n");
        fprintf(out, "r = Xtl_GetStringResult(ip);\n");
        fprintf(out, "if (rc == XTL_ERROR) fprintf(stderr, \"error: %%s\\n\", r ? r : \"\");\n");
        fprintf(out, "else if (r && r[0] != 0) printf(\"%%s\\n\", r);\n");
        fprintf(out, "Xtl_DeleteInterp(ip);\n");
        fprintf(out, "return rc == XTL_ERROR ? 1 : 0;\n");
    } else {
        fprintf(out, "Xtl_Interp *ip = Xtl_CreateInterp();\n");
        fprintf(out, "int rc;\nconst char *r;\n");
        fprintf(out, "if (!ip) return 99;\n");
        fprintf(out, "rc = Xtl_Eval(ip, tcl_source);\n");
        fprintf(out, "r = Xtl_GetStringResult(ip);\n");
        fprintf(out, "if (rc == XTL_ERROR) fprintf(stderr, \"error: %%s\\n\", r ? r : \"\");\n");
        fprintf(out, "else if (r && r[0] != 0) printf(\"%%s\\n\", r);\n");
        fprintf(out, "Xtl_DeleteInterp(ip);\n");
        fprintf(out, "return rc == XTL_ERROR ? 1 : 0;\n");
    }
    fprintf(out, "}\n");
    fclose(out);
    free(owned);
    return 0;
}
