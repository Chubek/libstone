#include "tcl.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <io.h>
#define fileno _fileno
#define isatty _isatty
#else
#include <unistd.h>
#endif

#ifdef XTL_HAS_ISOCLINE
#include <isocline.h>
#endif

#ifdef XTL_HAS_TTYPACK
int xtlsh_run_tty(const char *argv0, const char *listen_path, int serve, int no_config);
int xtlsh_send(const char *path, const char *script);
#endif

/* Xtl_SetVar retains its own reference. */
static int setGlobal(Xtl_Interp *ip, const char *name, Xtl_Obj *value) {
    if (!value) return XTL_ERROR;
    int rc = Xtl_SetVar(ip, name, value, XTL_GLOBAL_ONLY);
    Xtl_DecrRefCount(value);
    return rc;
}

int xtlsh_set_startup_vars(Xtl_Interp *ip, const char *argv0, int argc,
                           char *const *argv, int interactive) {
    Xtl_Obj *args = Xtl_NewStringObj("", 0);
    if (!args) return XTL_ERROR;
    for (int i = 0; i < argc; i++) {
        Xtl_Obj *arg = Xtl_NewStringObj(argv[i], -1);
        int rc = arg ? Xtl_ListObjAppendElement(ip, args, arg) : XTL_ERROR;
        Xtl_DecrRefCount(arg);
        if (rc != XTL_OK) {
            Xtl_DecrRefCount(args);
            return rc;
        }
    }

    if (setGlobal(ip, "argv", args) != XTL_OK ||
        setGlobal(ip, "argv0", Xtl_NewStringObj(argv0, -1)) != XTL_OK ||
        setGlobal(ip, "argc", Xtl_NewIntObj(argc)) != XTL_OK ||
        setGlobal(ip, "tcl_interactive", Xtl_NewIntObj(interactive)) != XTL_OK) {
        return XTL_ERROR;
    }
    return XTL_OK;
}

void xtlsh_flush_standard_output(void) {
    fflush(stdout);
    fflush(stderr);
#ifndef _WIN32
    Tcl_Channel output = Tcl_GetStdChannel(TCL_STDOUT);
    Tcl_Channel errors = Tcl_GetStdChannel(TCL_STDERR);
    if (output) Tcl_Flush(output);
    if (errors) Tcl_Flush(errors);
#endif
}

static void printError(Xtl_Interp *ip, int rc) {
    switch (rc) {
    case XTL_ERROR:
        fprintf(stderr, "%s\n", Xtl_GetStringResult(ip));
        break;
    case XTL_BREAK:
        fprintf(stderr, "invoked \"break\" outside of a loop\n");
        break;
    case XTL_CONTINUE:
        fprintf(stderr, "invoked \"continue\" outside of a loop\n");
        break;
    default:
        fprintf(stderr, "unexpected return code: %d\n", rc);
        break;
    }
}

static int runFile(Xtl_Interp *ip, const char *path) {
    int rc = Tcl_EvalFile(ip, path);
    xtlsh_flush_standard_output();
    if (rc == TCL_OK) return 0;
    printError(ip, rc);
    return 1;
}

static void evalLine(Xtl_Interp *ip, const char *line, int interactive) {
    int rc = Xtl_Eval(ip, line);
    if (interactive) xtlsh_flush_standard_output();
    if (rc != XTL_OK) {
        printError(ip, rc);
    } else if (interactive) {
        const char *result = Xtl_GetStringResult(ip);
        if (result && *result) puts(result);
    }
}

static int runBasicRepl(Xtl_Interp *ip, int interactive) {
    char line[4096];
    Tcl_DString command;
    Tcl_DStringInit(&command);
    int lineStart = 1;
    for (;;) {
        if (interactive && lineStart) {
            fputs(Tcl_DStringLength(&command) ? "> " : "% ", stdout);
            fflush(stdout);
        }
        if (!fgets(line, sizeof(line), stdin)) break;
        size_t length = strlen(line);
        Tcl_DStringAppend(&command, line, (Tcl_Size)length);
        lineStart = length && line[length - 1] == '\n';
        if (lineStart && Tcl_CommandComplete(Tcl_DStringValue(&command))) {
            evalLine(ip, Tcl_DStringValue(&command), interactive);
            Tcl_DStringSetLength(&command, 0);
        }
    }
    if (Tcl_DStringLength(&command) && !ferror(stdin) &&
        Tcl_CommandComplete(Tcl_DStringValue(&command)))
        evalLine(ip, Tcl_DStringValue(&command), interactive);
    Tcl_DStringFree(&command);
    if (!ferror(stdin)) return 0;
    perror("stdin");
    return 1;
}

#ifdef XTL_HAS_ISOCLINE
static int runEditedRepl(Xtl_Interp *ip) {
    ic_set_prompt_marker("% ", "> ");
    ic_set_history(NULL, 1000);
    Tcl_DString command;
    Tcl_DStringInit(&command);
    char *line;
    while ((line = ic_readline(Tcl_DStringLength(&command) ? ">" : "")) != NULL) {
        Tcl_DStringAppend(&command, line, TCL_AUTO_LENGTH);
        Tcl_DStringAppend(&command, "\n", 1);
        ic_free(line);
        if (Tcl_CommandComplete(Tcl_DStringValue(&command))) {
            evalLine(ip, Tcl_DStringValue(&command), 1);
            Tcl_DStringSetLength(&command, 0);
        }
    }
    Tcl_DStringFree(&command);
    return 0;
}
#endif

static void usage(const char *prog, FILE *out) {
    fprintf(out, "Usage: %s [options] [--] [script [args...]]\n", prog);
    fprintf(out, "  -B, --basic-repl   Use stdin/stdout without line editing\n");
    fprintf(out, "  -h, --help         Show this help message\n");
#ifdef XTL_HAS_TTYPACK
    fprintf(out, "  --no-config       Skip TTyPack shell configuration and extensions\n");
    fprintf(out, "  --listen PATH     Enable local IPC in the terminal shell\n");
    fprintf(out, "  --serve PATH      Run the local IPC interpreter without a terminal\n");
    fprintf(out, "  --send PATH CODE  Evaluate CODE in a running local shell\n");
#endif
}

int main(int argc, char **argv) {
#ifndef _WIN32
    Tcl_FindExecutable(argv[0]);
#endif
    int basic = 0;
    int first = 1;
#ifdef XTL_HAS_TTYPACK
    const char *listen_path = NULL;
    int serve = 0;
    int no_config = 0;
#endif
    for (; first < argc; first++) {
        const char *arg = argv[first];
        if (strcmp(arg, "--") == 0) {
            first++;
            break;
        }
        if (strcmp(arg, "-B") == 0 || strcmp(arg, "--basic-repl") == 0) {
            basic = 1;
#ifdef XTL_HAS_TTYPACK
        } else if (strcmp(arg, "--no-config") == 0) {
            no_config = 1;
        } else if (strcmp(arg, "--listen") == 0 || strcmp(arg, "--serve") == 0) {
            if (listen_path || first + 1 >= argc) {
                usage(argv[0], stderr);
                return 1;
            }
            serve = strcmp(arg, "--serve") == 0;
            listen_path = argv[++first];
        } else if (strcmp(arg, "--send") == 0) {
            if (first != 1 || argc != 4) {
                usage(argv[0], stderr);
                return 1;
            }
            return xtlsh_send(argv[2], argv[3]);
#endif
        } else if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
            usage(argv[0], stdout);
            return 0;
        } else if (arg[0] == '-') {
            fprintf(stderr, "unknown option: %s\n", arg);
            usage(argv[0], stderr);
            return 1;
        } else {
            break;
        }
    }

    const char *script = first < argc ? argv[first++] : NULL;
    int interactive = !script && isatty(fileno(stdin));
#ifdef XTL_HAS_TTYPACK
    const char *term = getenv("TERM");
    const int terminal = interactive && isatty(fileno(stdout)) &&
                         (!term || strcmp(term, "dumb") != 0);
    if (listen_path && (basic || script || (!serve && !terminal))) {
        fprintf(stderr, "--listen requires a terminal and --serve takes no script or -B\n");
        return 1;
    }
    if (serve || (terminal && !basic))
        return xtlsh_run_tty(argv[0], listen_path, serve, no_config);
#endif
    Xtl_Interp *ip = Xtl_CreateInterp();
    if (!ip) {
        fprintf(stderr, "failed to create interpreter\n");
        return 1;
    }

    int rc;
    if (xtlsh_set_startup_vars(ip, script ? script : argv[0], argc - first,
                               argv + first, interactive) != XTL_OK) {
        fprintf(stderr, "failed to initialize shell variables\n");
        rc = 1;
    } else if (script) {
        rc = runFile(ip, script);
#ifdef XTL_HAS_ISOCLINE
    } else if (interactive && !basic && isatty(fileno(stdout))) {
        rc = runEditedRepl(ip);
#endif
    } else {
        rc = runBasicRepl(ip, interactive);
    }
    (void)basic;
    xtlsh_flush_standard_output();
    Xtl_DeleteInterp(ip);
    return rc;
}
