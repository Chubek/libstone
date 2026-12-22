#ifndef TRIA_SDK_H
#define TRIA_SDK_H
#include "tria_embed.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Convert a successful parse to a value. Reducers run once per captured
   rule, visiting sibling subtrees right to left before their parent. The
   reducer receives direct child values in source order. The node and its
   matched bytes are borrowed from the document. */
typedef struct {
    const tr_node *node;
    const char *text;
    size_t length;
    void *const *children;
    size_t count;
} tr_capture;

/* Return nonzero on success and store the result in *value (initially NULL).
   On failure, *message may point to a diagnostic valid until the next SDK
   callback or the end of the call. Child values are borrowed; the result
   must be independently owned if it refers to a child. */
typedef int (*tr_reduce_fn)(void *context, const tr_capture *capture,
                            void **value, const char **message);
typedef void (*tr_release_fn)(void *context, void *value);

/* Reduce an existing document without reparsing it. If release is supplied,
   it is called for all non-NULL intermediate values after their parent is
   reduced, and for all remaining values on failure. The caller owns the root
   result on success. On failure, *out is NULL and error points at the
   rejected capture if the reducer supplied the failure. */
int tr_document_fold(const tr_document *document, tr_reduce_fn reduce,
                     tr_release_fn release, void *context, void **out,
                     tr_error *error);

#ifdef __cplusplus
}
#endif
#endif
