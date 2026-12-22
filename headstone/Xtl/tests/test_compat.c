/* test_compat.c - Tcl_* compatibility layer tests (include/tcl.h).
 *
 * Covers interp lifecycle, eval/result, objects, variables, commands
 * (including a dlopen'd sample extension built ONLY against Xtl's own
 * tcl.h), expressions, and errors. Usage: test_compat <compat_sample.so>.
 */
#include <tcl.h>

#include <dlfcn.h>
#include <stdio.h>
#include <string.h>

static int g_failures = 0;

#define CHECK(cond, label)                                              \
    do {                                                                \
        if (!(cond)) {                                                  \
            printf("FAIL: %s (line %d)\n", label, __LINE__);             \
            g_failures++;                                               \
        }                                                               \
    } while (0)

#define CHECK_STR(ip, script, expected)                                 \
    do {                                                                \
        int rc = Tcl_Eval(ip, script);                                  \
        const char *r = Tcl_GetStringResult(ip);                        \
        if (rc != TCL_OK || strcmp(r, expected) != 0) {                 \
            printf("FAIL: %s => rc=%d got '%s' expected '%s' (line %d)\n", \
                   script, rc, r, expected, __LINE__);                  \
            g_failures++;                                               \
        }                                                               \
    } while (0)

typedef int (*SampleInitFn)(Tcl_Interp *);

static int cmd_probe(ClientData cd, Tcl_Interp *ip, int objc,
                     Tcl_Obj *const *objv) {
    int a, b;
    (void)cd;
    if (objc != 3) return TCL_ERROR;
    if (Tcl_GetIntFromObj(ip, objv[1], &a) != TCL_OK ||
        Tcl_GetIntFromObj(ip, objv[2], &b) != TCL_OK)
        return TCL_ERROR;
    Tcl_SetObjResult(ip, Tcl_NewWideIntObj((Tcl_WideInt)a + b));
    return TCL_OK;
}

static int cmd_globaltest(ClientData cd, Tcl_Interp *ip, int objc,
                          Tcl_Obj *const *objv) {
    Tcl_Obj *o;
    (void)cd;
    (void)objc;
    (void)objv;
    /* Shadow the global with a proc-local, then prove GlobalEval still
     * resolves the global scope. */
    o = Tcl_NewStringObj("local", -1);
    Tcl_IncrRefCount(o);
    Tcl_SetVar2Ex(ip, "shadow", NULL, o, 0);
    Tcl_DecrRefCount(o);
    return Tcl_GlobalEval(ip, "set shadow");
}

static int cmd_echo(ClientData cd, Tcl_Interp *ip, Tcl_Size objc,
                    Tcl_Obj *const *objv) {
    (void)cd;
    if (objc != 2) {
        Tcl_WrongNumArgs(ip, 1, objv, "value");
        return TCL_ERROR;
    }
    Tcl_SetObjResult(ip, objv[1]);
    return TCL_OK;
}

static void counted_delete(ClientData data) {
    ++*(int *)data;
}

static int cmd_delete_interp(ClientData data, Tcl_Interp *ip, Tcl_Size objc,
                             Tcl_Obj *const *objv) {
    (void)data;
    (void)objc;
    (void)objv;
    CHECK(Tcl_InterpActive(ip), "interpreter is active inside a callback");
    Tcl_DeleteInterp(ip);
    CHECK(Tcl_InterpDeleted(ip), "deletion marked inside a callback");
    Tcl_SetObjResult(ip, Tcl_NewStringObj("deleted", -1));
    return TCL_OK;
}

int main(int argc, char **argv) {
    Tcl_Interp *ip;
    void *handle;
    SampleInitFn init;
    if (argc != 2) {
        fprintf(stderr, "usage: test_compat <compat_sample.so>\n");
        return 2;
    }
    ip = Tcl_CreateInterp();
    CHECK(ip != NULL, "create interp");
    CHECK(Tcl_Init(ip) == TCL_OK, "init interp");
    {
        int major = 0, minor = 0, patch = 0, release = 0;
        Tcl_GetVersion(&major, &minor, &patch, &release);
        CHECK(major == 9 && minor == TCL_MINOR_VERSION &&
              patch == TCL_RELEASE_SERIAL && release == TCL_FINAL_RELEASE,
              "get Tcl 9 compatibility version");
    }

    /* eval + result */
    CHECK_STR(ip, "set a 40; expr {$a + 2}", "42");
    CHECK(Tcl_Eval(ip, "no_such_command_xyz") == TCL_ERROR, "unknown command errors");
    CHECK(strstr(Tcl_GetStringResult(ip), "no_such_command_xyz") != NULL,
          "error mentions command");

    {
        Tcl_InterpState state = Tcl_SaveInterpState(ip, TCL_ERROR);
        Tcl_Obj *options = Tcl_GetReturnOptions(ip, TCL_ERROR);
        Tcl_Obj *errorKey = Tcl_NewStringObj("-errorcode", -1);
        Tcl_Obj *errorCode = NULL;
        CHECK(Tcl_DictObjGet(ip, options, errorKey, &errorCode) == TCL_OK &&
              errorCode && strcmp(Tcl_GetString(errorCode),
                                  "TCL LOOKUP COMMAND no_such_command_xyz") == 0,
              "unknown command error options");
        Tcl_BounceRefCount(errorKey);
        Tcl_BounceRefCount(options);
        CHECK_STR(ip, "set x 42", "42");
        CHECK(Tcl_RestoreInterpState(ip, state) == TCL_ERROR &&
              strstr(Tcl_GetStringResult(ip), "no_such_command_xyz") != NULL,
              "restore completion and result");
    }
    CHECK(!Tcl_CommandComplete("set foo {"), "unclosed brace is incomplete");
    CHECK(Tcl_CommandComplete("set foo {bar}"), "closed brace is complete");

    /* objects */
    {
        Tcl_Obj *o = Tcl_NewIntObj(7);
        int v = 0;
        CHECK(Tcl_GetIntFromObj(ip, o, &v) == TCL_OK && v == 7, "int roundtrip");
        Tcl_BounceRefCount(o);
        o = Tcl_NewStringObj("hello", -1);
        CHECK(strcmp(Tcl_GetString(o), "hello") == 0, "string roundtrip");
        Tcl_BounceRefCount(o);
        o = Tcl_NewDoubleObj(2.5);
        {
            double d = 0;
            CHECK(Tcl_GetDoubleFromObj(ip, o, &d) == TCL_OK && d == 2.5,
                  "double roundtrip");
        }
        Tcl_BounceRefCount(o);
        o = Tcl_NewBooleanObj(1);
        CHECK(strcmp(Tcl_GetString(o), "1") == 0, "boolean stringifies to 1");
        Tcl_BounceRefCount(o);
        {
            Tcl_Obj *el = Tcl_NewIntObj(9);
            Tcl_Obj *truth = Tcl_NewStringObj("yes", -1);
            int b = -1;
            o = Tcl_NewListObj(0, NULL);
            Tcl_IncrRefCount(el);
            CHECK(Tcl_ListObjAppendElement(ip, o, el) == TCL_OK, "list append");
            Tcl_DecrRefCount(el);
            CHECK(Tcl_GetBooleanFromObj(ip, truth, &b) == TCL_OK && b == 1,
                  "boolean yes");
            Tcl_BounceRefCount(truth);
            {
                Tcl_Size len = 0;
                CHECK(Tcl_ListObjLength(ip, o, &len) == TCL_OK && len == 1,
                      "list length");
            }
            Tcl_BounceRefCount(o);
        }
    }

    /* variables */
    {
        Tcl_Obj *v = Tcl_NewIntObj(11);
        Tcl_IncrRefCount(v);
        CHECK(Tcl_SetVar2Ex(ip, "wv", NULL, v, 0) != NULL, "set var");
        {
            Tcl_Obj *got = Tcl_GetVar2Ex(ip, "wv", NULL, 0);
            CHECK(got == v, "get var is set value");
        }
        CHECK(Tcl_UnsetVar(ip, "wv", 0) == TCL_OK, "unset var");
        CHECK(Tcl_GetVar2Ex(ip, "wv", NULL, 0) == NULL, "unset var gone");
        Tcl_DecrRefCount(v);
    }
    {
        const char *value = Tcl_SetVar(ip, "arr(key)", "one", 0);
        CHECK(value && strcmp(value, "one") == 0, "string variable API handles array syntax");
        value = Tcl_SetVar2(ip, "arr", "key", "two words", TCL_APPEND_VALUE | TCL_LIST_ELEMENT);
        CHECK(value && strcmp(value, "one {two words}") == 0, "append list element to array variable");
        CHECK(Tcl_UnsetVar2(ip, "arr", "key", 0) == TCL_OK, "unset with separate array index");
        CHECK(Tcl_GetVar(ip, "arr(key)", TCL_LEAVE_ERR_MSG) == NULL &&
              strstr(Tcl_GetStringResult(ip), "no such element") != NULL,
              "missing element sets the interpreter result");
        Tcl_SetResult(ip, "preserve this result", TCL_STATIC);
        CHECK(Tcl_GetVar(ip, "arr(key)", 0) == NULL &&
              strcmp(Tcl_GetStringResult(ip), "preserve this result") == 0,
              "missing element preserves the result without TCL_LEAVE_ERR_MSG");
    }

    /* expressions */
    {
        long v = 0;
        double d = 0.0;
        int b = 0;
        CHECK(Tcl_ExprLong(ip, "6*7", &v) == TCL_OK && v == 42, "expr long");
        /* expr is integer-only (docs/compatibility.md); doubles come back
         * as the integer value cast. */
        CHECK(Tcl_ExprDouble(ip, "8/2", &d) == TCL_OK && d == 4.0,
              "expr double");
        CHECK(Tcl_ExprBoolean(ip, "1 < 2", &b) == TCL_OK && b == 1,
              "expr boolean");
    }

    {
        Tcl_Obj *words[] = {Tcl_NewStringObj("load", -1),
                            Tcl_NewStringObj(argv[1], -1),
                            Tcl_NewStringObj("Sample", -1)};
        for (int j = 0; j < 3; ++j) Tcl_IncrRefCount(words[j]);
        CHECK(Tcl_EvalObjv(ip, 3, words, 0) == TCL_OK, "source extension Tcl load");
        CHECK(Tcl_EvalObjv(ip, 3, words, 0) == TCL_OK, "repeat load idempotent");
        CHECK_STR(ip, "sample::add 20 22", "42");
        for (int j = 0; j < 3; ++j) Tcl_DecrRefCount(words[j]);
    }

    /* load the sample extension (built only against our tcl.h) */
    handle = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!handle) {
        printf("FAIL: dlopen sample: %s (line %d)\n", dlerror(), __LINE__);
        g_failures++;
    }
    if (handle) {
        init = (SampleInitFn)dlsym(handle, "Sample_Init");
        CHECK(init != NULL, "dlsym Sample_Init");
        if (init) {
            int have_sample = init(ip) == TCL_OK;
            CHECK(have_sample, "Sample_Init");
            if (have_sample) {
                CHECK_STR(ip, "sample::add 20 22", "42");
                CHECK_STR(ip, "sample::version", "compat_sample-1.0");
                CHECK(Tcl_Eval(ip, "sample::add 1") == TCL_ERROR,
                      "sample arity error");
            }
        }
    }

    /* commands: info + delete through the token layer, using a local
     * probe command (deterministic even when the sample .so is absent). */
    {
        Tcl_CmdInfo info;
        Tcl_Command tok;
        CHECK(Tcl_CreateObjCommand(ip, "compatprobe", cmd_probe, NULL,
                                   NULL) != NULL,
              "create probe command");
        CHECK(Tcl_GetCommandInfo(ip, "compatprobe", &info) == 1,
              "command info resolves");
        CHECK(info.objProc != NULL, "command info has proc");
        tok = Tcl_CreateObjCommand(ip, "compatprobe2", info.objProc,
                                   info.objClientData, NULL);
        CHECK(tok != NULL, "create command token");
        CHECK_STR(ip, "compatprobe2 1 2", "3");
        CHECK(Tcl_DeleteCommand(ip, "compatprobe2") == TCL_OK,
              "delete command");
        CHECK(Tcl_Eval(ip, "compatprobe2 1 2") == TCL_ERROR,
              "deleted command gone");
        CHECK(Tcl_GetCommandInfo(ip, "compatprobe2", &info) == 0,
              "deleted command info fails closed");
    }

    /* global eval sees globals even when nested procedurally */
    CHECK_STR(ip, "set shadow global", "global");
    CHECK(Tcl_CreateObjCommand(ip, "globaltest", cmd_globaltest, NULL, NULL) != NULL,
          "create globaltest");
    CHECK_STR(ip, "proc tryshd {} { globaltest }; tryshd", "global");

    {
        int deletes = 0;
        Tcl_Command token = Tcl_CreateObjCommand2(ip, "echo", cmd_echo, &deletes, counted_delete);
        Tcl_Obj *words[] = {Tcl_NewStringObj("echo", -1), Tcl_NewStringObj("a; [error x] $x", -1)};
        Tcl_IncrRefCount(words[0]);
        Tcl_IncrRefCount(words[1]);
        CHECK(token != NULL, "create size-aware command");
        CHECK(Tcl_EvalObjv(ip, 2, words, 0) == TCL_OK &&
              Tcl_GetObjResult(ip) == words[1], "object vector dispatch preserves literal argument identity");
        Tcl_DecrRefCount(words[0]);
        Tcl_DecrRefCount(words[1]);
        CHECK_STR(ip, "namespace eval demo {}; rename echo demo::newname", "");
        CHECK(strcmp(Tcl_GetCommandName(ip, token), "newname") == 0, "token survives rename");
        Tcl_Obj *fullName = Tcl_NewObj();
        Tcl_GetCommandFullName(ip, token, fullName);
        CHECK(strcmp(Tcl_GetString(fullName), "::demo::newname") == 0 &&
              Tcl_GetCommandFromObj(ip, fullName) == token, "qualified token round trip");
        Tcl_BounceRefCount(fullName);
        CHECK(Tcl_DeleteCommandFromToken(ip, token) == 0 && deletes == 1, "token deletes renamed command once");
        CHECK(Tcl_DeleteCommand(ip, "demo::newname") == -1, "missing command deletion status");
    }

    Tcl_DeleteInterp(ip);
    {
        int deletes = 0;
        Tcl_Interp *dying = Tcl_CreateInterp();
        Tcl_Preserve(dying);
        CHECK(Tcl_CreateObjCommand2(dying, "destroy", cmd_delete_interp, &deletes, counted_delete),
              "install self-deletion command");
        CHECK_STR(dying, "destroy", "deleted");
        CHECK(Tcl_InterpDeleted(dying) && !Tcl_InterpActive(dying) && deletes == 0,
              "preserved interpreter defers command destruction");
        Tcl_Release(dying);
        CHECK(deletes == 1, "release finalizes interpreter deletion");
    }
    if (g_failures) printf("%d tests failed\n", g_failures);
    else printf("all compat tests passed\n");
    return g_failures ? 1 : 0;
}
