/* Driver for the C profile's generated calculator parser. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "calc.c"

static AurockValue leaf(void *user, int term, const char *text, size_t len) {
    (void)user;
    if (term == 0) { /* NUM */
        char buf[64];
        size_t n = len < sizeof buf - 1 ? len : sizeof buf - 1;
        memcpy(buf, text, n);
        buf[n] = '\0';
        return strtoll(buf, NULL, 10);
    }
    return 0;
}

static AurockValue rule(void *user, int r, const AurockValue *a, size_t n) {
    (void)user; (void)n;
    switch (r) {
    case 1: return a[0] + a[2];
    case 2: return a[0] - a[2];
    case 4: return a[0] * a[2];
    case 5: return a[2] == 0 ? 0 : a[0] / a[2];
    case 9: return a[1];
    default: return a[0];
    }
}

int main(int argc, char **argv) {
    const char *text = argc > 1 ? argv[1] : "1+2*3";
    AurockParser *p = aurock_parser_new();
    aurock_parser_set_actions(p, rule, leaf, NULL);
    AurockResult r = aurock_parse(p, text, strlen(text));
    if (!r.ok) {
        printf("error: %s\n", r.error);
        aurock_parser_free(p);
        return 1;
    }
    printf("%lld\n", (long long)r.value);
    printf("trees=%llu ambiguous=%d profile=%s\n",
           (unsigned long long)r.trees, r.ambiguous, aurock_parser_profile());
    aurock_parser_free(p);
    return 0;
}
