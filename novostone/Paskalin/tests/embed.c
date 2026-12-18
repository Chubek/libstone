#include <paskalin.h>
#include <stdio.h>
#include <string.h>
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
    if (ok)
        puts("C embedding checks passed");
    return !ok;
}
