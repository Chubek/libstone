/* TraceML native extension ABI v1. The host and plugin share a C ABI. */
#ifndef TRACEML_SDK_H
#define TRACEML_SDK_H

#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32)
#  define TRACEML_SDK_EXPORT __declspec(dllexport)
#elif defined(__GNUC__)
#  define TRACEML_SDK_EXPORT __attribute__((visibility("default")))
#else
#  define TRACEML_SDK_EXPORT
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define TRACEML_SDK_ABI_V1 1u
#define TRACEML_SDK_QUERY_V1 "traceml_sdk_query_v1"

enum traceml_sdk_status_v1 {
  TRACEML_SDK_OK = 0,
  TRACEML_SDK_INVALID_INPUT = 1,
  TRACEML_SDK_UNSUPPORTED = 2,
  TRACEML_SDK_FAILED = 3,
  TRACEML_SDK_LIMIT = 4,
  TRACEML_SDK_UNKNOWN = 5,
  TRACEML_SDK_REJECTED = 6
};

enum traceml_sdk_kind_v1 {
  TRACEML_SDK_MACHINE = 1,
  TRACEML_SDK_FRONTEND = 2,
  TRACEML_SDK_BACKEND = 3,
  TRACEML_SDK_ANALYSIS = 4,
  TRACEML_SDK_REWRITE = 5,
  TRACEML_SDK_VALIDATION = 6,
  TRACEML_SDK_VERIFICATION = 7
};

/* Borrowed for the duration of a call; chunks are copied synchronously.
 * Stop writing and return the nonzero status if write fails. */
typedef struct traceml_sdk_sink_v1 {
  void *ctx;
  int32_t (*write)(void *ctx, const uint8_t *bytes, size_t byte_count);
} traceml_sdk_sink_v1;

typedef int32_t (*traceml_sdk_run_v1)(const uint8_t *input, size_t input_size,
    const traceml_sdk_sink_v1 *output, const traceml_sdk_sink_v1 *diagnostics);

typedef struct traceml_sdk_capability_v1 {
  uint32_t struct_size;
  uint32_t kind;
  const char *id;
  const char *input_format;
  const char *output_format;
  traceml_sdk_run_v1 run;
} traceml_sdk_capability_v1;

typedef struct traceml_sdk_plugin_v1 {
  uint32_t abi_version;
  uint32_t struct_size;
  const char *plugin_id;
  size_t capability_count;
  const traceml_sdk_capability_v1 *capabilities;
} traceml_sdk_plugin_v1;

/* Plugin exports this symbol with TRACEML_SDK_EXPORT. The result and every
 * pointer reachable from it stay immutable and valid until unload. */
typedef const traceml_sdk_plugin_v1 *(*traceml_sdk_query_fn_v1)(void);

#ifdef __cplusplus
}
#endif

#endif
