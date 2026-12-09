/* Driver for the ambiguous expression grammar. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ambig.c"

static AurockValue leaf(void *user, int term, const char *text, size_t len) {
    (void)user; (void)term;
    char buf[64];
    size_t n = len < sizeof buf - 1 ? len : sizeof buf - 1;
    memcpy(buf, text, n);
    buf[n] = '\0';
    return strtoll(buf, NULL, 10);
}

static AurockValue rule(void *user, int r, const AurockValue *a, size_t n) {
    (void)user; (void)n;
    switch (r) {
    case 1: return a[0] + a[2];
    case 2: return a[0] * a[2];
    case 4: return a[1];
    default: return a[0];
    }
}

int main(int argc, char **argv) {
    const char *text = argc > 1 ? argv[1] : "1+2*3";
    AurockParser *p = aurock_parser_new();
    aurock_parser_set_actions(p, rule, leaf, NULL);
    AurockResult r = aurock_parse(p, text, strlen(text));
    if (!r.ok) { printf("error: %s\n", r.error); return 1; }
    printf("value=%lld trees=%llu ambiguous=%d\n",
           (long long)r.value, (unsigned long long)r.trees, r.ambiguous);
    aurock_parser_free(p);
    return 0;
}
