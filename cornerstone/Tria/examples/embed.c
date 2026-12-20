#include "tria_embed.h"
#include <stdio.h>

static tr_document *read_setting(tr_error *error) {
    static const char grammar[] =
        "setting = key ' '* '=' ' '* value;"
        "key = [a-z]+;"
        "value = [0-9]+;";
    const char input[] = {'p', 'o', 'r', 't', ' ', '=', ' ', '8', '0', '8', '0'};

    tr_grammar *g = tr_compile(grammar, error);
    if (!g) return NULL;

    tr_document *doc = tr_document_parse(g, "setting", input, sizeof input, error);
    tr_free(g);
    return doc;
}

int main(void) {
    tr_error error;
    tr_document *doc = read_setting(&error);
    if (!doc) {
        fprintf(stderr, "%zu:%zu: %s\n", error.line, error.column, error.message);
        return 1;
    }

    const tr_tree *tree = tr_document_tree(doc);
    const char *input = tr_document_input(doc, NULL);
    for (size_t i = 1; i < tree->nodes[0].next; i = tree->nodes[i].next) {
        const tr_node *node = &tree->nodes[i];
        printf("%s: ", node->name);
        fwrite(input + node->begin, 1, node->end - node->begin, stdout);
        putchar('\n');
    }

    tr_document_free(doc);
    return 0;
}
