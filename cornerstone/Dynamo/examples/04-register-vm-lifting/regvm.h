/* Illustrative C11 ABI declaration. No implementation is required. */
#ifndef DYNAMO_REGVM_H
#define DYNAMO_REGVM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct dynamo_module  dynamo_module;
typedef struct dynamo_region  dynamo_region;

dynamo_module *dynamo_module_create(const char *name);
void           dynamo_module_destroy(dynamo_module *m);
int            dynamo_module_add_region(dynamo_module *m, const char *name,
                                        const uint8_t *bytes, size_t size);
int            dynamo_module_lift(dynamo_module *m, dynamo_region *out);
int            dynamo_module_analyse(dynamo_module *m, const char *contract);

#ifdef __cplusplus
}
#endif

#endif /* DYNAMO_REGVM_H */
