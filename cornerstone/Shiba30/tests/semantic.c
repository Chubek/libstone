#include "shiba30.h"
#include <assert.h>
#include <string.h>

struct diagnostics {
    char text[1024];
    size_t size;
    int reject;
};

static int write_diagnostic(void *user, const void *data, size_t size) {
    struct diagnostics *diagnostics = user;
    if (diagnostics->reject || size >= sizeof diagnostics->text - diagnostics->size)
        return 0;
    memcpy(diagnostics->text + diagnostics->size, data, size);
    diagnostics->size += size;
    diagnostics->text[diagnostics->size] = '\0';
    return 1;
}

static int compile(sh_context *context, const char *source, const sh_options *options) {
    return sh_compile(context, source, strlen(source), "test.c", options);
}

static void rejects(sh_context *context, const char *source, const char *location) {
    assert(!compile(context, source, NULL));
    assert(strstr(sh_error(context), location));
    size_t size;
    sh_output(context, &size);
    assert(size == 0);
}

static void compiles_with_diagnostics(sh_context *context, struct diagnostics *diagnostics,
                                      const char *source, const char *expected) {
    diagnostics->size = 0;
    diagnostics->text[0] = '\0';
    assert(compile(context, source, NULL));
    assert(strcmp(diagnostics->text, expected) == 0);
}

static void switch_flow(sh_context *context, struct diagnostics *diagnostics) {
    const char *end_warning =
        "test.c:1: warning: control may reach end of non-void function 'f'\n";
    compiles_with_diagnostics(context, diagnostics,
        "int f(int x) { switch (x) { case 0: ; case 1: return 1; default: return 2; } }", "");
    compiles_with_diagnostics(context, diagnostics,
        "int f(int x) { switch (x) { case 0: return 1; } }", end_warning);
    compiles_with_diagnostics(context, diagnostics,
        "int f(int x) { switch (x) { case 0: return 1; default: break; } }", end_warning);
    compiles_with_diagnostics(context, diagnostics,
        "int f(void) { switch (2) { case 1: break; case 2: return 1; default: break; } }", "");
    compiles_with_diagnostics(context, diagnostics,
        "int f(void) { switch (2) { case 1: return 1; } }", end_warning);
    compiles_with_diagnostics(context, diagnostics,
        "int f(void) { switch (2) { case 1: break; default: return 1; } }", "");

    // The inner break must reach the continue, which must restart the loop.
    // Both switches have their own cases and default; any jump to end warns.
    compiles_with_diagnostics(context, diagnostics,
        "int f(void) {\n"
        "    for (;;) {\n"
        "        switch (1) {\n"
        "        case 1:\n"
        "            switch (2) { case 1: goto end; case 2: break; default: goto end; }\n"
        "            continue;\n"
        "        case 2: goto end;\n"
        "        default: goto end;\n"
        "        }\n"
        "        goto end;\n"
        "    }\n"
        "end: ;\n"
        "}", "");
    // Ordinary dispatch skips statements before the first case; goto can enter there.
    compiles_with_diagnostics(context, diagnostics,
        "int f(void) { switch (0) { goto end; default: return 1; } end: ; }", "");
    compiles_with_diagnostics(context, diagnostics,
        "int f(void) { goto inside; switch (0) { inside: break; default: return 1; } }",
        end_warning);
}

static void linkage(sh_context *context, struct diagnostics *diagnostics) {
    compiles_with_diagnostics(context, diagnostics,
        "void f(void) { extern int item; }\n"
        "void g(void) { extern double item; }",
        "test.c:2: warning: conflicting types across declarations of linked identifier 'item'\n");
    compiles_with_diagnostics(context, diagnostics,
        "static int item;\n"
        "void f(void) { extern double item; }",
        "test.c:2: warning: conflicting types across declarations of linked identifier 'item'\n");
    compiles_with_diagnostics(context, diagnostics,
        "static int item;\n"
        "void f(void) { int item = 0; { extern int item; } }",
        "test.c:2: warning: identifier 'item' has both internal and external linkage\n");
    compiles_with_diagnostics(context, diagnostics,
        "void f(void) { extern int item; }\n"
        "static int item;",
        "test.c:2: warning: identifier 'item' has both internal and external linkage\n");
    compiles_with_diagnostics(context, diagnostics,
        "static int item;\n"
        "extern int item;\n"
        "void f(void) { extern int item; { extern int item; } }", "");
}

static void rejects_constraint(sh_context *context, const char *source, const char *message) {
    rejects(context, source, "test.c:1: error:");
    assert(strstr(sh_error(context), message));
}

static void constraints(sh_context *context) {
    rejects_constraint(context, "void f(void) { (1 + 2) = 4; }",
                       "operand must be a modifiable lvalue");
    rejects_constraint(context, "void f(const int *p) { (*p)++; }",
                       "operand must be a modifiable lvalue");
    rejects_constraint(context, "void f(void) { int a[2], b[2]; a = b; }",
                       "operand must be a modifiable lvalue");
    rejects_constraint(context, "void f(void) { (void)&(1 + 2); }",
                       "address-of requires an lvalue or function designator");
    rejects_constraint(context, "int f(float x) { return x % 2; }",
                       "operator requires integer operands");
    rejects_constraint(context, "int f(int *p) { return p[1.0]; }",
                       "subscript requires a pointer and an integer");
    rejects_constraint(context, "void f(void) { thread_local int item; }",
                       "block-scope thread_local requires static or extern");
    rejects_constraint(context, "thread_local int f(void);",
                       "invalid storage class for function declaration");
    rejects_constraint(context,
                       "static thread_local int item; void f(void) { extern int item; }",
                       "thread_local must appear in every declaration of the same object");
    rejects_constraint(context, "int f(void); static_assert(f());",
                        "evaluated assignment, call, or update in constant expression");
    rejects_constraint(context, "void f(void) { auto n = 1, m = 2; }",
                        "inferred declaration requires exactly one declarator");
    rejects_constraint(context, "void f(void) { auto *p = (int *)0; }",
                        "inferred declaration requires a plain identifier declarator");
    rejects_constraint(context, "constexpr int n = sizeof(n);",
                        "reference to underspecified identifier in its initializer");
    assert(compile(context, "int f(void); static_assert(sizeof(f()) == sizeof(int));", NULL));
}

int main(void) {
    sh_context *context = sh_new();
    assert(context);
    struct diagnostics diagnostics = {0};
    assert(sh_set_streams(context, NULL, NULL, write_diagnostic, &diagnostics));
    assert(compile(context, "static_assert(0);", NULL));
    assert(sh_set_semantic_analysis(context, 1));
    rejects(context, "#line 50 \"logical.c\"\nstatic_assert(0);", "logical.c:50: error:");
    rejects(context, "void f(void) { break; }", "test.c:1: error:");
    rejects(context, "unsigned float value;", "test.c:1: error:");
    rejects(context, "void f(void) { goto missing; }", "test.c:1: error:");
    const sh_options raw = {.no_preprocess = 1};
    assert(!compile(context, "\n\nstatic_assert(0);", &raw));
    assert(strstr(sh_error(context), "test.c:3: error:"));
    assert(compile(context, "int f(int x) { if (x) return 1; else return 2; }", NULL));
    assert(compile(context, "int f(void) { if (1 || 0) return 1; }", NULL));
    assert(compile(context, "int f(void) { for (;;) continue; }", NULL));
    assert(compile(context, "int f(void) { top: goto top; }", NULL));
    assert(compile(context, "int main(void) {}", NULL));
    assert(compile(context, "void f(void) {}", NULL));
    assert(diagnostics.size == 0);
    assert(compile(context, "int f(int x) { if (x) return 1; }", NULL));
    assert(strstr(diagnostics.text, "test.c:1: warning:"));
    diagnostics.size = 0;
    assert(compile(context, "#line 30 \"path.c\"\nvoid *f(void) {}", NULL));
    assert(strstr(diagnostics.text, "path.c:30: warning:"));
    diagnostics.size = 0;
    assert(compile(context, "int f(void) { goto done; return 1; done: ; }", NULL));
    assert(strstr(diagnostics.text, "test.c:1: warning:"));
    switch_flow(context, &diagnostics);
    linkage(context, &diagnostics);
    constraints(context);
    assert(diagnostics.size == 0);
    diagnostics.reject = 1;
    assert(!compile(context, "int f(int x) { if (x) return 1; }", NULL));
    assert(strstr(sh_error(context), "stderr write failed"));
    const char prepared[] = "\n\nstatic_assert(0);";
    assert(!sh_parse_c(context, prepared, sizeof prepared - 1, "prepared.c"));
    assert(strstr(sh_error(context), "prepared.c:3: error: static assertion failed"));
    assert(sh_set_semantic_analysis(context, 0));
    assert(sh_parse_c(context, prepared, sizeof prepared - 1, "prepared.c"));
    assert(sh_root(context, SH_AST) != SH_NONE);
    assert(compile(context, "static_assert(0);", NULL));
    sh_free(context);
    return 0;
}
