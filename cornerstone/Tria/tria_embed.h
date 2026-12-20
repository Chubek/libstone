#ifndef TRIA_EMBED_H
#define TRIA_EMBED_H
#include "tria.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct tr_document tr_document;

/* Parse all length bytes with a finished grammar; NULL start selects the
   first rule. Input need not be terminated and may be NULL only if length is
   zero. An embedded NUL is rejected at its byte offset. Returns NULL on
   failure, with a diagnostic if error is non-NULL.

   The document owns its copied input, tree, and rule names. The caller may
   release or reuse the input and grammar after this call returns. */
tr_document *tr_document_parse(const tr_grammar *g, const char *start,
                               const void *input, size_t length, tr_error *error);

/* Release the document and invalidate all views into it. NULL is allowed. */
void tr_document_free(tr_document *doc);

/* Read-only view until the document is freed. Do not modify its nodes or
   pass the tree to tr_drop. Returns NULL for a NULL document. */
const tr_tree *tr_document_tree(const tr_document *doc);

/* Read-only view until the document is freed; includes a trailing NUL after
   the original bytes. If length is non-NULL, set it to the original length.
   A NULL document returns NULL and sets the optional length to zero. */
const char *tr_document_input(const tr_document *doc, size_t *length);

#ifdef __cplusplus
}
#endif
#endif
