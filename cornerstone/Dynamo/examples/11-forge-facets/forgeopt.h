/* C11 ABI declaration for the "forgeopt" IR. Declarations only; the
 * implementation is generated from the public semantic declaration by the
 * generic Dynamo IR generator (a03::generate_c11) -- no hardcoded opcodes.
 * This is a stable FFI surface (tourchstone/xbind). */
#ifndef DYNAMO_FORGEOPT_H
#define DYNAMO_FORGEOPT_H
#include <stdint.h>
#include <stddef.h>

typedef struct dynamo_forgeopt_op_desc {
    const char *name;
    uint32_t operand_count;
    uint32_t result_count;
    uint64_t stable_id;
} dynamo_forgeopt_op_desc;

typedef struct dynamo_forgeopt_program dynamo_forgeopt_program;

const dynamo_forgeopt_op_desc *dynamo_forgeopt_op_descriptors(size_t *count); /* 34 ops */
const dynamo_forgeopt_op_desc *dynamo_forgeopt_find_op(const char *name);
dynamo_forgeopt_program *dynamo_forgeopt_program_create(void);
void dynamo_forgeopt_program_destroy(dynamo_forgeopt_program *p);
int dynamo_forgeopt_verify(const dynamo_forgeopt_program *p);

#endif /* DYNAMO_FORGEOPT_H */
