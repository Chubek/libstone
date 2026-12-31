#ifndef SKEMATA_PLUGIN_H
#define SKEMATA_PLUGIN_H

#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32)
#define SKEMATA_PLUGIN_EXPORT __declspec(dllexport)
#elif defined(__GNUC__) || defined(__clang__)
#define SKEMATA_PLUGIN_EXPORT __attribute__((visibility("default")))
#else
#define SKEMATA_PLUGIN_EXPORT
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define SKEMATA_PLUGIN_ABI_VERSION 1u
#define SKEMATA_PLUGIN_ENTRY_SYMBOL "skemata_plugin_init_v1"

typedef int32_t skemata_status;
enum {
    SKEMATA_OK = 0,
    SKEMATA_ERROR = 1,
    SKEMATA_UNSUPPORTED = 2,
};

typedef uint32_t skemata_action;
enum {
    SKEMATA_SERIALIZE = 0,
    SKEMATA_DESERIALIZE = 1,
    SKEMATA_VALIDATE = 2,
    SKEMATA_GENERATE = 3,
};

/* Buffer views need not be NUL-terminated. A NULL data pointer is valid only
 * when size is zero. Strings and operation payloads may contain NUL bytes. */
typedef struct skemata_view {
    const char *data;
    size_t size;
} skemata_view;

typedef struct skemata_aspect {
    skemata_view name;
    skemata_view value;
} skemata_aspect;

typedef struct skemata_request {
    skemata_action action;
    skemata_view format;
    const skemata_aspect *aspects;
    size_t aspect_count;
    skemata_view input;
} skemata_request;

/* Call a writer zero or more times to append output or a diagnostic. The
 * bytes are copied before it returns. Propagate writer failures. */
typedef skemata_status (*skemata_write_fn)(void *context, skemata_view bytes);

typedef struct skemata_writer {
    skemata_write_fn write;
    void *context;
} skemata_writer;

/* Request data and writers are borrowed for this call only. Return SKEMATA_OK
 * on success, or write a diagnostic and return a nonzero status on failure.
 * The host may invoke an operation concurrently. */
typedef skemata_status (*skemata_operation_fn)(
    void *user_data, const skemata_request *request, skemata_writer output,
    skemata_writer diagnostic);

/* Registration copies name immediately. A duplicate operation name is an
 * error and any registration failure rejects the plugin. user_data, if
 * supplied, remains owned by the plugin until the library unloads. */
typedef skemata_status (*skemata_register_fn)(
    void *context, skemata_view name, skemata_operation_fn operation,
    void *user_data);

typedef struct skemata_plugin_host {
    uint32_t abi_version;
    void *context;
    skemata_register_fn register_operation;
    skemata_writer diagnostic;
} skemata_plugin_host;

typedef skemata_status (*skemata_plugin_init_fn)(const skemata_plugin_host *host);

/* Define and export this function. The host and its callbacks are valid
 * during initialization only; register from the calling thread. Return
 * SKEMATA_OK to attach every registration, or a nonzero status to reject the
 * plugin. Exceptions must not cross this ABI, including from operations. */
SKEMATA_PLUGIN_EXPORT skemata_status skemata_plugin_init_v1(
    const skemata_plugin_host *host);

/* Optional IDL metadata is separate from the entry point. Embed one
 * KRNIDL1 frame in .interface (ELF), .krnidl (PE), or __interface (Mach-O):
 * eight bytes "KRNIDL1\0", an unsigned 64-bit little-endian payload length,
 * followed by that many JSON bytes (1 to 16 MiB). Skemata's plugin_idl()
 * retrieves the payload via offline dynload inspection; it does not execute
 * or activate the plugin. */

#ifdef __cplusplus
}
#endif

#endif
