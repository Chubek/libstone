#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <string.h>
#include "limestone/traceml.h"

typedef limestone_traceml_tape_instruction_v1 insn;
typedef limestone_traceml_tape_v1 tape;
typedef limestone_traceml_tape_result_v1 outcome;

static void check_wire_format(void) {
  insn code[] = {
    {LIMESTONE_TRACEML_TAPE_CONSTANT, INT64_MIN, 0},
    {LIMESTONE_TRACEML_TAPE_STOP, 0, 0},
  };
  static const uint8_t golden[] = {
    0x54, 0x4d, 0x4c, 0x54, 1, 0, 0, 0, 2, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0x80, 0, 0, 0, 0, 0, 0, 0, 0,
    23, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
  };
  uint8_t bytes[sizeof golden + 1], before[sizeof bytes];
  limestone_error error;
  size_t stack_count;
  tape *original, *copy;
  outcome *result;

  assert(limestone_traceml_tape_verify_v1(code, 2, &error) == LIMESTONE_OK);
  original = limestone_traceml_tape_create_v1(code, 2, &error);
  assert(original && error.code == LIMESTONE_OK);
  code[0].operand = 1; /* The handle retains the original. */
  assert(limestone_traceml_tape_serialized_size_v1(original) == sizeof golden);
  memset(bytes, 0xaa, sizeof bytes);
  memcpy(before, bytes, sizeof bytes);
  assert(limestone_traceml_tape_serialize_v1(original, bytes, sizeof golden - 1, &error) ==
         LIMESTONE_RESOURCE_LIMIT);
  assert(memcmp(bytes, before, sizeof bytes) == 0);
  assert(limestone_traceml_tape_serialize_v1(original, bytes, sizeof bytes, &error) == LIMESTONE_OK);
  assert(memcmp(bytes, golden, sizeof golden) == 0 && bytes[sizeof golden] == 0xaa);
  limestone_traceml_tape_destroy_v1(original);

  copy = limestone_traceml_tape_deserialize_v1(bytes, sizeof golden, &error);
  assert(copy);
  memset(bytes, 0, sizeof bytes);
  result = limestone_traceml_tape_run_v1(copy, NULL, 0, NULL, &error);
  limestone_traceml_tape_destroy_v1(copy);
  assert(result && error.code == LIMESTONE_OK);
  assert(limestone_traceml_tape_result_steps_v1(result) == 2);
  assert(limestone_traceml_tape_result_stack_v1(result, &stack_count)[0] == INT64_MIN);
  assert(stack_count == 1);
  limestone_traceml_tape_result_destroy_v1(result);

  memcpy(bytes, golden, sizeof golden);
  assert(!limestone_traceml_tape_deserialize_v1(bytes, sizeof golden - 1, &error));
  assert(error.code == LIMESTONE_PARSE);
  assert(!limestone_traceml_tape_deserialize_v1(bytes, sizeof bytes, &error));
  assert(error.code == LIMESTONE_PARSE);
  bytes[4] = 2;
  assert(!limestone_traceml_tape_deserialize_v1(bytes, sizeof golden, &error));
  assert(error.code == LIMESTONE_UNSUPPORTED);
  bytes[4] = 1;
  bytes[12] = 255;
  assert(!limestone_traceml_tape_deserialize_v1(bytes, sizeof golden, &error));
  assert(error.code == LIMESTONE_UNSUPPORTED);
  bytes[11] = 1;
  assert(!limestone_traceml_tape_deserialize_v1(bytes, sizeof golden, &error));
  assert(error.code == LIMESTONE_RESOURCE_LIMIT);
}

static int cancel_second(void *userdata) {
  return ++*(unsigned *)userdata == 2;
}

static void check_execution(void) {
  const insn closure_call[] = {
    {LIMESTONE_TRACEML_TAPE_LAMBDA, 4, 0},
    {LIMESTONE_TRACEML_TAPE_APPLY1, 0, 0},
    {LIMESTONE_TRACEML_TAPE_PRINT, 0, 0},
    {LIMESTONE_TRACEML_TAPE_STOP, 0, 0},
    {LIMESTONE_TRACEML_TAPE_LOAD, 0, 0},
    {LIMESTONE_TRACEML_TAPE_CONSTANT, 2, 0},
    {LIMESTONE_TRACEML_TAPE_ADD, 0, 0},
    {LIMESTONE_TRACEML_TAPE_RETURN, 0, 0},
  };
  const insn loop = {LIMESTONE_TRACEML_TAPE_JUMP, 0, 0};
  const insn invalid_jump = {LIMESTONE_TRACEML_TAPE_JUMP, 1, 0};
  const insn bad_opcode = {256 + LIMESTONE_TRACEML_TAPE_STOP, 0, 0};
  const insn stack_underflow[] = {
    {LIMESTONE_TRACEML_TAPE_ADD, 0, 0},
    {LIMESTONE_TRACEML_TAPE_STOP, 0, 0},
  };
  const int64_t input[] = {40};
  limestone_traceml_tape_options_v1 options;
  limestone_error error;
  size_t stack_count = 9;
  unsigned callbacks = 0;
  tape *program = limestone_traceml_tape_create_v1(closure_call, 8, &error);
  outcome *result;
  assert(program);
  result = limestone_traceml_tape_run_v1(program, input, 1, NULL, NULL);
  assert(result && limestone_traceml_tape_result_output_v1(result) == 42);
  assert(limestone_traceml_tape_result_steps_v1(result) == 8);
  assert(!limestone_traceml_tape_result_stack_v1(result, &stack_count) && stack_count == 0);
  limestone_traceml_tape_result_destroy_v1(result);
  limestone_traceml_tape_destroy_v1(program);

  program = limestone_traceml_tape_create_v1(&loop, 1, NULL);
  assert(program);
  limestone_traceml_tape_options_default_v1(&options);
  assert(options.step_limit == 100000);
  options.step_limit = 0;
  assert(!limestone_traceml_tape_run_v1(program, NULL, 0, &options, &error));
  assert(error.code == LIMESTONE_RESOURCE_LIMIT);
  options.step_limit = 10;
  options.cancelled = cancel_second;
  options.userdata = &callbacks;
  assert(!limestone_traceml_tape_run_v1(program, NULL, 0, &options, &error));
  assert(error.code == LIMESTONE_INTERRUPTED && callbacks == 2);
  assert(!limestone_traceml_tape_run_v1(program, input, 513, NULL, &error));
  assert(error.code == LIMESTONE_RESOURCE_LIMIT);
  limestone_traceml_tape_destroy_v1(program);

  assert(!limestone_traceml_tape_create_v1(&invalid_jump, 1, &error));
  assert(error.code == LIMESTONE_INVALID_ARGUMENT && strstr(error.message, "pc 0"));
  assert(limestone_traceml_tape_verify_v1(&bad_opcode, 1, NULL) == LIMESTONE_UNSUPPORTED);
  assert(limestone_traceml_tape_verify_v1(NULL, 0, NULL) == LIMESTONE_INVALID_ARGUMENT);
  assert(limestone_traceml_tape_verify_v1(&loop, LIMESTONE_TRACEML_TAPE_MAX_INSTRUCTIONS_V1 + 1, NULL) ==
         LIMESTONE_RESOURCE_LIMIT);
  program = limestone_traceml_tape_create_v1(stack_underflow, 2, NULL);
  assert(program);
  assert(!limestone_traceml_tape_run_v1(program, NULL, 0, NULL, &error));
  assert(error.code == LIMESTONE_INVALID_ARGUMENT && strstr(error.message, "underflow"));
  limestone_traceml_tape_destroy_v1(program);
}

int main(void) {
  check_wire_format();
  check_execution();
  return 0;
}
