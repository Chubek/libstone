#ifndef NEOTMG_PLUGIN_H
#define NEOTMG_PLUGIN_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NEOTMG_ABI_VERSION 1u
#define NEOTMG_PLUGIN_SYMBOL "neotmg_plugin_v1"
#define NEOTMG_ABI_VERSION_V2 2u
#define NEOTMG_PLUGIN_SYMBOL_V2 "neotmg_plugin_v2"

#if defined(__GNUC__) || defined(__clang__)
#define NEOTMG_PLUGIN_EXPORT __attribute__((visibility("default")))
#else
#define NEOTMG_PLUGIN_EXPORT
#endif

enum neotmg_role {
    NEOTMG_ROLE_PARSER = 1,
    NEOTMG_ROLE_ACTION = 2,
    NEOTMG_ROLE_PASS = 3,
    NEOTMG_ROLE_SELECTOR = 4,
    /* Roles below require ABI v2. */
    NEOTMG_ROLE_FRONTEND = 5,
    NEOTMG_ROLE_VALIDATOR = 6,
    NEOTMG_ROLE_GENERATOR = 7,
    NEOTMG_ROLE_SINK = 8
};

enum neotmg_status {
    NEOTMG_OK = 0,
    NEOTMG_ERROR = 1
};

/* A byte span is not NUL-terminated. A NULL data pointer denotes an absent
 * value; a present empty value has a non-NULL pointer and size zero. */
struct neotmg_bytes {
    const void *data;
    size_t size;
};

struct neotmg_call {
    struct neotmg_bytes data;
    struct neotmg_bytes arg;
    struct neotmg_bytes kind;
    void *host_context;
    /* Each call copies the supplied bytes. Multiple calls append in order.
     * Both functions return NEOTMG_OK or NEOTMG_ERROR (allocation failure).
     * Result bytes are discarded when the transform reports an error.
     * Error bytes provide the exception text; an empty error uses a default. */
    int (*write)(void *host_context, const void *data, size_t size);
    int (*error)(void *host_context, const void *data, size_t size);
};

/* The NeoTMG SDK adapter supplies the spans as follows:
 *
 * Role       data            arg                    kind
 * Parser     grammar         source input           parser options (JSON)
 * Action     scanner word    args/remaining (JSON)  "action"
 * Pass       artifact data   optional stage arg     artifact kind
 * Selector   artifact data   optional target arg    artifact kind
 *
 * Parser output is a text artifact. Action output is a translation, with
 * the exact bytes "fail" indicating no match. A pass replaces the artifact
 * data; a selector emits an assembly artifact.
 *
 * The call and host functions may only be used during this invocation.
 * Return NEOTMG_OK on success or NEOTMG_ERROR with an optional diagnostic. */
typedef int (*neotmg_transform)(void *context, const struct neotmg_call *call);

struct neotmg_entry {
    uint32_t role;                  /* One of enum neotmg_role */
    const char *name;               /* Nonempty NUL-terminated name */
    neotmg_transform transform;
};

struct neotmg_plugin {
    uint32_t abi_version;           /* NEOTMG_ABI_VERSION */
    size_t struct_size;             /* sizeof(struct neotmg_plugin) */
    const struct neotmg_entry *entries;
    size_t entry_count;
    void *context;                 /* Passed to transform and allocator hooks */
    /* Set both hooks or neither. With neither, the bridge uses malloc/free.
     * Hooks govern bridge input scratch and copied result/diagnostic buffers.
     * allocate receives a nonzero byte count and returns NULL on failure.
     * release receives each successfully allocated pointer exactly once,
     * before the call completes. Hooks must have malloc/free semantics. */
    void *(*allocate)(void *context, size_t size);
    void (*release)(void *context, void *memory);
};

typedef const struct neotmg_plugin *(*neotmg_plugin_query)(void);

/* Export this function from the shared library. Its descriptor, entry
 * table, and names must remain valid and immutable until library unload.
 * A role/name pair must be unique within the descriptor. Calls from
 * separate interpreters or handles can overlap; synchronize shared state. */
NEOTMG_PLUGIN_EXPORT const struct neotmg_plugin *neotmg_plugin_v1(void);

/* V2 uses a separate exported symbol; the base descriptor has the same
 * layout, but abi_version must be NEOTMG_ABI_VERSION_V2 and struct_size
 * sizeof(struct neotmg_plugin_v2_descriptor) or larger. V1 binaries continue
 * to load unchanged. A library exporting both selects V2.
 *
 * V2 action: data=scanner word, arg=JSON action-v2 request object, kind=
 * "action-v2". Output is a JSON reply object (not the v1 "fail" sentinel).
 * See SDK/Extensions-v2.md for exact schema and byte string conventions.
 *
 * The parser, pass and selector roles retain the v1 contract.
 * Additional v2 roles:
 * Frontend:  data=source bytes, arg absent, kind="source"; JSON model out.
 * Validator: data=JSON model, arg absent, kind="model"; no result bytes.
 * Generator: data=JSON model, arg absent, kind="model"; JSON artifact out.
 * Sink:      data=artifact bytes, arg=optional argument, kind=artifact kind;
 *            no result bytes.
 *
 * initialize is called after descriptor validation, once per loaded handle.
 * Return NEOTMG_OK or NEOTMG_ERROR; on failure the plugin must have cleaned up
 * its partial initialization. finalize is called before dlclose after a
 * successful initialization (or if no initialize callback is supplied).
 * The loader holds the library while registered callbacks exist.
 */
struct neotmg_plugin_v2_descriptor {
    struct neotmg_plugin base;
    int (*initialize)(void *context);
    void (*finalize)(void *context);
};

typedef const struct neotmg_plugin_v2_descriptor *(*neotmg_plugin_v2_query)(void);
NEOTMG_PLUGIN_EXPORT const struct neotmg_plugin_v2_descriptor *neotmg_plugin_v2(void);

#ifdef __cplusplus
}
#endif

#endif
