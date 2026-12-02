/* Illustrative C11 ABI declaration. No implementation is required. */
#ifndef DYNAMO_THREEADDR_H
#define DYNAMO_THREEADDR_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct dynamo_ir    dynamo_ir;
typedef struct dynamo_facet dynamo_facet;

typedef enum dynamo_ir_kind {
    DYNAMO_IR_LINEAR = 0
} dynamo_ir_kind;

dynamo_ir *dynamo_ir_create(const char *name, dynamo_ir_kind kind);
void       dynamo_ir_destroy(dynamo_ir *ir);
int        dynamo_ir_load_contract(dynamo_ir *ir, const char *path);
int        dynamo_ir_run_facet(dynamo_ir *ir, const dynamo_facet *facet, void *result);
size_t     dynamo_ir_node_count(const dynamo_ir *ir);

#ifdef __cplusplus
}
#endif

#endif /* DYNAMO_THREEADDR_H */
