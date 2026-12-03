#ifndef DYNAMO_EXAMPLE_STACKCELL_H
#define DYNAMO_EXAMPLE_STACKCELL_H
/* Illustrative C11 ABI declaration only. Execution uses Dynamo's C++ API/CLI. */
#include <stdint.h>
typedef struct stackcell_program stackcell_program;
int stackcell_run(const stackcell_program *program, uint64_t instruction_budget, int32_t *result);
#endif
