#ifndef MILLSTONE_KERNCC_H
#define MILLSTONE_KERNCC_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define KERNCC_ABI_VERSION 1u
typedef struct kerncc_context kerncc_context;
typedef struct kerncc_result kerncc_result;
typedef enum { KERNCC_ONE_AND_DONE=0, KERNCC_EVER_LASTING=1 } kerncc_preset;
typedef struct kerncc_parameters {
    uint32_t version;
    size_t size;
    kerncc_preset preset;
    size_t max_bytes,max_nodes,max_edges,max_depth;
    int collect_analysis,retain_filter_history,allow_system_includes,allow_incomplete_semantics,export_static_inline;
    unsigned native_optimization;
} kerncc_parameters;
/* Writer appends bounded replacement source bytes; valid only during the call.
 * Return 1 from the filter for success; 0 rejects translation. User data is
 * borrowed until context destruction. Callbacks must not re-enter this context. */
typedef int (*kerncc_write)(void*,const void*,size_t);
typedef int (*kerncc_filter)(void*,const char*,const void*,size_t,kerncc_write,void*);
uint32_t kerncc_abi_version(void);
int kerncc_preset_parameters(kerncc_preset,kerncc_parameters*);
kerncc_context* kerncc_create(kerncc_preset);
void kerncc_destroy(kerncc_context*);
const char* kerncc_error(const kerncc_context*);
/* Copy the current error without clearing it. Returns the required buffer size,
 * including the terminating NUL. A zero capacity permits a NULL destination;
 * otherwise dest must be non-NULL. Truncated output is always NUL terminated.
 * Returns 0 for an invalid destination. Context access must be synchronized. */
size_t kerncc_error_copy(const kerncc_context*,char* dest,size_t capacity);
int kerncc_configure(kerncc_context*,const kerncc_parameters*);
/* Copies scalar configuration; include paths, defines, exports and filters
 * remain context-owned and are not represented in kerncc_parameters. */
int kerncc_get_parameters(kerncc_context*,kerncc_parameters*);
int kerncc_include(kerncc_context*,const char*);
int kerncc_define(kerncc_context*,const char*);
int kerncc_export(kerncc_context*,const char*);
int kerncc_add_filter(kerncc_context*,const char*,kerncc_filter,void*);
/* Removes all callbacks; their user data is borrowed and never freed. */
int kerncc_clear_filters(kerncc_context*);
/* Returns nonzero on success; clears *out on failure. Result owns its bytes,
 * which survive destruction of the context. JSON is not NUL terminated by
 * contract; use kerncc_result_size. Contexts are not concurrently mutable. */
int kerncc_compile(kerncc_context*,const char* name,const char* filename,
                   const void* source,size_t size,int binary,kerncc_result** out);
const void* kerncc_result_data(const kerncc_result*);
size_t kerncc_result_size(const kerncc_result*);
void kerncc_result_destroy(kerncc_result*);
#ifdef __cplusplus
}
#endif
#endif
