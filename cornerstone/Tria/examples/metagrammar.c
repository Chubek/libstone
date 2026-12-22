#include "tria_meta.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *copy_capture(const char *source, const tr_node *node) {
    size_t length = node->end - node->begin;
    char *text = malloc(length + 1);
    if (text) {
        memcpy(text, source + node->begin, length);
        text[length] = '\0';
    }
    return text;
}

/* Both dialects capture the same name and word, in the same order. Their
   punctuation is handled entirely by the dialect grammars below. */
static int lower_definitions(tr_grammar *builder, const char *source, size_t length,
                             const tr_tree *tree, void *context, tr_error *error) {
    (void)length;
    (void)context;
    for (size_t i = 1; i < tree->count; i = tree->nodes[i].next) {
        const tr_node *name_node = &tree->nodes[i + 1];
        const tr_node *word_node = &tree->nodes[name_node->next];
        error->offset = name_node->begin;
        char *name = copy_capture(source, name_node);
        char *word = copy_capture(source, word_node);
        if (!name || !word)
            snprintf(error->message, sizeof error->message, "out of memory");
        int ok = name && word && tr_rule(builder, name, tr_lit(builder, word));
        free(word);
        free(name);
        if (!ok) return 0;
    }
    return 1;
}

static int run_dialect(const char *syntax, const char *definition, const char *input) {
    tr_error error;
    tr_grammar *dialect = tr_compile(syntax, &error);
    if (!dialect) {
        fprintf(stderr, "dialect %zu:%zu: %s\n", error.line, error.column, error.message);
        return 0;
    }
    tr_grammar *grammar = tr_meta_compile_with(dialect, NULL, lower_definitions,
                                              NULL, definition, strlen(definition), &error);
    tr_free(dialect);
    if (!grammar) {
        fprintf(stderr, "definition %zu:%zu: %s\n", error.line, error.column, error.message);
        return 0;
    }
    tr_tree tree;
    int ok = tr_parse(grammar, NULL, input, &tree, &error);
    if (ok) {
        printf("%s matches %s as %s\n", definition, input, tree.nodes[0].name);
        tr_drop(&tree);
    } else {
        fprintf(stderr, "input %zu:%zu: %s\n", error.line, error.column, error.message);
    }
    tr_free(grammar);
    return ok;
}

int main(void) {
    const char assignment[] =
        "dialect <- definition+;"
        "definition <- name ' := ' word ';' ' '*;"
        "name <- [a-z]+; word <- [A-Za-z]+;";
    const char arrow[] =
        "dialect <- definition+;"
        "definition <- '<' name '> -> ' word ';' ' '*;"
        "name <- [a-z]+; word <- [A-Za-z]+;";
    return run_dialect(assignment, "greeting := hello; reply := hi;", "hello") &&
           run_dialect(arrow, "<greeting> -> hello; <reply> -> hi;", "hello") ? 0 : 1;
}
