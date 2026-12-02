/* Illustrative C11 ABI declaration. No implementation is required. */
#ifndef DYNAMO_TREEDIALECT_H
#define DYNAMO_TREEDIALECT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct dynamo_tree  dynamo_tree;
typedef struct dynamo_expr  dynamo_expr;

dynamo_tree *dynamo_tree_create(const char *dialect);
void         dynamo_tree_destroy(dynamo_tree *t);
dynamo_expr *dynamo_tree_make(dynamo_tree *t, const char *op,
                             const dynamo_expr **operands, size_t count);
int          dynamo_tree_saturate(dynamo_tree *t, const char *cost_contract);
int          dynamo_tree_extract(dynamo_tree *t, dynamo_expr **out);
int          dynamo_tree_verify(const dynamo_tree *t);

#ifdef __cplusplus
}
#endif

#endif /* DYNAMO_TREEDIALECT_H */
