#include "xtl_dialect.h"
#include "internal.h"

#include <tria_embed.h>

struct Xtl_DialectGrammar {
    tr_grammar *parser;
};

struct Xtl_DialectTree {
    tr_document *document;
};

int Xtl_DialectCompile(Xtl_Interp *interp, const Xtl_Dialect *dialect,
                       Xtl_DialectGrammar **out) {
    if (!out) return Xtl_SetError(interp, "missing dialect grammar output");
    *out = NULL;
    if (!dialect || !dialect->Grammar)
        return Xtl_SetError(interp, "missing dialect grammar");
    if (dialect->Type != XTL_DIALECT_EBNF)
        return Xtl_SetError(interp, "unsupported dialect type");

    tr_error error = {0};
    tr_grammar *parser = tr_compile(dialect->Grammar, &error);
    if (!parser) {
        return Xtl_SetError(interp,
                            "dialect grammar at line %zu, column %zu (byte %zu): %s",
                            error.line, error.column, error.offset, error.message);
    }

    Xtl_DialectGrammar *grammar = dt_malloc(sizeof(*grammar));
    if (!grammar) {
        tr_free(parser);
        return Xtl_SetError(interp, "out of memory compiling dialect grammar");
    }
    grammar->parser = parser;
    *out = grammar;
    return XTL_OK;
}

int Xtl_DialectParse(Xtl_Interp *interp, const Xtl_DialectGrammar *grammar,
                     const char *source, size_t length, Xtl_DialectTree **out) {
    if (!out) return Xtl_SetError(interp, "missing dialect tree output");
    *out = NULL;
    if (!grammar) return Xtl_SetError(interp, "missing compiled dialect grammar");
    if (!source && length) return Xtl_SetError(interp, "missing dialect source");

    tr_error error = {0};
    tr_document *document = tr_document_parse(grammar->parser, NULL, source, length, &error);
    if (!document) {
        return Xtl_SetError(interp,
                            "dialect source at line %zu, column %zu (byte %zu): %s",
                            error.line, error.column, error.offset, error.message);
    }

    Xtl_DialectTree *tree = dt_malloc(sizeof(*tree));
    if (!tree) {
        tr_document_free(document);
        return Xtl_SetError(interp, "out of memory parsing dialect source");
    }
    tree->document = document;
    *out = tree;
    return XTL_OK;
}

int Xtl_DialectValidate(Xtl_Interp *interp, const Xtl_DialectGrammar *grammar,
                        const char *source, size_t length) {
    Xtl_DialectTree *tree;
    int status = Xtl_DialectParse(interp, grammar, source, length, &tree);
    Xtl_DialectTreeFree(tree);
    return status;
}

void Xtl_DialectGrammarFree(Xtl_DialectGrammar *grammar) {
    if (!grammar) return;
    tr_free(grammar->parser);
    dt_free(grammar);
}

void Xtl_DialectTreeFree(Xtl_DialectTree *tree) {
    if (!tree) return;
    tr_document_free(tree->document);
    dt_free(tree);
}

size_t Xtl_DialectCaptureCount(const Xtl_DialectTree *tree) {
    return tree ? tr_document_tree(tree->document)->count : 0;
}

int Xtl_DialectCaptureAt(const Xtl_DialectTree *tree, size_t index,
                         Xtl_DialectCapture *out) {
    if (!out || index >= Xtl_DialectCaptureCount(tree)) return XTL_ERROR;
    const tr_node *node = &tr_document_tree(tree->document)->nodes[index];
    *out = (Xtl_DialectCapture){node->name, node->begin, node->end, node->next};
    return XTL_OK;
}
