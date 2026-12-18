#include <paskalin.h>
#include <stdio.h>
#include <string.h>

static int collection_checks(void) {
    const char src[] = "record Cell { n:i8; }"
                       "graph G {"
                       "input cells:array<array<Cell,N>,2>;"
                       "output result:array<array<Cell,N>,2>;"
                       "cells->result;"
                       "}";
    pask_program *p = pask_load(src, sizeof src - 1);
    if (!p) {
        fprintf(stderr, "%s\n", pask_error());
        return 0;
    }

    char *v = pask_run(p, NULL, "{cells:[[{n:1}],[{n:2}]]}", 1);
    int ok = v && strcmp(v, "{result:[[{n:1}],[{n:2}]]}") == 0;
    pask_release(v);

    v = pask_run(p, NULL, "{cells:[[{n:1}],[]]}", 1);
    ok = ok && !v && strstr(pask_error(), "inconsistent dimension N");
    pask_release(v);

    v = pask_run(p, NULL, "{cells:[[{n:1}],[{n:128}]]}", 1);
    ok = ok && !v && strstr(pask_error(), "overflow for i8");
    pask_release(v);

    pask_free(p);
    if (!ok)
        fputs("nested collection checks failed\n", stderr);
    return ok;
}

int main(void) {
    const char src[] = "graph G{input x:i64; d:mul;{x,2}->d;output y:i64;d->y;}";
    pask_program *p = pask_load(src, sizeof src - 1);
    if (!p) {
        fprintf(stderr, "%s\n", pask_error());
        return 1;
    }
    char *v = pask_run(p, NULL, "{x:21}", 2);
    int ok = v && strcmp(v, "{y:42}") == 0;
    pask_release(v);
    v = pask_run(p, NULL, NULL, 1);
    ok = ok && !v && strstr(pask_error(), "missing input");
    pask_release(v);
    pask_free(p);
    if (ok && collection_checks()) {
        puts("C embedding checks passed");
        return 0;
    }
    return 1;
}
