#ifndef TRIA_META_H
#define TRIA_META_H
#include "tria.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Lower the dialect's captures into builder using the constructors in tria.h.
   Return nonzero on success. The SDK owns builder during the call and
   finalizes it afterward; do not free it or call tr_finish on it.

   Source is a read-only, NUL-terminated copy of length bytes. The read-only
   tree is in preorder; each node's [begin,end) is a half-open byte span in
   source and next is the index after its subtree. Source, tree, and rule
   names are borrowed for this call only. Context is passed through unchanged.

   Error is always non-NULL and initially zeroed. To reject a capture, return
   zero and set message and a byte offset (for example, node.begin). The SDK
   computes the one-based line and byte column; offsets past length are
   reported at end of source. Without a message, the SDK reports a builder
   error if validation finds one, or a generic lowering failure, at the
   offset supplied by the callback (zero by default). */
typedef int (*tr_meta_lower_fn)(tr_grammar *builder, const char *source,
                               size_t length, const tr_tree *tree,
                               void *context, tr_error *error);

/* Parse and lower a grammar written in Tria's default grammar syntax. Both
   entry points consume all length bytes, subject to Tria's parser limits.
   Source need not be terminated and may be NULL only if length is zero.
   Embedded NUL is rejected at its byte offset. On success, the caller owns
   the finished grammar and releases it with tr_free. It does not borrow
   from source, the dialect, or context. On failure, return NULL and populate
   error if non-NULL. Destination builder errors without a source position
   are reported at offset zero. */
tr_grammar *tr_meta_compile(const void *source, size_t length, tr_error *error);

/* Use a caller-owned, finished dialect grammar to parse the grammar source.
   NULL start selects the dialect's first rule. Lower is required and runs
   once, only after a successful parse. Keep dialect alive for this call. */
tr_grammar *tr_meta_compile_with(const tr_grammar *dialect, const char *start,
                                tr_meta_lower_fn lower, void *context,
                                const void *source, size_t length,
                                tr_error *error);

#ifdef __cplusplus
}
#endif
#endif
