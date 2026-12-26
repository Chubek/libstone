#ifndef MACHINA_C_H
#define MACHINA_C_H
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

#define MACHINA_ABI_VERSION 1u
typedef struct machina_project machina_project;
typedef struct machina_program machina_program;
typedef struct machina_execution machina_execution;

typedef enum machina_tier {
    MACHINA_REFERENCE=0, MACHINA_BASELINE=1, MACHINA_OPTIMIZED=2, MACHINA_ADAPTIVE=3
} machina_tier;
typedef enum machina_status {
    MACHINA_RUNNING=0, MACHINA_HALTED=1, MACHINA_TRAPPED=2, MACHINA_YIELDED=3
} machina_status;
typedef enum machina_error {
    MACHINA_NO_ERROR=0, MACHINA_STACK_UNDERFLOW=1, MACHINA_STACK_OVERFLOW=2,
    MACHINA_BOUNDS=3, MACHINA_DIVIDE_BY_ZERO=4, MACHINA_REQUIREMENT=5,
    MACHINA_EXPLICIT_TRAP=6, MACHINA_BAD_PC=7, MACHINA_BAD_EFFECT=8, MACHINA_INTERNAL=9
} machina_error;
typedef struct machina_snapshot {
    uint64_t pc, steps, result, stack_depth;
    uint32_t status, error;
} machina_snapshot;

/* Fallible calls return NULL or -1 on host failure. They clear the previous
 * thread-local error on entry. The pointer from machina_last_error() is valid
 * until the next fallible call in the same thread. */
unsigned machina_abi_version(void);
const char *machina_last_error(void);
machina_project *machina_project_open(const char *manifest);
void machina_project_close(machina_project *);
machina_program *machina_compile(machina_project *,const char *source);
machina_program *machina_assemble(machina_project *,const char *assembly);
machina_program *machina_program_load(machina_project *,const char *file);
int machina_program_save(const machina_program *,const char *file);
void machina_program_free(machina_program *);
machina_execution *machina_execution_new(const machina_program *);
void machina_execution_free(machina_execution *);
/* A return value of zero includes traps and fuel exhaustion; inspect a snapshot
 * for the VM status. Each call may choose a new tier. Zero fuel yields a
 * nonterminal execution without advancing it; halted and trapped states persist. */
int machina_execution_run(machina_execution *,machina_tier,uint64_t fuel);
int machina_execution_snapshot(const machina_execution *,machina_snapshot *);
int machina_execution_slot(const machina_execution *,uint64_t index,uint64_t *value);
int machina_execution_memory(const machina_execution *,uint64_t index,uint64_t *value);
#ifdef __cplusplus
}
#endif
#endif
