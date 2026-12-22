#include "xtl_dsl.h"
#include <stdio.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
    return 1; \
} } while (0)

static const Xtl_Dialect dialect = {
    .Grammar = "program = 'set' [ \\t]+ value; value = 'seven';",
    .Summary = "A single assignment",
    .Type = XTL_DIALECT_EBNF,
};

static int SetResult(Xtl_Interp *interp, const char *text, int status)
{
    Xtl_Obj *result = Xtl_NewStringObj(text, -1);
    if (!result) return XTL_ERROR;
    Xtl_SetObjResult(interp, result);
    Xtl_DecrRefCount(result);
    return status;
}

static int Lower(void *clientData, Xtl_Interp *interp, Xtl_Obj *input,
                 Xtl_Obj *source, const Xtl_DialectTree *tree)
{
    (void)clientData;
    if (input != source || strcmp(Xtl_GetString(source), "set seven") != 0)
        return SetResult(interp, "unexpected spelling", XTL_ERROR);
    Xtl_DialectCapture capture;
    if (Xtl_DialectCaptureCount(tree) != 2 ||
        Xtl_DialectCaptureAt(tree, 1, &capture) != XTL_OK ||
        strcmp(capture.name, "value") != 0 || capture.end - capture.begin != 5)
        return SetResult(interp, "missing value capture", XTL_ERROR);
    return SetResult(interp, Xtl_GetString(source) + capture.begin, XTL_OK);
}

static int Emit(void *clientData, Xtl_Interp *interp, Xtl_Obj *input,
                Xtl_Obj *source, const Xtl_DialectTree *tree)
{
    (void)source;
    (void)tree;
    const char *removeCommand = clientData;
    if (strcmp(Xtl_GetString(input), "seven") != 0)
        return SetResult(interp, "missing lowered value", XTL_ERROR);
    if (removeCommand && Xtl_DeleteCommand(interp, removeCommand) != XTL_OK)
        return SetResult(interp, "could not delete DSL command", XTL_ERROR);
    return SetResult(interp, "set answer 7", XTL_OK);
}

static int TestDialect(Xtl_Interp *interp)
{
    Xtl_DialectGrammar *grammar = NULL;
    CHECK(Xtl_DialectCompile(interp, &dialect, &grammar) == XTL_OK);
    const char input[] = {'s', 'e', 't', ' ', 's', 'e', 'v', 'e', 'n'};
    CHECK(Xtl_DialectValidate(interp, grammar, input, sizeof(input)) == XTL_OK);
    const char invalid[] = "set seven\0extra";
    CHECK(Xtl_DialectValidate(interp, grammar, invalid, sizeof(invalid) - 1) == XTL_ERROR);
    CHECK(Xtl_DialectValidate(interp, grammar, "set seven!", 10) == XTL_ERROR);
    CHECK(*Xtl_GetStringResult(interp));
    Xtl_DialectTree *tree = NULL;
    CHECK(Xtl_DialectParse(interp, grammar, input, sizeof(input), &tree) == XTL_OK);
    Xtl_DialectGrammarFree(grammar);
    Xtl_DialectCapture root;
    CHECK(Xtl_DialectCaptureAt(tree, 0, &root) == XTL_OK);
    CHECK(strcmp(root.name, "program") == 0);
    CHECK(root.begin == 0 && root.end == sizeof(input) && root.next == 2);
    Xtl_DialectTreeFree(tree);
    return 0;
}

static int TestRegistry(Xtl_Interp *interp, const char *path)
{
    Xtl_DialectRegistry *registry = Xtl_DialectRegistryCreate();
    CHECK(registry != NULL);

    Xtl_Obj *encoded = NULL;
    CHECK(Xtl_DialectSerialize(interp, &dialect, &encoded) == XTL_OK);
    FILE *file = fopen(path, "wb");
    CHECK(file != NULL);
    CHECK(fputs(Xtl_GetString(encoded), file) >= 0);
    CHECK(fclose(file) == 0);
    Xtl_DecrRefCount(encoded);

    int status = Xtl_DialectRegistryLoadFile(interp, registry, "test", path);
    CHECK(remove(path) == 0);
    CHECK(status == XTL_OK);
    const Xtl_DialectGrammar *grammar = NULL;
    const Xtl_Dialect *registered = Xtl_DialectRegistryLookup(registry, "test", &grammar);
    CHECK(registered != NULL && grammar != NULL);
    CHECK(strcmp(registered->Grammar, dialect.Grammar) == 0);
    CHECK(strcmp(registered->Summary, dialect.Summary) == 0);
    CHECK(Xtl_DialectValidate(interp, grammar, "set seven", 9) == XTL_OK);
    CHECK(Xtl_DialectRegistryRegister(interp, registry, "test", &dialect) == XTL_ERROR);
    CHECK(Xtl_DialectRegistryLookup(registry, "test", NULL) == registered);

    Xtl_Dialect bad = dialect;
    bad.Grammar = "program = undefined;";
    CHECK(Xtl_DialectRegistryRegister(interp, registry, "bad", &bad) == XTL_ERROR);
    CHECK(Xtl_DialectRegistryLookup(registry, "bad", &grammar) == NULL);
    CHECK(grammar == NULL);

    CHECK(Xtl_DialectRegistryUnregister(interp, registry, "test") == XTL_OK);
    CHECK(Xtl_DialectRegistryLookup(registry, "test", NULL) == NULL);
    Xtl_DialectRegistryFree(registry);
    return 0;
}

static int TestPipeline(Xtl_Interp *interp, const char *path)
{
    Xtl_DslStage stages[] = {{Lower, NULL}, {Emit, NULL}};
    const Xtl_DslSpec spec = {&dialect, stages, 2};
    Xtl_Dsl *dsl = NULL;
    CHECK(Xtl_DslCreate(interp, &spec, &dsl) == XTL_OK);

    Xtl_Obj *source = Xtl_NewStringObj("set seven", -1);
    Xtl_Obj *script = NULL;
    CHECK(source != NULL);
    CHECK(Xtl_DslCompile(interp, dsl, source, &script) == XTL_OK);
    CHECK(Xtl_GetVar(interp, "answer", 0) == NULL);
    CHECK(strcmp(Xtl_GetString(script), "set answer 7") == 0);
    Xtl_DecrRefCount(script);

    Xtl_Obj *wrongSpelling = Xtl_NewStringObj("set\tseven", -1);
    CHECK(wrongSpelling != NULL);
    CHECK(Xtl_DslCompile(interp, dsl, wrongSpelling, &script) == XTL_ERROR);
    CHECK(script == NULL);
    CHECK(strcmp(Xtl_GetStringResult(interp), "unexpected spelling") == 0);
    Xtl_DecrRefCount(wrongSpelling);

    CHECK(Xtl_DslEval(interp, dsl, source) == XTL_OK);
    CHECK(strcmp(Xtl_GetStringResult(interp), "7") == 0);
    Xtl_DecrRefCount(source);

    FILE *file = fopen(path, "wb");
    CHECK(file != NULL);
    CHECK(fputs("set seven", file) >= 0);
    CHECK(fclose(file) == 0);
    int status = Xtl_DslEvalFile(interp, dsl, path);
    CHECK(remove(path) == 0);
    CHECK(status == XTL_OK);
    CHECK(strcmp(Xtl_GetStringResult(interp), "7") == 0);
    Xtl_DslFree(dsl);

    stages[1].clientData = (void *)"run_dsl";
    CHECK(Xtl_DslRegister(interp, "run_dsl", &spec) == XTL_OK);
    CHECK(Xtl_Eval(interp, "run_dsl") == XTL_ERROR);
    CHECK(Xtl_Eval(interp, "run_dsl {set seven}") == XTL_OK);
    CHECK(strcmp(Xtl_GetStringResult(interp), "7") == 0);
    CHECK(Xtl_DeleteCommand(interp, "run_dsl") == XTL_ERROR);
    return 0;
}

int main(int argc, char **argv)
{
    CHECK(argc == 2);
    Xtl_Interp *interp = Xtl_CreateInterp();
    CHECK(interp != NULL);
    int failed = TestDialect(interp) || TestRegistry(interp, argv[1]) ||
                 TestPipeline(interp, argv[1]);
    Xtl_DeleteInterp(interp);
    return failed;
}
