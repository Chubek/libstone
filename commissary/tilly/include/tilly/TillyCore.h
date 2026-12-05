/*
 * TillyCore.h - foundational types shared by every Tilly SDK header.
 *
 * The Tilly SDK is a C ABI.  It is deliberately free of C++ types so an
 * embedder can bind Tilly from C, C++, Rust, or a scripting FFI without
 * sharing a C++ runtime.
 *
 * Ownership rule
 * --------------
 * Functions that return a tilly_value_t, tilly_string_t, or fill a caller
 * supplied output transfer ownership unless the documentation says
 * "borrowed".  Callers release owned values with tilly_value_destroy() and
 * owned strings with tilly_owned_string_destroy().  Borrowed pointers remain valid
 * only for the lifetime documented at the call site (usually "until the
 * owning form, module, or executor is destroyed").
 */
#ifndef TILLY_CORE_H
#define TILLY_CORE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TILLY_SDK_ABI_VERSION 1u
#define TILLY_SDK_API_MAJOR 1u
#define TILLY_SDK_API_MINOR 0u
#define TILLY_SDK_API_PATCH 0u

/* A result code.  TILLY_OK is the only success value.  TILLY_REJECT is the
 * ordinary "the program is invalid" signal; TILLY_FAIL is an internal or
 * host failure; the remaining values let an embedder distinguish causes. */
typedef enum tilly_status {
    TILLY_OK = 0,
    TILLY_FAIL = 1,
    TILLY_REJECT = 2,
    TILLY_INVALID_ARGUMENT = 3,
    TILLY_NOT_FOUND = 4,
    TILLY_OUT_OF_MEMORY = 5,
    TILLY_LIMIT = 6,
    TILLY_UNSUPPORTED = 7,
    TILLY_IO = 8
} tilly_status_t;

const char *tilly_status_name(tilly_status_t status);

/* Half-open source byte range plus an optional 1-based line/column derived by
 * the frontend.  line == 0 means "unknown". */
typedef struct tilly_span {
    uint32_t begin;
    uint32_t end;
    uint32_t line;
    uint32_t column;
} tilly_span_t;

/* Borrowed byte slice.  Not NUL terminated. */
typedef struct tilly_string {
    const char *data;
    size_t size;
} tilly_string_t;

#define TILLY_STRING(literal) { (literal), sizeof(literal) - 1 }
#define TILLY_STRING_EMPTY { NULL, 0 }

int tilly_string_equal(tilly_string_t a, tilly_string_t b);
int tilly_string_equal_cstr(tilly_string_t a, const char *b);

/* Owned string result.  tilly_string_destroy() releases `data` when
 * `owned` is nonzero and is safe on a zeroed record. */
typedef struct tilly_owned_string {
    char *data;
    size_t size;
    int owned;
} tilly_owned_string_t;

void tilly_owned_string_destroy(tilly_owned_string_t *text);

/* Dynamic value kinds.  The SDK is dynamically typed on purpose: a Tilly
 * program is a sequence of library calls, and each call returns a host value
 * whose type is defined by the library implementation. */
typedef enum tilly_value_kind {
    TILLY_VALUE_NIL = 0,
    TILLY_VALUE_BOOL = 1,
    TILLY_VALUE_INT = 2,
    TILLY_VALUE_REAL = 3,
    TILLY_VALUE_STRING = 4,
    TILLY_VALUE_HANDLE = 5,
    TILLY_VALUE_CALLABLE = 6,
    TILLY_VALUE_HOST = 7
} tilly_value_kind_t;

struct tilly_value;
typedef struct tilly_value tilly_value_t;

/* Host values are opaque to the SDK.  The operations are optional; a host
 * that supplies them lets the SDK clone, destroy, and describe Lua-backed
 * values without knowing the host runtime. */
typedef struct tilly_value_ops {
    size_t struct_size;
    tilly_value_t *(*clone)(const void *host);
    void (*destroy)(void *host);
    const char *(*type_name)(const void *host);
    int (*to_boolean)(const void *host, int *out);
    int (*to_integer)(const void *host, int64_t *out);
    int (*to_string)(const void *host, tilly_owned_string_t *out);
} tilly_value_ops_t;

#define TILLY_VALUE_FLAG_OWNED 0x01u

typedef struct tilly_value {
    uint32_t kind;
    uint32_t flags;
    union {
        int boolean;
        int64_t integer;
        double real;
        tilly_string_t string; /* owned when flags & TILLY_VALUE_FLAG_OWNED */
        uint64_t handle;
        void *callable;
    } as;
    const tilly_value_ops_t *ops;
    void *host;
} tilly_value_t;
tilly_value_t tilly_value_nil(void);
tilly_value_t tilly_value_bool(int value);
tilly_value_t tilly_value_int(int64_t value);
tilly_value_t tilly_value_real(double value);
/* Copies `text`; returns a nil value with TILLY_OUT_OF_MEMORY reported
 * through the optional status out-parameter when allocation fails. */
tilly_value_t tilly_value_string(tilly_string_t text, tilly_status_t *status);
tilly_value_t tilly_value_string_cstr(const char *text, tilly_status_t *status);
tilly_value_t tilly_value_handle(uint64_t value);
tilly_value_t tilly_value_callable(void *value);
tilly_value_t tilly_value_host(void *host, const tilly_value_ops_t *ops);
tilly_value_t tilly_value_clone(const tilly_value_t *value);
void tilly_value_destroy(tilly_value_t *value);

int tilly_value_is_nil(const tilly_value_t *value);
int tilly_value_is_truthy(const tilly_value_t *value);
int tilly_value_as_bool(const tilly_value_t *value, int *out);
int tilly_value_as_int(const tilly_value_t *value, int64_t *out);
int tilly_value_as_real(const tilly_value_t *value, double *out);
int tilly_value_as_string(const tilly_value_t *value, tilly_owned_string_t *out);
const char *tilly_value_kind_name(const tilly_value_t *value);

#ifdef __cplusplus
}
#endif

#endif /* TILLY_CORE_H */
