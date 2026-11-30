#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include "traceml/runtime.h"

int main(void) {
  traceml_node_v1 nodes[] = {
    {TRACEML_LOCAL, 0, 0, 0, 0, 1, 1, 2},
    {TRACEML_LAMBDA, 0, 1, 0, 0, 0, 1, 1},
    {TRACEML_BEGIN, 0, 2, 0, 0, 3, 2, 1},
  };
  uint32_t edges[] = {0, 1};
  uint32_t forms[] = {1};
  traceml_module_v1 module = {TRACEML_ABI_V1, nodes, 3, edges, 2, forms, 1};
  traceml_error error;
  const int64_t input = -17;
  int64_t result = 123;

  assert(traceml_verify_v1(&module, &error) == TRACEML_OK);
  assert(error.status == TRACEML_OK && !error.steps && !error.line);
  assert(traceml_run_v1(&module, &input, 1, NULL, &result, &error) == TRACEML_OK);
  assert(result == input);

  forms[0] = 2; /* The same local is now also reachable without a binder. */
  assert(traceml_verify_v1(&module, &error) == TRACEML_INVALID_PROGRAM);
  assert(error.line == 2 && error.column == 1 && !error.steps);
  assert(traceml_run_v1(&module, NULL, 0, NULL, &result, &error) == TRACEML_INVALID_PROGRAM);
  assert(result == input && !error.steps);
  forms[0] = 1;
  nodes[0].lexical_index = UINT32_MAX;
  assert(traceml_verify_v1(&module, &error) == TRACEML_INVALID_PROGRAM);
  nodes[0].lexical_index = 0;
  edges[0] = 1; /* Cycle/forward references are invalid at any scope. */
  assert(traceml_verify_v1(&module, &error) == TRACEML_INVALID_PROGRAM);
  assert(error.line == 1 && error.column == 1);
  edges[0] = 0;
  module.abi = 2;
  assert(traceml_verify_v1(&module, &error) == TRACEML_INVALID_PROGRAM);
  assert(!error.line && !error.steps);
  assert(traceml_verify_v1(NULL, NULL) == TRACEML_INVALID_ARGUMENT);
  return 0;
}
