#include <traceml/runtime.h>

#include <inttypes.h>
#include <stdio.h>

extern traceml_entry_v1 traceml_generated_w6_fixture_run;

static const struct {
  int64_t input;
  traceml_status status;
  int64_t value;
  uint32_t offset, line, column;
} cases[] = {
#include "traceml-w6-cases.h"
};

int main(void) {
  size_t i;
  for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
    const int64_t sentinel = -37;
    int64_t value = sentinel;
    traceml_error error = {0};
    traceml_status status = traceml_generated_w6_fixture_run(&cases[i].input, 1, NULL, &value, &error);
    if (status != cases[i].status || error.status != status ||
        value != (cases[i].status == TRACEML_OK ? cases[i].value : sentinel) ||
        error.offset != cases[i].offset || error.line != cases[i].line || error.column != cases[i].column) {
      fprintf(stderr, "seed 0xb98c2f4d592a10e3, case %zu, input %" PRId64
              ": status %d, value %" PRId64 ", site %" PRIu32 ":%" PRIu32 " (byte %" PRIu32 ")\n",
              i, cases[i].input, (int)status, value, error.line, error.column, error.offset);
      return 1;
    }
  }
  return 0;
}
