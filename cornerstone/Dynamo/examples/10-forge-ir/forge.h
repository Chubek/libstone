/* C11 ABI declaration for the "forge" IR. Declarations only; the
 * implementation is generated from the public semantic declaration by the
 * generic Dynamo IR generator (a03::generate_c11) -- no hardcoded opcodes.
 * This is a stable FFI surface (tourchstone/xbind). */
#ifndef DYNAMO_FORGE_H
#define DYNAMO_FORGE_H
#include <stdint.h>
#include <stddef.h>

typedef struct dynamo_forge_op_desc {
    const char *name;
    uint32_t operand_count;
    uint32_t result_count;
    uint64_t stable_id;
} dynamo_forge_op_desc;

typedef struct dynamo_forge_program dynamo_forge_program;

const dynamo_forge_op_desc *dynamo_forge_op_descriptors(size_t *count); /* 34 ops */
const dynamo_forge_op_desc *dynamo_forge_find_op(const char *name);
dynamo_forge_program *dynamo_forge_program_create(void);
void dynamo_forge_program_destroy(dynamo_forge_program *p);
int dynamo_forge_verify(const dynamo_forge_program *p);

#endif /* DYNAMO_FORGE_H */
