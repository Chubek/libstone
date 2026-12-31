#ifndef EXTENS1BL_H
#define EXTENS1BL_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#if defined(_WIN32) && defined(EXTENS1BL_SHARED)
# ifdef EXTENS1BL_BUILD
#  define EX1_API __declspec(dllexport)
# else
#  define EX1_API __declspec(dllimport)
# endif
#elif defined(__GNUC__)
# define EX1_API __attribute__((visibility("default")))
#else
# define EX1_API
#endif
#define EXTENS1BL_ABI_VERSION 1u
/* Scalar transport. Strings are length-delimited; no interpreter pointers cross. */
typedef enum ex1_type { EX1_NIL=0, EX1_BOOL, EX1_I64, EX1_F64, EX1_STRING } ex1_type;
typedef enum ex1_language { EX1_CCAMR=1, EX1_LAZULI, EX1_XTL } ex1_language;
typedef enum ex1_status { EX1_OK=0, EX1_INVALID, EX1_DUPLICATE, EX1_TYPE,
    EX1_SCRIPT, EX1_NATIVE, EX1_LIMIT, EX1_MEMORY, EX1_BUSY, EX1_UNAVAILABLE } ex1_status;
typedef struct ex1_string { const char *data; size_t size; } ex1_string;
typedef struct ex1_value {
    ex1_type type;
    union { int boolean; int64_t i64; double f64; ex1_string string; } as;
} ex1_value;
typedef struct ex1_registry ex1_registry;
typedef struct ex1_session ex1_session;
typedef struct ex1_call ex1_call;
/* args and call are borrowed during callback only. Use ex1_return to copy
 * the result immediately (including strings), or ex1_fail to report an error.
 * Native user data belongs to the host and must outlive all sessions. */
typedef void (*ex1_callback)(ex1_call *call, void *user, const ex1_value *args, size_t argc);
typedef struct ex1_function {
    const char *name;
    const ex1_type *params;
    size_t argc;
    ex1_type result;
    ex1_callback callback;
    void *user;
} ex1_function;
EX1_API unsigned ex1_abi_version(void);
EX1_API const char *ex1_status_name(ex1_status status);
EX1_API ex1_registry *ex1_registry_new(void);
EX1_API void ex1_registry_free(ex1_registry *registry);
EX1_API ex1_status ex1_register(ex1_registry *registry, const ex1_function *function);
EX1_API const char *ex1_registry_error(const ex1_registry *registry);
/* Copies the registry's descriptors. Registration after open affects only
 * future sessions. Sessions and registries are thread-confined. */
EX1_API ex1_status ex1_open(const ex1_registry *registry, ex1_language language, ex1_session **out);
EX1_API void ex1_close(ex1_session *session);
EX1_API int ex1_available(ex1_language language);
EX1_API ex1_language ex1_call_language(const ex1_call *call);
EX1_API ex1_status ex1_return(ex1_call *call, const ex1_value *value);
EX1_API ex1_status ex1_fail(ex1_call *call, const char *message);
/* Result strings and errors are borrowed until next eval or close.
 * Xtl top-level results are strings, as Tcl values have string semantics.
 * Lua/Ruby return scalars; non-scalars are reported as type errors.
 * Never reenter or close the currently executing session from a callback. */
EX1_API ex1_status ex1_eval(ex1_session *session, const char *source, size_t size, ex1_value *out);
EX1_API const char *ex1_error(const ex1_session *session);
#ifdef __cplusplus
}
#endif
#endif
