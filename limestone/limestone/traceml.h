#ifndef LIMESTONE_TRACEML_H
#define LIMESTONE_TRACEML_H
#include "limestone.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct limestone_traceml_runtime limestone_traceml_runtime;
typedef struct limestone_traceml_value limestone_traceml_value;
typedef struct limestone_traceml_result limestone_traceml_result;
typedef struct limestone_traceml_guard limestone_traceml_guard;
typedef struct limestone_traceml_options {
  size_t step_limit, event_limit;
  int record_trace, record_guards;
  /* Synchronous borrowed callback/userdata; never retained by snapshots. */
  int (*cancelled)(void *);
  void *userdata;
} limestone_traceml_options;
void limestone_traceml_options_default(limestone_traceml_options *);
/* Every returned handle owns its data and has a corresponding destroy function.
 * Runtime/closure/guard snapshots may outlive their source and parent results.
 * Calls are synchronous; independently owned immutable handles can be shared.
 * node_limit bounds the immutable TraceLambda snapshot. */
limestone_traceml_runtime *limestone_traceml_prepare(const char *source,size_t node_limit,limestone_error *);
void limestone_traceml_runtime_destroy(limestone_traceml_runtime *);
limestone_traceml_value *limestone_traceml_integer(int64_t,limestone_error *);
void limestone_traceml_value_destroy(limestone_traceml_value *);
limestone_status limestone_traceml_value_integer(const limestone_traceml_value *,int64_t *result,limestone_error *);
int limestone_traceml_value_callable(const limestone_traceml_value *);
/* Arguments are borrowed immutable values, applied lazily to the final form. */
limestone_traceml_result *limestone_traceml_invoke(const limestone_traceml_runtime *,const limestone_traceml_value *const *arguments,size_t count,const limestone_traceml_options *,limestone_error *);
limestone_traceml_result *limestone_traceml_apply(const limestone_traceml_value *,const limestone_traceml_value *const *arguments,size_t count,const limestone_traceml_options *,limestone_error *);
limestone_traceml_value *limestone_traceml_result_value(const limestone_traceml_result *,limestone_error *);
size_t limestone_traceml_result_guard_count(const limestone_traceml_result *);
limestone_traceml_guard *limestone_traceml_result_guard(const limestone_traceml_result *,size_t index,limestone_error *);
/* Borrowed until result destruction. Empty when tracing was disabled. */
const char *limestone_traceml_result_trace(const limestone_traceml_result *);
void limestone_traceml_result_destroy(limestone_traceml_result *);
int limestone_traceml_guard_expected(const limestone_traceml_guard *);
void limestone_traceml_guard_destroy(limestone_traceml_guard *);
/* Restore the owning lexical/continuation state at the guard safepoint. The
 * backend supplies the actual condition and owns native register/stack recovery. */
limestone_traceml_result *limestone_traceml_resume(const limestone_traceml_guard *,int64_t condition,const limestone_traceml_options *,limestone_error *);

/* Portable CESK-Theta integer tape ABI. This is independent of the source
 * runtime above and of the standalone generated C99 ABI in traceml/runtime.h. */
#define LIMESTONE_TRACEML_TAPE_ABI_V1 1
#define LIMESTONE_TRACEML_TAPE_MAX_INSTRUCTIONS_V1 65536
#define LIMESTONE_TRACEML_TAPE_STACK_LIMIT_V1 512
typedef struct limestone_traceml_tape_v1 limestone_traceml_tape_v1;
typedef struct limestone_traceml_tape_result_v1 limestone_traceml_tape_result_v1;

typedef enum limestone_traceml_tape_opcode_v1 {
  LIMESTONE_TRACEML_TAPE_CONSTANT = 0,
  LIMESTONE_TRACEML_TAPE_LOAD = 1,
  LIMESTONE_TRACEML_TAPE_STORE = 2,
  LIMESTONE_TRACEML_TAPE_LAMBDA = 3,
  LIMESTONE_TRACEML_TAPE_APPLY1 = 4,
  LIMESTONE_TRACEML_TAPE_APPLY2 = 5,
  LIMESTONE_TRACEML_TAPE_APPLY3 = 6,
  LIMESTONE_TRACEML_TAPE_RETURN = 7,
  LIMESTONE_TRACEML_TAPE_TEST = 8,
  LIMESTONE_TRACEML_TAPE_BRANCH = 9,
  LIMESTONE_TRACEML_TAPE_JUMP = 10,
  LIMESTONE_TRACEML_TAPE_ADD = 11,
  LIMESTONE_TRACEML_TAPE_SUB = 12,
  LIMESTONE_TRACEML_TAPE_MUL = 13,
  LIMESTONE_TRACEML_TAPE_DIV = 14,
  LIMESTONE_TRACEML_TAPE_NEG = 15,
  LIMESTONE_TRACEML_TAPE_EQ = 16,
  LIMESTONE_TRACEML_TAPE_NE = 17,
  LIMESTONE_TRACEML_TAPE_LT = 18,
  LIMESTONE_TRACEML_TAPE_LE = 19,
  LIMESTONE_TRACEML_TAPE_GT = 20,
  LIMESTONE_TRACEML_TAPE_GE = 21,
  LIMESTONE_TRACEML_TAPE_PRINT = 22,
  LIMESTONE_TRACEML_TAPE_STOP = 23
} limestone_traceml_tape_opcode_v1;

typedef struct limestone_traceml_tape_instruction_v1 {
  uint32_t opcode;
  int64_t operand;     /* Literal, lexical index, or absolute tape index. */
  int64_t alternative; /* False target for BRANCH; zero otherwise. */
} limestone_traceml_tape_instruction_v1;

typedef struct limestone_traceml_tape_options_v1 {
  size_t step_limit; /* Zero allows no steps, default is 100000. */
  int (*cancelled)(void *); /* Synchronous and borrowed for this call. */
  void *userdata;
} limestone_traceml_tape_options_v1;

/* Checks tape structure, including opcodes and static operands. Stack, lexical
 * scope, dynamic call targets and termination are checked during execution.
 * Both constructors validate and copy their input into an immutable handle. */
limestone_status limestone_traceml_tape_verify_v1(
  const limestone_traceml_tape_instruction_v1 *instructions, size_t count, limestone_error *);
limestone_traceml_tape_v1 *limestone_traceml_tape_create_v1(
  const limestone_traceml_tape_instruction_v1 *instructions, size_t count, limestone_error *);
limestone_traceml_tape_v1 *limestone_traceml_tape_deserialize_v1(
  const uint8_t *bytes, size_t size, limestone_error *);
void limestone_traceml_tape_destroy_v1(limestone_traceml_tape_v1 *);

/* The returned size is exact, or zero for a NULL tape. The serializer writes
 * only on success; capacity must be at least the advertised size. */
size_t limestone_traceml_tape_serialized_size_v1(const limestone_traceml_tape_v1 *);
limestone_status limestone_traceml_tape_serialize_v1(
  const limestone_traceml_tape_v1 *, uint8_t *bytes, size_t capacity, limestone_error *);

void limestone_traceml_tape_options_default_v1(limestone_traceml_tape_options_v1 *);
/* Starts at PC 0, with only the supplied stack cells (bottom first).
 * NULL options select defaults. The result owns its own stack and can
 * outlive the tape. No tracing or native compilation takes place. */
limestone_traceml_tape_result_v1 *limestone_traceml_tape_run_v1(
  const limestone_traceml_tape_v1 *, const int64_t *stack, size_t count,
  const limestone_traceml_tape_options_v1 *, limestone_error *);
size_t limestone_traceml_tape_result_steps_v1(const limestone_traceml_tape_result_v1 *);
int64_t limestone_traceml_tape_result_output_v1(const limestone_traceml_tape_result_v1 *);
/* Borrowed until result destruction. An absent or empty stack yields NULL. */
const int64_t *limestone_traceml_tape_result_stack_v1(
  const limestone_traceml_tape_result_v1 *, size_t *count);
void limestone_traceml_tape_result_destroy_v1(limestone_traceml_tape_result_v1 *);

#ifdef __cplusplus
}
#endif
#endif
