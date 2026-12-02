/* Illustrative C11 ABI declaration. No implementation is required. */
#ifndef DYNAMO_STACKVM_H
#define DYNAMO_STACKVM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct dynamo_vm   dynamo_vm;
typedef struct dynamo_frame dynamo_frame;

dynamo_vm    *dynamo_vm_create(size_t stack_capacity);
void          dynamo_vm_destroy(dynamo_vm *vm);
int           dynamo_vm_push(dynamo_vm *vm, int64_t value);
int           dynamo_vm_pop(dynamo_vm *vm, int64_t *out);
int           dynamo_vm_execute(dynamo_vm *vm, const uint8_t *bytecode, size_t size);
size_t        dynamo_vm_stack_depth(const dynamo_vm *vm);

#ifdef __cplusplus
}
#endif

#endif /* DYNAMO_STACKVM_H */
