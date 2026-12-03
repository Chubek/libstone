/* C11 ABI declaration for the "wave" IR. Declarations only; the implementation
 * is generated from the public semantic declaration (dialect.sem.json) by the
 * generic Dynamo IR generator. No opcodes are hardcoded here or in Dynamo C++.
 * This header is a stable FFI surface (tourchstone/xbind). */
#ifndef DYNAMO_WAVE_H
#define DYNAMO_WAVE_H
#include <stdint.h>
#include <stddef.h>

typedef struct dynamo_wave_op_desc {
    const char *name;          /* stable operation identifier */
    uint32_t operand_count;
    uint32_t result_count;
    uint64_t stable_id;        /* deterministic content id */
} dynamo_wave_op_desc;

typedef struct dynamo_wave_program dynamo_wave_program;

/* Descriptors are emitted for every declared operation, without host changes. */
const dynamo_wave_op_desc *dynamo_wave_op_descriptors(size_t *count);
const dynamo_wave_op_desc *dynamo_wave_find_op(const char *name);

dynamo_wave_program *dynamo_wave_program_create(void);
void dynamo_wave_program_destroy(dynamo_wave_program *p);
int dynamo_wave_verify(const dynamo_wave_program *p); /* structural verifier */
int64_t dynamo_wave_interpret_i32(const dynamo_wave_program *p,
                                  const int64_t *inputs, size_t n);

#endif /* DYNAMO_WAVE_H */
