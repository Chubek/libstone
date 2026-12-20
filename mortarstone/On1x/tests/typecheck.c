#include "typecheck.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned cases;
static void annotated(const Expr *e) {
    assert(e && e->type);
    switch (e->kind) {
    case EX_UNARY: annotated(e->as.unary.operand); break;
    case EX_BINARY: annotated(e->as.binary.left); annotated(e->as.binary.right); break;
    case EX_LET: annotated(e->as.let.value); annotated(e->as.let.body); break;
    case EX_BLOCK: case EX_TUPLE:
        for (size_t i = 0; i < e->as.list.count; ++i) annotated(e->as.list.items[i]);
        break;
    case EX_IF:
        annotated(e->as.conditional.condition); annotated(e->as.conditional.then_branch);
        annotated(e->as.conditional.else_branch); break;
    case EX_FN: annotated(e->as.fn.body); break;
    case EX_CALL:
        annotated(e->as.call.callee);
        for (size_t i = 0; i < e->as.call.count; ++i) annotated(e->as.call.args[i]);
        break;
    case EX_MATCH:
        annotated(e->as.match.subject);
        for (size_t i = 0; i < e->as.match.count; ++i) annotated(e->as.match.arms[i].body);
        break;
    case EX_WHILE: annotated(e->as.loop.condition); annotated(e->as.loop.body); break;
    default: break;
    }
}
static void check(const char *source, const char *failure, const char *body_type, size_t warning_count) {
    Arena arena = {0}; Diagnostics errors, warnings;
    diagnostics_init(&errors, &arena); diagnostics_init(&warnings, &arena);
    Program *p = parse_program(&arena, &errors, source);
    if (errors.count) { diagnostics_print(&errors, stderr, "parse fixture"); abort(); }
    bool ok = typecheck_program(p, &arena, &errors, &warnings);
    if (ok != (failure == NULL)) {
        fprintf(stderr, "unexpected typecheck result for %s\n", source);
        diagnostics_print(&errors, stderr, "typecheck fixture"); abort();
    }
    if (failure) {
        assert(errors.count == 1);
        assert(strstr(errors.head->message, failure));
        assert(errors.head->span.line > 0 && errors.head->span.column > 0);
        assert(errors.head->span.end > errors.head->span.start);
    } else {
        assert(!errors.count && warnings.count == warning_count);
        for (Decl *d = p->decls; d; d = d->next) if (d->body) annotated(d->body);
        if (body_type) {
            Decl *d = p->decls; while (d && strcmp(d->name, "main")) d = d->next;
            assert(d && d->body);
            char result[256]; type_format(d->body->type, result, sizeof result);
            if (strcmp(result, body_type)) {
                fprintf(stderr, "expected %s, got %s\n", body_type, result); abort();
            }
        }
        /* Rechecking replaces old annotations and keeps the API reentrant. */
        Diagnostics again; diagnostics_init(&again, &arena);
        assert(typecheck_program(p, &arena, &again, NULL));
    }
    for (Diagnostic *d = warnings.head; d; d = d->next) {
        assert(strstr(d->message, "missing constructor"));
        assert(d->span.line > 0);
    }
    arena_free(&arena); ++cases;
}
static void argument_span(void) {
    const char *source = "fn f(x: int) = x;\nfn main() = f(true);\n";
    Arena arena = {0}; Diagnostics errors;
    diagnostics_init(&errors, &arena);
    Program *p = parse_program(&arena, &errors, source);
    assert(!errors.count);
    assert(!typecheck_program(p, &arena, &errors, NULL));
    assert(errors.count == 1 && strstr(errors.head->message, "type mismatch"));
    Span span = errors.head->span;
    assert(span.line == 2 && span.column == 15);
    assert(span.end - span.start == 4 && !strncmp(source + span.start, "true", 4));
    arena_free(&arena); ++cases;
}
int main(void) {
    check("fn main() = { let id = fn(x) => x; (id(1), id(true)) };", NULL, "(int, bool)", 0);
    check("fn main() = (id(1), id(true)); fn id(x) = x;", NULL, "(int, bool)", 0);
    check("fn id(x) = x; fn main() = (id(1), id(true));", NULL, "(int, bool)", 0);
    check("fn main() = fact(5); fn fact(n) = if n <= 1 then 1 else n * fact(n-1);", NULL, "int", 0);
    check("fn even(n) = if n == 0 then true else odd(n-1);"
          "fn odd(n) = if n == 0 then false else even(n-1); fn main() = even(4);", NULL, "bool", 0);
    check("fn a(x) = b(x); fn b(x) = a(x); fn main() = (a(1), a(true));", NULL, NULL, 0);
    check("fn apply(f,x) = f(x); fn main() = (apply(fn(x)=>x,1), apply(fn(x)=>x,true));", NULL, "(int, bool)", 0);
    check("fn main() = { let f = fn(x: int) => x; f(1) };", NULL, "int", 0);
    check("fn main() = { let f: int -> int = fn(x) => x; f(1) };", NULL, "int", 0);
    check("fn main() = { let x: (int,bool) = (1,true); x };", NULL, "(int, bool)", 0);
    check("fn main() -> () = ();", NULL, "unit", 0);
    check("fn main() = { let p = alloc(8); store(p,42); print_int(load(p)); free(p); 0 };", NULL, "int", 0);
    check("fn main() = { print_string(\"s\"); putchar(read_byte()); while false do { () } };", NULL, "unit", 0);
    check("fn print_int(x) = x; fn main() = print_int(true);", NULL, "bool", 0);
    check("extern fn putchar(int) -> int; fn main() = putchar(65);", NULL, "int", 0);
    check("extern fn foreign(int) -> bool; fn main() = foreign(1);", NULL, "bool", 0);
    check("type Option = None | Some(int); fn main() = match Some(1) with | None => 0 | Some(x) => x end;", NULL, "int", 0);
    check("type T = A | B | C; fn main() = match A with | A => 0 | B => 1 end;", NULL, "int", 1);
    check("type T = A | B; fn main() = match A with | A => 0 end;", NULL, "int", 1);
    check("type T = A; fn main() = A();", NULL, "T", 0);
    check("type List = Nil | Cons(int,List); fn main() = Cons(1,Nil);", NULL, "List", 0);
    check("type Box = Box(int -> int); fn main() = match Box(fn(x)=>x) with | Box(f) => f(2) end;", NULL, "int", 0);
    check("fn main() = { let id = fn(x)=>x; (id((1,true)),id(())) };", NULL, "((int, bool), unit)", 0);
    check("fn main() = 1 + true;", "type mismatch", NULL, 0);
    check("fn main() = if 1 then 2 else 3;", "type mismatch", NULL, 0);
    check("fn main() = if true then 1 else false;", "type mismatch", NULL, 0);
    check("fn f(x:int) = x; fn main() = f(true);", "type mismatch", NULL, 0);
    check("fn main() = { let x: int = true; x };", "type mismatch", NULL, 0);
    check("fn main() = fn(x) => x(x);", "occurs check", NULL, 0);
    check("fn main(x) = { let y = x; (y(1),y(true)) };", "type mismatch", NULL, 0);
    check("fn main(f) = { let g = fn(x) => f(x); (g(1),g(true)) };", "type mismatch", NULL, 0);
    check("fn main() = { let f = fn(x:int) => x; f(false) };", "type mismatch", NULL, 0);
    check("fn main() = { let f: int -> int = fn(x) => x; f(false) };", "type mismatch", NULL, 0);
    check("fn main() = missing;", "unbound name", NULL, 0);
    check("fn main() = 1(2);", "non-function", NULL, 0);
    check("fn f(x) = x; fn main() = f(1,2);", "arity mismatch", NULL, 0);
    check("fn main() = read_byte(());", "arity mismatch", NULL, 0);
    check("fn main() = store(alloc(8),true);", "type mismatch", NULL, 0);
    check("fn main(x: Missing) = x;", "unknown type", NULL, 0);
    check("fn main(x,x) = x;", "duplicate parameter", NULL, 0);
    check("type T = A; type U = A;", "duplicate constructor", NULL, 0);
    check("type T = A; type T = B;", "duplicate declaration", NULL, 0);
    check("type int = A;", "primitive type", NULL, 0);
    check("type T = A; fn A() = 1;", "collides with constructor", NULL, 0);
    check("type T = A(int); fn main() = A;", "not a first-class function", NULL, 0);
    check("type T = A(int); fn main() = A(true);", "type mismatch", NULL, 0);
    check("type T = A(int); fn main() = A(1,2);", "arity mismatch", NULL, 0);
    check("type T = A(int); fn main() = match A(1) with | A => 0 end;", "pattern arity", NULL, 0);
    check("type T = A(int,int); fn main() = match A(1,2) with | A(x,x) => x end;", "duplicate pattern", NULL, 0);
    check("type T = A; type U = B; fn main() = match A with | B => 0 end;", "type mismatch", NULL, 0);
    check("type T = A; fn main() = match A with | Unknown => 0 end;", "unknown constructor", NULL, 0);
    check("type T = A | B; fn main() = match A with | A => 0 | B => true end;", "type mismatch", NULL, 0);
    check("extern fn putchar(bool) -> int;", "type mismatch", NULL, 0);
    check("extern fn foreign(int);", "extern result", NULL, 0);
    check("fn loop(x) = if true then loop(1) else loop(true);", "type mismatch", NULL, 0);
    check("fn a(x) = b(1); fn b(x) = a(true); fn main() = (a(1),a(true));", "type mismatch", NULL, 0);
    argument_span();
    printf("ok typecheck (%u cases)\n", cases);
    return 0;
}
