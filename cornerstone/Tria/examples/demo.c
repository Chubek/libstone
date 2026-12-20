#include "tria.h"
#include <stdio.h>

static const char source[] =
    "sum = atom ('+' atom)* ;"
    "atom = number | '(' sum ')' ;"
    "number = [0-9]+ ;";

int main(int argc, char **argv) {
    if (argc < 2 || argc > 3) {
        fprintf(stderr, "usage: %s INPUT [GRAMMAR]\n", argv[0]);
        return 2;
    }
    tr_error e;
    tr_tree t;
    tr_grammar *g = argc == 3 ? tr_file(argv[2], &e) : tr_compile(source, &e);
    if (!g || !tr_parse(g, NULL, argv[1], &t, &e)) {
        fprintf(stderr, "%s %zu:%zu: %s\n", g ? "input" : "grammar",
                e.line, e.column, e.message);
        tr_free(g);
        return 1;
    }
    for (size_t i = 0; i < t.count; i++) {
        tr_node n = t.nodes[i];
        printf("%s [%zu,%zu) ", n.name, n.begin, n.end);
        fwrite(argv[1] + n.begin, 1, n.end - n.begin, stdout);
        putchar('\n');
    }
    tr_drop(&t);
    tr_free(g);
    return 0;
}
