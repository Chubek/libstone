#ifndef FIRESTONE_MULL_C_H
#define FIRESTONE_MULL_C_H

#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32)
# if defined(MULL_C_BUILD)
#  define MULL_API __declspec(dllexport)
# else
#  define MULL_API __declspec(dllimport)
# endif
#elif defined(__GNUC__)
# define MULL_API __attribute__((visibility("default")))
#else
# define MULL_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct mull_vm mull_vm;
typedef uint64_t mull_value;
typedef enum mull_kind {
    MULL_INVALID = -1, MULL_NIL, MULL_BOOL, MULL_NUMBER, MULL_STRING,
    MULL_LIST, MULL_RECORD, MULL_FUNCTION
} mull_kind;

/* A nonzero handle belongs to exactly one VM. Zero means failure, never nil.
 * int status functions return 1 on success and 0 on failure. Use one thread
 * per VM at a time. Names and file paths are NUL-terminated. */
MULL_API mull_vm *mull_new(void);
MULL_API void mull_free(mull_vm *vm);
MULL_API const char *mull_error(const mull_vm *vm);
MULL_API int mull_release(mull_vm *vm, mull_value value);
MULL_API int mull_add_path(mull_vm *vm, const char *path);
MULL_API mull_value mull_eval(mull_vm *vm, const char *source, size_t length, const char *name);
MULL_API mull_value mull_eval_file(mull_vm *vm, const char *path);
MULL_API int mull_define(mull_vm *vm, const char *name, mull_value value);
MULL_API mull_value mull_get(mull_vm *vm, const char *name);
MULL_API mull_value mull_call(mull_vm *vm, mull_value function, size_t count, const mull_value *args);

/* Callback arguments and all handles created during a callback expire at
 * return. Return any live handle to copy its value to MuLL, or mull_fail().
 * The host owns userdata and must keep it alive as long as the VM can call it. */
typedef mull_value (*mull_callback)(mull_vm *vm, size_t count, const mull_value *args, void *userdata);
MULL_API mull_value mull_function(mull_vm *vm, mull_callback callback, void *userdata);
MULL_API mull_value mull_fail(mull_vm *vm, const char *message);

MULL_API mull_value mull_nil(mull_vm *vm);
MULL_API mull_value mull_bool(mull_vm *vm, int value);
MULL_API mull_value mull_number(mull_vm *vm, double value);
MULL_API mull_value mull_string(mull_vm *vm, const char *bytes, size_t length);
MULL_API mull_value mull_list(mull_vm *vm, size_t count, const mull_value *items);
/* Keys must be string handles. Duplicate keys fail. */
MULL_API mull_value mull_record(mull_vm *vm, size_t count, const mull_value *keys, const mull_value *values);
MULL_API mull_kind mull_type(mull_vm *vm, mull_value value);
MULL_API int mull_as_bool(mull_vm *vm, mull_value value, int *out);
MULL_API int mull_as_number(mull_vm *vm, mull_value value, double *out);
/* Borrowed bytes remain valid until the string handle expires or is released. */
MULL_API const char *mull_as_string(mull_vm *vm, mull_value value, size_t *length);
MULL_API int mull_size(mull_vm *vm, mull_value collection, size_t *out);
MULL_API mull_value mull_at(mull_vm *vm, mull_value list, size_t index);
MULL_API mull_value mull_key(mull_vm *vm, mull_value record, size_t index);
MULL_API mull_value mull_member(mull_vm *vm, mull_value record, const char *key, size_t length);

#ifdef __cplusplus
}
#endif
#endif
