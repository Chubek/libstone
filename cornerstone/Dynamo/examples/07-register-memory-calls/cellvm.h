#ifndef DYNAMO_EXAMPLE_CELLVM_H
#define DYNAMO_EXAMPLE_CELLVM_H
/* Illustrative C11 ABI declaration only. Execution uses Dynamo's C++ API/CLI. */
#include <stdint.h>
typedef struct cellvm_program cellvm_program;
int cellvm_run(const cellvm_program *program, uint64_t instruction_budget, int64_t *result);
#endif
