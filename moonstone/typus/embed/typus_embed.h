#ifndef TYPUS_EMBED_H
#define TYPUS_EMBED_H
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TYPUS_EMBED_API_VERSION 1
typedef struct typus_session typus_session;

typedef enum typus_status {
    TYPUS_OK = 0,
    TYPUS_ERROR = 1,
    TYPUS_INVALID_ARGUMENT = 2,
    TYPUS_OUT_OF_MEMORY = 3
} typus_status;

/* All strings are UTF-8, NUL-terminated. Outputs belong to the result and
 * must be freed by typus_result_dispose, not by a foreign allocator.
 * Initialize result objects to {0}; dispose before reusing them.
 * On success json is a JSON value, or NULL for lifecycle/load operations.
 * On failure error may be NULL if allocating the diagnostic failed. */
typedef struct typus_result {
    typus_status status;
    char *json;
    char *error;
} typus_result;

unsigned typus_embed_version(void);
void typus_result_dispose(typus_result *result);

/* sdk_directory contains typus_embed.py, typus, typed_ir.py, typus_smt.py
 * and typus_typemap.py. Creates an isolated in-process Typus environment.
 * fuel=0 selects 100000 normalization steps per operation. */
typus_status typus_session_create(const char *sdk_directory, size_t fuel,
                                  typus_session **session, typus_result *result);
void typus_session_destroy(typus_session *session);

/* Loading is transactional. filename and base_directory are optional;
 * relative imports use the virtual filename's parent. */
typus_status typus_load_source(typus_session *session, const char *source,
                               const char *filename, const char *base_directory,
                               typus_result *result);
typus_status typus_load_file(typus_session *session, const char *filename,
                             typus_result *result);

/* Request: {"version":1,"op":"infer","args":{"expression":"1+2"}}.
 * The response is the JSON encoding of the operation's return value.
 * The caller must not destroy a session concurrently with an operation.
 * CPython must not be finalized while any session is alive. */
typus_status typus_request(typus_session *session, const char *request_json,
                            typus_result *result);

/* Convenience functions for the two type checking modes. Context for object
 * languages is a Typus context term (NULL means Empty). Results are JSON. */
typus_status typus_infer_core(typus_session *, const char *expression, typus_result *);
typus_status typus_verify_core(typus_session *, const char *expression,
                                const char *expected, typus_result *);
typus_status typus_infer_object(typus_session *, const char *expression,
                                 const char *context, typus_result *);
typus_status typus_verify_object(typus_session *, const char *expression,
                                  const char *expected, const char *context, typus_result *);

#ifdef __cplusplus
}
#endif
#endif
