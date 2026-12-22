#ifndef TRIA_H
#define TRIA_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct tr_grammar tr_grammar;
typedef struct tr_expr tr_expr;
typedef struct {
    size_t offset, line, column;
    char message[160];
} tr_error;
/* Preorder. next is the index just after this subtree. */
typedef struct {
    const char *name;
    size_t begin, end, next;
} tr_node;
typedef struct {
    tr_node *nodes;
    size_t count;
} tr_tree;

/* Text rules use '=' or '<-' and end in ';'. Ordered choice uses '|' or '/'. */
tr_grammar *tr_compile(const char *source, tr_error *error);
tr_grammar *tr_file(const char *path, tr_error *error);
void tr_free(tr_grammar *g);

/* Builder. Expressions belong to their grammar. Finish before parsing. */
tr_grammar *tr_new(void);
tr_expr *tr_lit(tr_grammar *, const char *);
tr_expr *tr_set(tr_grammar *, const char *ranges);
tr_expr *tr_any(tr_grammar *);
tr_expr *tr_ref(tr_grammar *, const char *);
tr_expr *tr_seq(tr_grammar *, tr_expr *, tr_expr *);
tr_expr *tr_alt(tr_grammar *, tr_expr *, tr_expr *);
tr_expr *tr_many(tr_grammar *, tr_expr *);
tr_expr *tr_some(tr_grammar *, tr_expr *);
tr_expr *tr_opt(tr_grammar *, tr_expr *);
tr_expr *tr_not(tr_grammar *, tr_expr *);
tr_expr *tr_peek(tr_grammar *, tr_expr *);
int tr_rule(tr_grammar *, const char *name, tr_expr *);
int tr_finish(tr_grammar *, tr_error *);

/* NULL start selects the first rule. Input is a NUL-terminated byte string.
   The caller provides an unused out. Success consumes all input; failure
   leaves out empty and reports a diagnostic if error is non-NULL.
   Left recursion and successful empty iterations are errors when reached.
   A mismatch may include multiple expectations at the furthest failure.
   The tree borrows names from g. Release the tree before freeing g. */
int tr_parse(const tr_grammar *g, const char *start, const char *input,
             tr_tree *out, tr_error *error);
void tr_drop(tr_tree *);
#ifdef __cplusplus
}
#endif
#endif
