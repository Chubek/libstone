#include <traceml/sdk.h>

#if defined(FIXTURE_missing)
TRACEML_SDK_EXPORT int not_an_sdk_plugin(void) { return 0; }
#else

static int32_t copy(const uint8_t *input, size_t size, const traceml_sdk_sink_v1 *output,
                    const traceml_sdk_sink_v1 *diagnostics) {
  (void)diagnostics;
  return output->write(output->ctx, input, size);
}

static int32_t reject(const uint8_t *input, size_t size, const traceml_sdk_sink_v1 *output,
                      const traceml_sdk_sink_v1 *diagnostics) {
  const uint8_t msg[] = "cannot check this property";
  (void)output->write(output->ctx, input, size);
  (void)diagnostics->write(diagnostics->ctx, msg, sizeof(msg) - 1);
  return TRACEML_SDK_UNKNOWN;
}

static int32_t overshoot(const uint8_t *input, size_t size, const traceml_sdk_sink_v1 *output,
                         const traceml_sdk_sink_v1 *diagnostics) {
  (void)diagnostics;
  (void)output->write(output->ctx, input, size);
  (void)output->write(output->ctx, input, size);
  return TRACEML_SDK_OK; /* host must detect ignored sink failure */
}

#define CAP(kind, id, inf, outf, fn) { sizeof(traceml_sdk_capability_v1), kind, id, inf, outf, fn }
static const traceml_sdk_capability_v1 caps[] = {
#if defined(FIXTURE_duplicate)
  CAP(TRACEML_SDK_ANALYSIS, "not-installed", "ir/v1", "text/v1", copy),
  CAP(TRACEML_SDK_FRONTEND, "fixture.lower", "text/v1", "ir/v1", copy),
#elif defined(FIXTURE_second)
  CAP(TRACEML_SDK_MACHINE, "fixture2.exec", "ir/v1", "text/v1", copy),
#else
  CAP(TRACEML_SDK_FRONTEND, "fixture.lower", "text/v1", "ir/v1", copy),
  CAP(TRACEML_SDK_MACHINE, "fixture.exec", "ir/v1", "text/v1", copy),
  CAP(TRACEML_SDK_BACKEND, "fixture.emit", "ir/v1", "obj/v1", copy),
  CAP(TRACEML_SDK_ANALYSIS, "fixture.analyze", "ir/v1", "report/v1", copy),
  CAP(TRACEML_SDK_REWRITE, "fixture.rewrite", "ir/v1", "ir/v1", copy),
  CAP(TRACEML_SDK_VALIDATION, "fixture.validate", "ir/v1", "ir/v1", copy),
  CAP(TRACEML_SDK_VERIFICATION, "fixture.verify", "ir/v1", "ir/v1", reject),
  CAP(TRACEML_SDK_ANALYSIS, "fixture.limit", "ir/v1", "text/v1", overshoot),
#endif
};
static const traceml_sdk_plugin_v1 descriptor = {
#if defined(FIXTURE_bad_abi)
  UINT32_MAX,
#else
  TRACEML_SDK_ABI_V1,
#endif
  sizeof(traceml_sdk_plugin_v1),
#if defined(FIXTURE_duplicate) || defined(FIXTURE_second)
  "fixture2",
#else
  "fixture",
#endif
  sizeof(caps) / sizeof(*caps), caps
};
TRACEML_SDK_EXPORT const traceml_sdk_plugin_v1 *traceml_sdk_query_v1(void) {
  return &descriptor;
}
#endif
