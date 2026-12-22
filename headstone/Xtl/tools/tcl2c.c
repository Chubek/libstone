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
#include <limits.h>
#include <stdlib.h>
#include <string.h>

static void c_escape(FILE *f, const char *s) {
    size_t width = 0;
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (width >= 60) { fputs("\"\n\"", f); width = 0; }
        /* Fixed three-digit octal escapes are safe even before digits and
         * protect non-ASCII, controls, trigraphs, backslashes and quotes. */
        if (c < 32 || c >= 127 || c == '?' || c == '\\' || c == '"') {
            fprintf(f, "\\%03o", (unsigned)c);
            width += 4;
        } else {
            fputc(c, f);
            ++width;
        }
    }
}

static char *read_all(FILE *f, const char *what) {
    size_t cap = 4096, n = 0;
    char *buf = malloc(cap);
    if (!buf) return NULL;
    for (;;) {
        if (n == cap - 1) {
            if (cap >= (size_t)INT_MAX) goto fail;
            size_t larger = cap > (size_t)INT_MAX / 2 ? (size_t)INT_MAX : cap * 2;
            char *next = realloc(buf, larger);
            if (!next) goto fail;
            buf = next; cap = larger;
        }
        size_t r = fread(buf + n, 1, cap - n - 1, f);
        n += r;
        if (ferror(f)) goto fail;
        if (!r) break;
    }
    if (memchr(buf, 0, n)) {
        fprintf(stderr, "tcl2c: NUL byte in %s\n", what);
        free(buf); return NULL;
    }
    buf[n] = '\0';
    return buf;
fail:
    fprintf(stderr, "tcl2c: cannot read %s or source too large\n", what);
    free(buf);
    return NULL;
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
            FILE *f = fopen(filepath, "rb");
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
    if (!script || strlen(script) > INT_MAX) { free(owned); return 1; }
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
    fprintf(out, "static const char tcl_source[] =\n\"");
    c_escape(out, script);
    fprintf(out, "\";\n");
    fputs("static int set_global(Xtl_Interp *ip, const char *name, Xtl_Obj *value)\n"
          "{\n"
          "    int rc;\n"
          "    if (!value) return XTL_ERROR;\n"
          "    rc = Xtl_SetVar(ip, name, value, XTL_GLOBAL_ONLY);\n"
          "    Xtl_DecrRefCount(value);\n"
          "    return rc;\n"
          "}\n"
          "static int startup(Xtl_Interp *ip, int argc, char **argv)\n"
          "{\n"
          "    int i, rc;\n"
          "    Xtl_Obj *args, *arg;\n"
          "    args = Xtl_NewStringObj(\"\", 0);\n"
          "    if (!args) return XTL_ERROR;\n"
          "    for (i = 1; i < argc; ++i) {\n"
          "        arg = Xtl_NewStringObj(argv[i], -1);\n"
          "        rc = arg ? Xtl_ListObjAppendElement(ip, args, arg) : XTL_ERROR;\n"
          "        Xtl_DecrRefCount(arg);\n"
          "        if (rc != XTL_OK) { Xtl_DecrRefCount(args); return rc; }\n"
          "    }\n"
          "    if (set_global(ip, \"argv\", args) != XTL_OK ||\n"
          "        set_global(ip, \"argv0\", Xtl_NewStringObj(argc ? argv[0] : \"\", -1)) != XTL_OK ||\n"
          "        set_global(ip, \"argc\", Xtl_NewIntObj(argc ? argc - 1 : 0)) != XTL_OK ||\n"
          "        set_global(ip, \"tcl_interactive\", Xtl_NewIntObj(0)) != XTL_OK) return XTL_ERROR;\n"
          "    return XTL_OK;\n"
          "}\n"
          "int main(int argc, char **argv)\n"
          "{\n"
          "    Xtl_Interp *ip;\n"
          "    int rc;\n"
          "    const char *r;\n"
          "    ip = Xtl_CreateInterp();\n"
          "    if (!ip) return 99;\n"
          "    rc = startup(ip, argc, argv);\n"
          "    if (rc == XTL_OK) rc = Xtl_EvalEx(ip, tcl_source, (int)(sizeof(tcl_source)-1), 0);\n"
          "    r = Xtl_GetStringResult(ip);\n"
          "    if (rc != XTL_OK && rc != XTL_RETURN) fprintf(stderr, \"error: %s\\n\", r ? r : \"\");\n"
          "    else if (r && *r) printf(\"%s\\n\", r);\n"
          "    Xtl_DeleteInterp(ip);\n"
          "    return rc == XTL_OK || rc == XTL_RETURN ? 0 : 1;\n"
          "}\n", out);
    int status = ferror(out);
    if (fclose(out)) status = 1;
    free(owned);
    return status ? 1 : 0;
}
