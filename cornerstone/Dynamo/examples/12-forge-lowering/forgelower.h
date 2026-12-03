/* C11 ABI declaration for the "forgelower" IR. Declarations only; the
 * implementation is generated from the public semantic declaration by the
 * generic Dynamo IR generator (a03::generate_c11) -- no hardcoded opcodes.
 * This is a stable FFI surface (tourchstone/xbind). */
#ifndef DYNAMO_FORGELOWER_H
#define DYNAMO_FORGELOWER_H
#include <stdint.h>
#include <stddef.h>

typedef struct dynamo_forgelower_op_desc {
    const char *name;
    uint32_t operand_count;
    uint32_t result_count;
    uint64_t stable_id;
} dynamo_forgelower_op_desc;

typedef struct dynamo_forgelower_program dynamo_forgelower_program;

const dynamo_forgelower_op_desc *dynamo_forgelower_op_descriptors(size_t *count); /* 34 ops */
const dynamo_forgelower_op_desc *dynamo_forgelower_find_op(const char *name);
dynamo_forgelower_program *dynamo_forgelower_program_create(void);
void dynamo_forgelower_program_destroy(dynamo_forgelower_program *p);
int dynamo_forgelower_verify(const dynamo_forgelower_program *p);

#endif /* DYNAMO_FORGELOWER_H */
