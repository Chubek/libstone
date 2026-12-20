#include "opt.h"
#include "interp.h"
#include <assert.h>
#include <string.h>

static void compare(const char *source, size_t folds, int succeeds) {
    Arena arena = {0}; Diagnostics d; diagnostics_init(&d, &arena);
    Program *p = parse_program(&arena, &d, source);
    assert(!d.count);
    FILE *before = tmpfile(), *after = tmpfile(); assert(before && after);
    char err1[512], err2[512]; int status1, status2;
    int ok1 = interp_program(p, before, err1, sizeof err1, &status1);
    size_t n = 0;
    for (Decl *decl = p->decls; decl; decl = decl->next) {
        if (!decl->body) continue;
        Span span = decl->body->span;
        struct Type *type = decl->body->type;
        n += opt_fold_literals(decl->body);
        assert(!memcmp(&span, &decl->body->span, sizeof span));
        assert(type == decl->body->type);
    }
    if (n != folds) fprintf(stderr, "expected %zu folds, got %zu: %s\n", folds, n, source);
    assert(n == folds);
    int ok2 = interp_program(p, after, err2, sizeof err2, &status2);
    assert(ok1 == succeeds && ok1 == ok2 && status1 == status2);
    assert(!strcmp(err1, err2));
    rewind(before); rewind(after);
    int a, b;
    do { a = fgetc(before); b = fgetc(after); assert(a == b); } while (a != EOF);
    fclose(before); fclose(after); arena_free(&arena);
}

static void refused(const char *expression) {
    char source[256]; snprintf(source, sizeof source, "fn main()=%s;", expression);
    Arena arena = {0}; Diagnostics d; diagnostics_init(&d, &arena);
    Program *p = parse_program(&arena, &d, source); assert(!d.count);
    (void)opt_fold_literals(p->decls->body);
    assert(opt_fold_literals(p->decls->body) == 0);
    assert(p->decls->body->kind == EX_BINARY || p->decls->body->kind == EX_UNARY);
    arena_free(&arena);
}

int main(void) {
    compare("fn main()=2+3*4;", 2, 1);
    compare("fn main()={print_int((9-3)/2); print_int(9%4); !false; -7};", 5, 1);
    compare("fn add(a,b)=a+b; fn main()=add(1+2,3*4);", 2, 1);
    compare("fn main()={let x=print_int(1); 2+3};", 1, 1);
    compare("fn main()=if false && (1/0==0) then 2+3 else 7;", 1, 1);
    compare("fn main()={print_int(2+3); 1/0};", 1, 0);
    compare("fn main()=9223372036854775807+1;", 0, 0);
    compare("fn main()=-9223372036854775808-1;", 0, 0);
    compare("fn main()=9223372036854775807*2;", 0, 0);
    compare("fn main()=-(-9223372036854775808);", 0, 0);
    compare("fn main()=-9223372036854775808 / -1;", 1, 0);
    compare("fn main()=-9223372036854775808 % -1;", 1, 0);
    refused("-9223372036854775808 / -1");
    refused("-9223372036854775808 % -1");
    refused("1 % 0");
    puts("literal folding tests passed");
}
