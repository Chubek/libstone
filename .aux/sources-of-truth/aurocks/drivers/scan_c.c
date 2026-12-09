/* A scanner built from the same terminal DFAs as the GLR parser.
 *
 * Aurocks does not need this pass: the parser matches terminals directly.
 * The example shows how a host that wants tokens can reuse the generated
 * DFA tables and the %ignore layout rule.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "calc.c"

int main(int argc, char **argv) {
    const char *text = argc > 1 ? argv[1] : "1+2*3";
    AurockParse p;
    memset(&p, 0, sizeof p);
    p.input = (const unsigned char *)text;
    p.len = strlen(text);

    size_t pos = 0;
    while (pos < p.len) {
        pos = aurock_skip_ignore(&p, pos);
        if (pos >= p.len) break;
        AurockMatches m;
        memset(&m, 0, sizeof m);
        aurock_matches(&p, pos, &m);
        int best = -1, best_len = 0;
        for (size_t i = 0; i < m.n; ++i) {
            if (m.v[i].len > best_len ||
                (m.v[i].len == best_len && (best < 0 || m.v[i].term < best))) {
                best = m.v[i].term;
                best_len = m.v[i].len;
            }
        }
        if (best < 0) {
            fprintf(stderr, "scan error at byte %zu\n", pos);
            free(m.v);
            return 1;
        }
        char name[64];
        aurock_term_name(best, name, sizeof name);
        printf("%s %.*s\n", name, best_len, text + pos);
        pos += (size_t)best_len;
        free(m.v);
    }
    return 0;
}
