#include "tria.h"

#include <stdio.h>

int main(int argc, char **argv) {
    static const struct {
        const char *input;
        int valid;
    } cases[] = {
        {"module {}", 1},
        {"# header\nmodule {\n"
         "  %x = arith.constant() : () -> (i32);\n"
         "  %y, %z = example.split(%x) : (i32) -> (i32, i32);\n"
         "  io.print(%y); # side effect\n"
         "}", 1},
        {"modulex {}", 0},
        {"module { add(%x); }", 0},
        {"module { %x = foo.bar(%a) }", 0},
        {"module { foo.bar(%x,); }", 0},
        {"module { foo.bar() : (i32) -> (i32,); }", 0},
        {"module {} trailing", 0},
    };
    tr_error error = {0};
    tr_grammar *grammar;
    size_t i;
    int failed = 0;
    if (argc != 2) {
        fprintf(stderr, "usage: %s path/to/mlvm.tria\n", argv[0]);
        return 2;
    }
    grammar = tr_file(argv[1], &error);
    if (!grammar) {
        fprintf(stderr, "grammar error at %zu:%zu: %s\n",
                error.line, error.column, error.message);
        return 1;
    }
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        tr_tree tree = {0};
        int valid = tr_parse(grammar, NULL, cases[i].input, &tree, &error);
        if (!!valid != cases[i].valid) {
            fprintf(stderr, "case %zu: expected %s, got %s (%s)\n", i,
                    cases[i].valid ? "accept" : "reject",
                    valid ? "accept" : "reject", valid ? "" : error.message);
            failed = 1;
        }
        tr_drop(&tree);
    }
    tr_free(grammar);
    return failed;
}
