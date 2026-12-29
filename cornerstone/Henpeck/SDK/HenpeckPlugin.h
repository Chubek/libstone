#ifndef HENPECK_PLUGIN_H
#define HENPECK_PLUGIN_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Host-owned byte ranges are borrowed only during invoke. The plug-in must
 * submit candidate bytes once via emit before returning. No theorem pointers
 * or host allocators cross this ABI. Native code must be trusted. */
#define HENPECK_PLUGIN_ABI 1u
#define HENPECK_PLUGIN_PROVER 1u
#define HENPECK_PLUGIN_FILTER 2u
#define HENPECK_PLUGIN_OK 0
#define HENPECK_PLUGIN_NO_RESULT 1
#define HENPECK_PLUGIN_ERROR 2

typedef struct henpeck_bytes {
    const char *data;
    size_t size;
} henpeck_bytes;

typedef struct henpeck_plugin_request_v1 {
    uint32_t abi_version;
    uint32_t struct_size;
    uint32_t role;
    uint32_t allow_classical;
    henpeck_bytes theory; /* Firestone.HOL.*.1 */
    henpeck_bytes goal;   /* HPG1; canonical Firestone judgment */
    henpeck_bytes display; /* human-readable judgment */
    henpeck_bytes presentation; /* filter input; otherwise empty */
    henpeck_bytes axiom_policy; /* HPA1; length-framed allowed names */
    size_t max_output_bytes;
    size_t max_proof_steps;
    size_t max_proof_nodes;
    size_t max_proof_depth;
    size_t max_integer_bits;
    size_t max_assignments;
    henpeck_bytes dependencies; /* HPA1; theorem dependencies, filter only */
} henpeck_plugin_request_v1;

typedef int (*henpeck_plugin_emit_v1)(void *, const char *, size_t);
typedef int (*henpeck_plugin_invoke_v1)(void *, const henpeck_plugin_request_v1 *, henpeck_plugin_emit_v1, void *);

typedef struct henpeck_plugin_v1 {
    uint32_t abi_version;
    uint32_t struct_size;
    uint32_t roles;
    const char *name; /* NUL-terminated static symbol */
    void *context;
    henpeck_plugin_invoke_v1 invoke;
} henpeck_plugin_v1;

/* Optional native module entry point. Returns an immutable descriptor valid
 * for the lifetime of the loaded module. No code is loaded automatically. */
typedef const henpeck_plugin_v1 *(*henpeck_plugin_entry_v1)(void);
#define HENPECK_PLUGIN_ENTRY "henpeck_get_plugin_v1"
#ifdef __cplusplus
}
#endif
#endif
