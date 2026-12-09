/* Standalone evaluator regression suite (the runner is owned separately).
 * From sysml/:
 * cc -std=c11 -Wall -Wextra -Iinclude tests/eval.c src/arena.c src/lexer.c \
 *    src/ast.c src/parser.c src/interp.c -o ../build/sysml/tests/eval
 * ../build/sysml/tests/eval
 * Runtime values currently leak by design; do not enable leak assertions.
 */
#include "interp.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *name, *source, *output;
    size_t output_size;
    int status;
    const char *error;
} Case;
#define OK(name, source, output, status) \
    {name, source, output, sizeof(output)-1, status, NULL}
#define BAD(name, source, error) {name, source, "", 0, 0, error}

static const Case cases[] = {
    OK("closure-walkthrough",
       "fn maker(step) = fn(x) => x + step;"
       "fn main() = { let add2 = maker(2); print_int(add2(5));"
       "print_int(add2(10)); 0 };", "7\n12\n", 0),
    OK("returned-closures-reverse-order",
       "fn maker(step) = fn(x) => x + step;"
       "fn main() = { let a = maker(2); let b = maker(10);"
       "print_int(b(5)); print_int(a(5)); 0 };", "15\n7\n", 0),
    OK("lexical-shadowing",
       "fn main() = { let x = 3; let f = fn() => x;"
       "let x = 99; print_int(f()); 0 };", "3\n", 0),
    OK("let-initializer-outer-binding",
       "fn main() = { let x = 4; let x = x + 1; x };", "", 5),
    OK("factorial",
       "fn fact(n) = if n <= 1 then 1 else n * fact(n-1);"
       "fn main() = fact(3);", "", 6),
    OK("mutual-recursion",
       "fn even(n) = if n == 0 then true else odd(n-1);"
       "fn odd(n) = if n == 0 then false else even(n-1);"
       "fn main() = if even(10) && odd(9) then 0 else 1;", "", 0),
    BAD("local-let-is-not-recursive",
        "fn main() = { let f = fn(n) => if n == 0 then 0 else f(n-1); f(1) };",
        "unbound variable 'f'"),
    OK("constructor-match",
       "type Option = None | Some(int);"
       "fn main() = match Some(42) with | None => 0 | Some(x) => x end;",
       "", 42),
    OK("match-subject-once",
       "type T = C(int); fn subject() = { print_int(1); C(42) };"
       "fn main() = match subject() with | C(x) => x end;", "1\n", 42),
    OK("match-binds-lexically",
       "type T = C(int); fn main() = { let x = 9;"
       "let f = match C(42) with | C(x) => fn() => x end; f() };", "", 42),
    BAD("non-exhaustive-match",
        "type T = A | B; fn main() = match B with | A => 0 end;",
        "non-exhaustive match for constructor 'B'"),
    BAD("pattern-arity",
        "type T = C(int); fn main() = match C(1) with | C => 0 end;",
        "pattern 'C' binds 0 values, constructor has 1"),
    BAD("constructor-arity", "type T = C(int); fn main() = C();",
        "constructor 'C' expects 1 argument(s), got 0"),
    BAD("constructor-not-first-class",
        "type T = C(int); fn main() = { let f = C; 0 };",
        "constructor 'C' needs 1 argument(s)"),
    OK("constructor-precedes-local-name",
       "type T = C; fn main() = { let C = 9;"
       "match C with | C => 0 end };", "", 0),
    OK("pointer-alias",
       "fn main() = { let p = alloc(8); let q = p; print_int(load(q));"
       "store(p,42); print_int(load(q)); free(p); free(q); 0 };", "0\n42\n", 0),
    BAD("alloc-positive", "fn main() = { alloc(0); 0 };",
        "alloc expects a positive byte count"),
    BAD("load-type", "fn main() = load(1);", "load expects a pointer"),
    BAD("store-type", "fn main() = store(1,2);", "store expects (ptr, int)"),
    OK("string-bytes", "fn main() = { print_string(\"a\\0b\"); 0 };",
       "a\0b\n", 0),
    OK("string-box-identity",
       "fn main() = { let s = \"same\";"
       "if s == s && !(s == \"same\") then 0 else 1 };", "", 0),
    OK("call-order",
       "fn arg(n) = { print_int(n); n };"
       "fn callee() = { print_int(0); fn(a,b) => a+b };"
       "fn main() = callee()(arg(1),arg(2));", "0\n1\n2\n", 3),
    OK("short-circuit",
       "fn main() = if false && (1/0 == 0) then 1 "
       "else if true || (1/0 == 0) then 0 else 2;", "", 0),
    OK("trailing-semicolon-unit", "fn main() = { 42; };", "", 0),
    BAD("division-zero", "fn main() = 1/0;", "division by zero"),
    BAD("remainder-zero", "fn main() = 1%0;", "division by zero"),
    BAD("add-overflow", "fn main() = 9223372036854775807+1;", "integer overflow"),
    BAD("multiply-overflow", "fn main() = 9223372036854775807*2;", "integer overflow"),
    BAD("subtract-overflow", "fn main() = -9223372036854775808-1;", "integer overflow"),
    BAD("negate-overflow", "fn main() = -(-9223372036854775808);", "integer overflow"),
    BAD("division-overflow", "fn main() = -9223372036854775808 / -1;", "integer overflow"),
    BAD("remainder-overflow", "fn main() = -9223372036854775808 % -1;", "integer overflow"),
    BAD("condition-type", "fn main() = if 1 then 0 else 1;", "condition is not bool"),
    BAD("call-arity", "fn f(x) = x; fn main() = f();", "expected 1 arguments, got 0"),
    BAD("not-callable", "fn main() = 1();", "attempt to call a non-function"),
    BAD("unbound", "fn main() = missing;", "unbound variable 'missing'"),
    BAD("main-result-type", "fn main() = true;", "main must return int or unit"),
    BAD("no-main", "fn f() = 1;", "unbound variable 'main'")
};

static int run(const Case *test) {
    Arena arena = {0};
    Diagnostics diagnostics;
    diagnostics_init(&diagnostics, &arena);
    Program *program = parse_program(&arena, &diagnostics, test->source);
    if (diagnostics.count) {
        diagnostics_print(&diagnostics, stderr, test->name);
        arena_free(&arena);
        return 0;
    }
    FILE *output = tmpfile();
    if (!output) { perror("tmpfile"); arena_free(&arena); return 0; }
    char error[512], bytes[256];
    int status = -1;
    int success = interp_program(program, output, error, sizeof error, &status);
    rewind(output);
    size_t size = fread(bytes, 1, sizeof bytes, output);
    int passed = !ferror(output) && size == test->output_size &&
                 !memcmp(bytes, test->output, size);
    if (test->error)
        passed = passed && !success && !strncmp(error, "line ", 5) &&
                 strstr(error, test->error) != NULL;
    else
        passed = passed && success && status == test->status && !error[0];
    if (!passed)
        fprintf(stderr, "FAIL %s: success=%d status=%d bytes=%zu error=%s\n",
                test->name, success, status, size, error);
    fclose(output);
    arena_free(&arena);
    return passed;
}

int main(void) {
    size_t count = sizeof cases / sizeof cases[0];
    for (size_t i = 0; i < count; ++i)
        if (!run(&cases[i])) return EXIT_FAILURE;
    printf("ok evaluator (%zu cases)\n", count);
    return EXIT_SUCCESS;
}
