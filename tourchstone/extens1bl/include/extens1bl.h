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
#define EXTENS1BL_TREE_API_VERSION 1u
/* Scalar transport. Strings are length-delimited; no interpreter pointers cross. */
typedef enum ex1_type { EX1_NIL=0, EX1_BOOL, EX1_I64, EX1_F64, EX1_STRING, EX1_LIST, EX1_MAP } ex1_type;
typedef enum ex1_language { EX1_CCAMR=1, EX1_LAZULI, EX1_XTL, EX1_TILLY, EX1_MULL } ex1_language;
typedef enum ex1_status { EX1_OK=0, EX1_INVALID, EX1_DUPLICATE, EX1_TYPE,
    EX1_SCRIPT, EX1_NATIVE, EX1_LIMIT, EX1_MEMORY, EX1_BUSY, EX1_UNAVAILABLE } ex1_status;
typedef struct ex1_string { const char *data; size_t size; } ex1_string;
typedef struct ex1_value {
    ex1_type type;
    union { int boolean; int64_t i64; double f64; ex1_string string; } as;
} ex1_value;
/* Additive tree API. EX1_LIST and EX1_MAP are valid only here, never in
 * the legacy scalar descriptor or ex1_return/ex1_eval.
 * Scalar: count=0, items=keys=NULL. List: keys=NULL. Map: one key per
 * child. All buffers are borrowed; result trees are copied on return. */
typedef struct ex1_tree {
    ex1_value value;
    const struct ex1_tree *items;
    const ex1_string *keys;
    size_t count;
} ex1_tree;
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
typedef void (*ex1_tree_callback)(ex1_call *, void *, const ex1_tree *, size_t);
typedef struct ex1_tree_function {
    const char *name;
    /* Tria signature grammar: (i64,list<string>,map<f64>)->bool */
    const char *signature;
    ex1_tree_callback callback;
    void *user;
} ex1_tree_function;
EX1_API unsigned ex1_abi_version(void);
EX1_API unsigned ex1_tree_api_version(void);
EX1_API ex1_status ex1_register_tree(ex1_registry *, const ex1_tree_function *);
EX1_API ex1_status ex1_return_tree(ex1_call *, const ex1_tree *);
/* Export canonical signatures in lexical name order. Borrowed until registry
 * destruction (reg) or session closure (session); no callback is invoked. */
EX1_API size_t ex1_registry_count(const ex1_registry *);
EX1_API size_t ex1_session_count(const ex1_session *);
EX1_API ex1_status ex1_registry_describe(const ex1_registry *, size_t, const char **name, const char **signature);
EX1_API ex1_status ex1_session_describe(const ex1_session *, size_t, const char **name, const char **signature);
/* Decode the first result using the given type expression; result tree is
 * borrowed until the next evaluation or close. Result type is mandatory. */
EX1_API ex1_status ex1_eval_tree(ex1_session *, const char *source, size_t size, const char *type, const ex1_tree **out);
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
 * Lua/Ruby/Tilly return scalars; MuLL numbers are f64 unless a tree schema
 * explicitly requests i64. Non-scalars require ex1_eval_tree.
 * Never reenter or close the currently executing session from a callback. */
EX1_API ex1_status ex1_eval(ex1_session *session, const char *source, size_t size, ex1_value *out);
EX1_API const char *ex1_error(const ex1_session *session);
#ifdef __cplusplus
}
#endif
#endif
