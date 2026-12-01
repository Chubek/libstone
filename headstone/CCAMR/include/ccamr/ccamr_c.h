#ifndef CCAMR_C_H
#define CCAMR_C_H

/* CCAMR C ABI — stable ABI 1.0 (frozen entry points), additive-only afterwards.
 *
 * The C surface is a *convenience* layer over the header-only C++ library and a
 * real, tested ABI: opaque handles, an explicit status code per operation, a
 * tagged value transport (`ccamr_value`), a C callback registration path, owned
 * multi-value lists and raw table accessors. No exception ever crosses an
 * `extern "C"` boundary; every wrapper returns a `ccamr_status` and the failure
 * detail is available through `ccamr_error`.
 *
 * Stability policy for ABI 1.0 (what a 1.x consumer may rely on):
 *  - the `CCAMR_C_ABI_VERSION_*` macros, the entry-point names and their
 *    signatures, the `ccamr_status`/`ccamr_tag` enumerator *values*, and the
 *    layout of `ccamr_value` (tag at offset 0, then the union) are frozen;
 *  - new entry points, new enumerators with new values, and new trailing fields
 *    of `ccamr_options` may be added in a minor release (additive only). Code
 *    must fill `ccamr_options` with `ccamr_options_default` and compile against
 *    the same major version it links;
 *  - a breaking change (removed entry point, changed signature or enumerator
 *    value) requires a new major version and a new `ccamr_abi_version()` value.
 * `ccamr_abi_version()` reports the version of the compiled layer, so a caller
 * can compare it with the headers it compiled against at start-up.
 *
 * Reentrancy and threading (normative):
 *  - a `ccamr_state` is single-threaded and not thread-safe; one state must be
 *    used by one thread at a time (separate states may live on separate
 *    threads, but the library uses no threads itself);
 *  - library calls from a registered C callback on the same state are allowed
 *    (global get/set, table accessors, nested `ccamr_call`) and are the only
 *    supported reentrancy; the callback must not call `ccamr_open`/`ccamr_close`
 *    on that state and must not `ccamr_execute` while the VM is running;
 *  - every state owns its values; passing a handle from a different state is an
 *    invalid argument, never a crash;
 *  - `ccamr_close` invalidates the handle: exactly one close per successful open
 *    (a second close is a caller bug, not a detectable error, because the state
 *    is freed); after close every call on that handle is undefined. Values and
 *    value lists are closed with their state.
 *
 * Error codes (`ccamr_status`, frozen numeric values): `OK` (0) success,
 * `COMPILE_ERROR` (1) lexer/parser/verifier rejection, `RUNTIME_ERROR` (2) Lua
 * error raised by the chunk, `LIMIT_EXCEEDED` (3) a `Limits`/heap budget was
 * hit, `UNSUPPORTED` (4) the library refuses the operation explicitly (for
 * example a collector mode, a policy-denied capability, or an object handle
 * with no active heap), `INVALID_ARGUMENT` (5) a bad or already-released
 * handle / out-of-range index / type mismatch in an accessor,
 * `OUT_OF_MEMORY` (6) allocation failure, `CLOSED` (7) the state's engine was
 * closed underneath the handle. `ccamr_status_name` never returns NULL.
 *
 * Build requirement (load-bearing, documented in docs/embedding.md): a C
 * program compiles against this header alone, but exactly one C++ translation
 * unit must define `CCAMR_C_IMPLEMENTATION` before including it:
 *
 *     // ccamr_shim.cpp
 *     #define CCAMR_C_IMPLEMENTATION
 *     #include <ccamr/ccamr_c.h>
 *
 * That single TU is also where the VM seam (`vm.hpp`) is linked. Defining the
 * macro in more than one TU is an ODR violation. `ccamr_c.h` itself never
 * includes a C++ header unless the implementation macro is defined.
 */

#include <stddef.h>
#include <stdint.h>

/* Packed ABI version: major * 10000 + minor. Frozen names, additive changes
 * only. */
#define CCAMR_C_ABI_VERSION_MAJOR 1
#define CCAMR_C_ABI_VERSION_MINOR 0
#define CCAMR_C_ABI_VERSION (CCAMR_C_ABI_VERSION_MAJOR * 10000 + CCAMR_C_ABI_VERSION_MINOR)

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ccamr_state ccamr_state; /* opaque, caller-owned handle */

/* The supported C ABI uses unsigned-int storage for these enums. Fix that
 * underlying type in C++ so unknown values from C can reach the default
 * handlers without an out-of-range enum load. */
typedef enum ccamr_status
#ifdef __cplusplus
    : unsigned int
#endif
{
    CCAMR_STATUS_OK = 0,
    CCAMR_STATUS_COMPILE_ERROR = 1,
    CCAMR_STATUS_RUNTIME_ERROR = 2,
    CCAMR_STATUS_LIMIT_EXCEEDED = 3,
    CCAMR_STATUS_UNSUPPORTED = 4,
    CCAMR_STATUS_INVALID_ARGUMENT = 5,
    CCAMR_STATUS_OUT_OF_MEMORY = 6,
    CCAMR_STATUS_CLOSED = 7
} ccamr_status;

/* Lua 5.4 value tags as they cross the C boundary. The numeric values are
 * frozen. `CCAMR_TAG_*` maps one-to-one onto `ccamr::Value::type()`. */
typedef enum ccamr_tag
#ifdef __cplusplus
    : unsigned int
#endif
{
    CCAMR_TAG_NIL = 0,
    CCAMR_TAG_BOOLEAN = 1,
    CCAMR_TAG_INTEGER = 2,
    CCAMR_TAG_NUMBER = 3,
    CCAMR_TAG_STRING = 4,
    CCAMR_TAG_TABLE = 5,
    CCAMR_TAG_FUNCTION = 6,
    CCAMR_TAG_USERDATA = 7,
    CCAMR_TAG_THREAD = 8
} ccamr_tag;

/* Tagged value transport.
 *
 * Ownership and lifetime:
 *  - Values the library writes (`ccamr_execute` + `ccamr_result`,
 *    `ccamr_global_get`, `ccamr_call`) borrow storage from the state. A
 *    `CCAMR_TAG_STRING` `bytes` pointer stays valid (and NUL terminated, with
 *    `size` excluding the terminator) until the next library call on the same
 *    state, or `ccamr_close`. Copy the bytes if you need them longer.
 *  - Values the caller writes (`ccamr_value_string`, `ccamr_global_set`,
 *    argument arrays) are only read during that one call; the callee never
 *    retains the pointer.
 *  - `CCAMR_TAG_TABLE`, `CCAMR_TAG_FUNCTION`, `CCAMR_TAG_USERDATA` and
 *    `CCAMR_TAG_THREAD` carry an opaque borrowed `handle` (the object
 *    identity). A handle is only meaningful for the state that produced it and
 *    only while the object is reachable; it is never dereferenced by this ABI
 *    (there is no table/closure accessor yet). In particular, an object value
 *    returned by `ccamr_execute`/`ccamr_result` decays to nil: the reference
 *    VM heap is call-scoped, so handing out that identity would dangle. Object
 *    values are only usable inside a native callback during the same call.
 *    (C++ callers can use `run_retained`/`ExecResult`; this C ABI does not
 *    expose an owning handle.)
 */
typedef struct ccamr_value {
    ccamr_tag tag;
    union {
        int boolean;
        int64_t integer;
        double number;
        struct {
            const char *bytes;
            size_t size;
        } string;
        struct {
            const void *handle;
        } object;
    } as;
} ccamr_value;

/* Mirrors `ccamr::StateOptions`. All limits are hard ceilings; zero means the
 * implementation default. `allow_*` are host capability switches. */
typedef struct ccamr_options {
    size_t source_bytes;
    size_t tokens;
    size_t nesting;
    size_t instructions;
    size_t stack;
    size_t locals;
    size_t heap_budget;
    int allow_io;
    int allow_filesystem;
    int allow_process;
    int allow_native_modules;
    int allow_network;
} ccamr_options;

/* C callback registered with `ccamr_register_function`.
 *
 * Contract: read `args[0..argc)`, write at most `capacity` results into
 * `results` and the real count into `*count`, then return a status. Returning
 * anything other than `CCAMR_STATUS_OK` aborts the call with that status; call
 * `ccamr_report_error` first to attach a message. `state` is the handle the
 * function was registered on and may be used for reentrant library calls.
 * `userdata` is the pointer supplied at registration. The argument array and
 * its string bytes are valid only for the duration of the call.
 */
typedef ccamr_status (*ccamr_c_function)(ccamr_state *state, void *userdata,
                                        const ccamr_value *args, size_t argc,
                                        ccamr_value *results, size_t capacity,
                                        size_t *count);

/* Implementation entry points; not for direct use. */
ccamr_status ccamr_detail_options_default(ccamr_options *options);
ccamr_status ccamr_detail_open(const ccamr_options *options, ccamr_state **out_state);
ccamr_status ccamr_detail_close(ccamr_state *state);
ccamr_status ccamr_detail_execute(ccamr_state *state, const char *source, size_t length);
const char *ccamr_detail_error(const ccamr_state *state, size_t *line, size_t *column);
ccamr_status ccamr_detail_result(ccamr_state *state, ccamr_value *out);
ccamr_status ccamr_detail_global_get(ccamr_state *state, const char *name, ccamr_value *out);
ccamr_status ccamr_detail_global_set(ccamr_state *state, const char *name, const ccamr_value *value);
ccamr_status ccamr_detail_register_function(ccamr_state *state, const char *name,
                                           ccamr_c_function fn, void *userdata);
ccamr_status ccamr_detail_call(ccamr_state *state, const char *name,
                               const ccamr_value *args, size_t argc,
                               ccamr_value *results, size_t capacity, size_t *count);

/* Multi-value result list (part of ABI 1.0). A list owns its primitive and
 * string payloads. `ccamr_values_release` releases those payloads and invalidates
 * the handle; the list header itself is owned by the state (bounded per state,
 * recycled after release) and is reclaimed by `ccamr_close`, so a double release
 * is a *detected* `CCAMR_STATUS_INVALID_ARGUMENT` instead of a double free, and
 * `count`/`get` on a released handle fail the same way. After release the handle
 * must not be used again. Object handles inside a list are borrowed, exactly
 * like the other value paths. */
typedef struct ccamr_values ccamr_values; /* opaque, caller-owned handle */
ccamr_status ccamr_detail_call_values(ccamr_state *state, const char *name,
                                      const ccamr_value *args, size_t argc,
                                      ccamr_values **out_values);
ccamr_status ccamr_detail_values_count(const ccamr_values *values, size_t *count);
ccamr_status ccamr_detail_values_get(const ccamr_values *values, size_t index,
                                     ccamr_value *out);
ccamr_status ccamr_detail_values_release(ccamr_values *values);

/* Raw table/object accessors (part of ABI 1.0). They operate on a borrowed
 * handle from the active VM heap and never dispatch metamethods:
 * `ccamr_gettable`/`ccamr_settable` are raw reads/writes, `ccamr_next` walks
 * the raw key order, `ccamr_rawlen` is Lua's `#` without `__len`. A handle that
 * is not a table, or that belongs to another state, yields
 * `CCAMR_STATUS_INVALID_ARGUMENT`; a table access with no active VM heap yields
 * `CCAMR_STATUS_UNSUPPORTED`. */
ccamr_status ccamr_detail_newtable(ccamr_state *state, ccamr_value *out);
ccamr_status ccamr_detail_gettable(ccamr_state *state, const ccamr_value *table,
                                   const ccamr_value *key, ccamr_value *out);
ccamr_status ccamr_detail_settable(ccamr_state *state, const ccamr_value *table,
                                   const ccamr_value *key, const ccamr_value *value);
ccamr_status ccamr_detail_rawlen(ccamr_state *state, const ccamr_value *value, size_t *out);
ccamr_status ccamr_detail_next(ccamr_state *state, const ccamr_value *table,
                               const ccamr_value *key, ccamr_value *out_key,
                               ccamr_value *out_value, int *done);
ccamr_status ccamr_detail_report_error(ccamr_state *state, ccamr_status status, const char *message);
ccamr_status ccamr_detail_value_to_integer(const ccamr_value *value, int64_t *out);
ccamr_status ccamr_detail_value_to_number(const ccamr_value *value, double *out);
ccamr_status ccamr_detail_value_to_boolean(const ccamr_value *value, int *out);
const char *ccamr_detail_value_string(const ccamr_value *value, size_t *size);
const char *ccamr_detail_tag_name(ccamr_tag tag);
int ccamr_detail_abi_version(void);

/* ------------------------------------------------------------------ */
/* Value constructors and accessors: pure C, no allocation.            */
/* ------------------------------------------------------------------ */

static inline ccamr_value ccamr_value_nil(void) {
    ccamr_value value;
    value.tag = CCAMR_TAG_NIL;
    value.as.integer = 0;
    value.as.number = 0.0;
    value.as.string.bytes = NULL;
    value.as.string.size = 0;
    value.as.object.handle = NULL;
    return value;
}

static inline ccamr_value ccamr_value_boolean(int truth) {
    ccamr_value value = ccamr_value_nil();
    value.tag = CCAMR_TAG_BOOLEAN;
    value.as.boolean = truth != 0;
    return value;
}

static inline ccamr_value ccamr_value_integer(int64_t integer) {
    ccamr_value value = ccamr_value_nil();
    value.tag = CCAMR_TAG_INTEGER;
    value.as.integer = integer;
    return value;
}

static inline ccamr_value ccamr_value_number(double number) {
    ccamr_value value = ccamr_value_nil();
    value.tag = CCAMR_TAG_NUMBER;
    value.as.number = number;
    return value;
}

/* `bytes` is borrowed for the duration of the call that receives the value. */
static inline ccamr_value ccamr_value_string(const char *bytes, size_t size) {
    ccamr_value value = ccamr_value_nil();
    value.tag = CCAMR_TAG_STRING;
    value.as.string.bytes = bytes;
    value.as.string.size = size;
    return value;
}

/* Wraps an opaque object handle (table/function/userdata/thread). */
static inline ccamr_value ccamr_value_handle(ccamr_tag tag, const void *handle) {
    ccamr_value value = ccamr_value_nil();
    value.tag = tag;
    value.as.object.handle = handle;
    return value;
}

static inline ccamr_tag ccamr_value_tag(const ccamr_value *value) {
    return value == NULL ? CCAMR_TAG_NIL : value->tag;
}

static inline int ccamr_value_is_nil(const ccamr_value *value) {
    return ccamr_value_tag(value) == CCAMR_TAG_NIL;
}

static inline int ccamr_value_is_table(const ccamr_value *value) {
    return ccamr_value_tag(value) == CCAMR_TAG_TABLE;
}

static inline int ccamr_value_is_function(const ccamr_value *value) {
    return ccamr_value_tag(value) == CCAMR_TAG_FUNCTION;
}

/* Conversions. They validate the tag and report CCAMR_STATUS_INVALID_ARGUMENT
 * on a mismatch; integers convert to numbers exactly, numbers to integers only
 * when the value is integral (Lua's `lua_tointegerx` rule). */
static inline ccamr_status ccamr_value_to_integer(const ccamr_value *value, int64_t *out) {
    return ccamr_detail_value_to_integer(value, out);
}

static inline ccamr_status ccamr_value_to_number(const ccamr_value *value, double *out) {
    return ccamr_detail_value_to_number(value, out);
}

static inline ccamr_status ccamr_value_to_boolean(const ccamr_value *value, int *out) {
    return ccamr_detail_value_to_boolean(value, out);
}

/* String bytes of a `CCAMR_TAG_STRING` value, or NULL for any other tag. */
static inline const char *ccamr_value_string_bytes(const ccamr_value *value, size_t *size) {
    return ccamr_detail_value_string(value, size);
}

/* ------------------------------------------------------------------ */
/* Convenience wrappers: no exceptions, no allocation by the caller.   */
/* ------------------------------------------------------------------ */

static inline ccamr_status ccamr_options_default(ccamr_options *options) {
    return ccamr_detail_options_default(options);
}

static inline ccamr_status ccamr_open(const ccamr_options *options, ccamr_state **out_state) {
    return ccamr_detail_open(options, out_state);
}

static inline ccamr_status ccamr_execute(ccamr_state *state, const char *source, size_t length) {
    return ccamr_detail_execute(state, source, length);
}

/* Convenience: `source` must be NUL terminated. */
static inline ccamr_status ccamr_execute_string(ccamr_state *state, const char *source) {
    size_t length = 0;
    const char *cursor = source;
    if (cursor != NULL) {
        while (cursor[length] != '\0') ++length;
    }
    return ccamr_detail_execute(state, source, length);
}

static inline ccamr_status ccamr_close(ccamr_state *state) {
    return ccamr_detail_close(state);
}

/* Last value produced by `ccamr_execute`/`ccamr_global_get` on `state`. The
 * result of `return a, b` is `a` (single-value transport). */
static inline ccamr_status ccamr_result(ccamr_state *state, ccamr_value *out) {
    return ccamr_detail_result(state, out);
}

static inline ccamr_status ccamr_global_get(ccamr_state *state, const char *name, ccamr_value *out) {
    return ccamr_detail_global_get(state, name, out);
}

static inline ccamr_status ccamr_global_set(ccamr_state *state, const char *name,
                                           const ccamr_value *value) {
    return ccamr_detail_global_set(state, name, value);
}

static inline ccamr_status ccamr_register_function(ccamr_state *state, const char *name,
                                                   ccamr_c_function fn, void *userdata) {
    return ccamr_detail_register_function(state, name, fn, userdata);
}

/* Calls a registered C function (or a native library function) by name under
 * the protected-call seam. `results` may be NULL when `capacity` is 0. */
static inline ccamr_status ccamr_call(ccamr_state *state, const char *name,
                                     const ccamr_value *args, size_t argc,
                                     ccamr_value *results, size_t capacity, size_t *count) {
    return ccamr_detail_call(state, name, args, argc, results, capacity, count);
}

/* Calls a registered function and returns every result in a value list. */
static inline ccamr_status ccamr_call_values(ccamr_state *state, const char *name,
                                             const ccamr_value *args, size_t argc,
                                             ccamr_values **out_values) {
    return ccamr_detail_call_values(state, name, args, argc, out_values);
}

static inline ccamr_status ccamr_values_count(const ccamr_values *values, size_t *count) {
    return ccamr_detail_values_count(values, count);
}

static inline ccamr_status ccamr_values_get(const ccamr_values *values, size_t index,
                                            ccamr_value *out) {
    return ccamr_detail_values_get(values, index, out);
}

/* Releases a value list and every payload it owns. Safe on NULL. */
static inline ccamr_status ccamr_values_release(ccamr_values *values) {
    return ccamr_detail_values_release(values);
}

/* Table/object accessors. See docs/embedding.md for the handle-lifetime rule. */
static inline ccamr_status ccamr_newtable(ccamr_state *state, ccamr_value *out) {
    return ccamr_detail_newtable(state, out);
}

static inline ccamr_status ccamr_gettable(ccamr_state *state, const ccamr_value *table,
                                          const ccamr_value *key, ccamr_value *out) {
    return ccamr_detail_gettable(state, table, key, out);
}

static inline ccamr_status ccamr_settable(ccamr_state *state, const ccamr_value *table,
                                          const ccamr_value *key, const ccamr_value *value) {
    return ccamr_detail_settable(state, table, key, value);
}

static inline ccamr_status ccamr_rawlen(ccamr_state *state, const ccamr_value *value,
                                        size_t *out) {
    return ccamr_detail_rawlen(state, value, out);
}

/* Raw `next`. On the first call pass a nil key. When `*done` is non-zero there
 * are no more entries and both outputs are nil. An unknown non-nil key is
 * `CCAMR_STATUS_INVALID_ARGUMENT` (Lua's "invalid key to 'next'"). */
static inline ccamr_status ccamr_next(ccamr_state *state, const ccamr_value *table,
                                      const ccamr_value *key, ccamr_value *out_key,
                                      ccamr_value *out_value, int *done) {
    return ccamr_detail_next(state, table, key, out_key, out_value, done);
}

/* Records a failure message for the current C callback (or any caller). The
 * message is copied into the state's error slot. */
static inline ccamr_status ccamr_report_error(ccamr_state *state, ccamr_status status,
                                             const char *message) {
    return ccamr_detail_report_error(state, status, message);
}

/* Last error message for `state`, or NULL when it has no recorded error. The
 * pointer stays valid until the next operation on the same state or
 * `ccamr_close`. `line`/`column` are optional out-parameters (1-based). */
static inline const char *ccamr_error(const ccamr_state *state, size_t *line, size_t *column) {
    return ccamr_detail_error(state, line, column);
}

static inline const char *ccamr_status_name(ccamr_status status) {
    switch (status) {
    case CCAMR_STATUS_OK: return "ok";
    case CCAMR_STATUS_COMPILE_ERROR: return "compile_error";
    case CCAMR_STATUS_RUNTIME_ERROR: return "runtime_error";
    case CCAMR_STATUS_LIMIT_EXCEEDED: return "limit_exceeded";
    case CCAMR_STATUS_UNSUPPORTED: return "unsupported";
    case CCAMR_STATUS_INVALID_ARGUMENT: return "invalid_argument";
    case CCAMR_STATUS_OUT_OF_MEMORY: return "out_of_memory";
    case CCAMR_STATUS_CLOSED: return "closed";
    }
    return "runtime_error";
}

static inline const char *ccamr_tag_name(ccamr_tag tag) {
    return ccamr_detail_tag_name(tag);
}

/* Packed ABI version of the compiled C layer; compare with
 * `CCAMR_C_ABI_VERSION` at run time. */
static inline int ccamr_abi_version(void) {
    return ccamr_detail_abi_version();
}

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* CCAMR_C_H */

/* ------------------------------------------------------------------ */
/* Optional single-translation-unit C ABI implementation (C++ only).   */
/* ------------------------------------------------------------------ */
#if defined(__cplusplus) && defined(CCAMR_C_IMPLEMENTATION) && !defined(CCAMR_C_IMPLEMENTATION_DONE)
#define CCAMR_C_IMPLEMENTATION_DONE 1

#include "embed.hpp"
#include "gc.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <exception>
#include <memory>
#include <new>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ccamr_c_detail {

/* One registered C callback plus its userdata. Defined before `ccamr_state`
   because the handle owns a bounded vector of them. */
struct CFunctionEntry {
    ccamr_c_function fn = nullptr;
    void *userdata = nullptr;
};

}  // namespace ccamr_c_detail

/* Owns the payloads of one `ccamr_values` list. The deque keeps every string
   reference stable while the vector of tagged views is built, so `get` can
   return borrowed pointers for the whole list lifetime. The header itself is
   owned by the state that produced it (see `ccamr_state::value_lists`), which is
   what makes a double release a detected error instead of a double free. */
struct ccamr_values {
    std::deque<std::string> borrows;
    std::vector<ccamr_value> values;
    /* Set by `ccamr_values_release`; such a header is recycled, never read. */
    bool released = false;
};

/* Opaque handle definition: one C ABI state owns exactly one ccamr::Engine. */
struct ccamr_state {
    explicit ccamr_state(ccamr::StateOptions options) : engine(std::move(options)) {}
    ccamr::Engine engine;
    /* Last value produced by an execute/eval, borrowed by ccamr_result. */
    ccamr::Value last_value{};
    /* Per-operation pool of borrowed string payloads; a std::deque keeps
       references to earlier elements valid while it grows. */
    std::deque<std::string> borrows;
    /* Message set by ccamr_report_error inside a C callback. */
    std::string pending_error{};
    /* Bounded C callback slots; the slot index doubles as the thunk identity. */
    std::vector<ccamr_c_detail::CFunctionEntry> functions{};
    /* Every multi-value list this state produced, live or released, so a
       released handle stays a valid pointer to a recognisable header and the
       whole pool is reclaimed by `ccamr_detail_close`. */
    std::vector<std::unique_ptr<ccamr_values>> value_lists{};

    /* Number of live (not yet released) lists. */
    std::size_t live_value_lists() const {
        std::size_t live = 0;
        for (const auto &list : value_lists)
            if (list != nullptr && !list->released) ++live;
        return live;
    }
    /* Reuse a released header, or append a fresh one. Returns NULL when the
       per-state pool is exhausted (`max_value_lists`), which the caller reports
       as a limit error. */
    ccamr_values *acquire_values() {
        for (auto &list : value_lists) {
            if (list != nullptr && list->released) {
                list->released = false;
                list->borrows.clear();
                list->values.clear();
                return list.get();
            }
        }
        if (value_lists.size() >= 1024) return nullptr;
        value_lists.push_back(std::unique_ptr<ccamr_values>(new ccamr_values()));
        return value_lists.back().get();
    }
};

namespace ccamr_c_detail {

constexpr std::size_t max_c_functions = 32;
constexpr std::size_t max_c_results = 8;
/* Internal registry key holding this handle's own address, so a native thunk
   (which only receives `ccamr::State&`) can recover the C handle. Not part of
   the public API and revoked on close. */
inline constexpr std::string_view self_key = "__ccamr_c.state";

inline ccamr::ErrorKind kind_of(ccamr_status status) noexcept {
    switch (status) {
    case CCAMR_STATUS_COMPILE_ERROR: return ccamr::ErrorKind::compile;
    case CCAMR_STATUS_RUNTIME_ERROR: return ccamr::ErrorKind::runtime;
    case CCAMR_STATUS_LIMIT_EXCEEDED: return ccamr::ErrorKind::limit;
    case CCAMR_STATUS_UNSUPPORTED: return ccamr::ErrorKind::unsupported;
    case CCAMR_STATUS_INVALID_ARGUMENT: return ccamr::ErrorKind::invalid_argument;
    case CCAMR_STATUS_OUT_OF_MEMORY: return ccamr::ErrorKind::out_of_memory;
    case CCAMR_STATUS_OK:
    case CCAMR_STATUS_CLOSED: break;
    }
    return ccamr::ErrorKind::runtime;
}

inline ccamr_status to_c_status(ccamr::Status status) noexcept {
    switch (status) {
    case ccamr::Status::ok: return CCAMR_STATUS_OK;
    case ccamr::Status::compile_error: return CCAMR_STATUS_COMPILE_ERROR;
    case ccamr::Status::runtime_error: return CCAMR_STATUS_RUNTIME_ERROR;
    case ccamr::Status::limit_exceeded: return CCAMR_STATUS_LIMIT_EXCEEDED;
    case ccamr::Status::unsupported: return CCAMR_STATUS_UNSUPPORTED;
    case ccamr::Status::invalid_argument: return CCAMR_STATUS_INVALID_ARGUMENT;
    case ccamr::Status::out_of_memory: return CCAMR_STATUS_OUT_OF_MEMORY;
    }
    return CCAMR_STATUS_RUNTIME_ERROR;
}

inline ccamr_state *self_of(ccamr::State &state) noexcept {
    const ccamr::Value *stored = state.find_value(self_key);
    if (stored == nullptr) return nullptr;
    const auto *integer = std::get_if<std::int64_t>(&stored->storage());
    if (integer == nullptr) return nullptr;
    return reinterpret_cast<ccamr_state *>(static_cast<std::uintptr_t>(static_cast<std::uint64_t>(*integer)));
}

inline void record(ccamr_state &state, ccamr::ErrorKind kind, ccamr::Span where, std::string message) {
    if (state.engine.state() != nullptr) state.engine.state()->record_error(kind, where, message);
    state.engine.record_failure(ccamr::status_from_kind(kind), std::move(message), where);
}

/* Value conversion. The pool outlives every ccamr_value it produces, so a
   returned string's bytes stay valid until the pool is cleared. */
inline ccamr_value make_c_value(const ccamr::Value &value, std::deque<std::string> &pool) {
    ccamr_value out = ccamr_value_nil();
    const ccamr::Value::Storage &storage = value.storage();
    switch (storage.index()) {
    case 0: /* monostate */ break;
    case 1: /* bool */
        out.tag = CCAMR_TAG_BOOLEAN;
        out.as.boolean = std::get<bool>(storage) ? 1 : 0;
        break;
    case 2: /* std::int64_t */
        out.tag = CCAMR_TAG_INTEGER;
        out.as.integer = std::get<std::int64_t>(storage);
        break;
    case 3: /* double */
        out.tag = CCAMR_TAG_NUMBER;
        out.as.number = std::get<double>(storage);
        break;
    case 4: { /* std::string */
        pool.push_back(std::get<std::string>(storage));
        const std::string &text = pool.back();
        out.tag = CCAMR_TAG_STRING;
        out.as.string.bytes = text.c_str();
        out.as.string.size = text.size();
        break;
    }
    case 5: { /* Object* */
        const ccamr::Object *object = std::get<ccamr::Object *>(storage);
        const std::string_view kind = ccamr::object_type_name(object);
        if (kind == std::string_view("function")) out.tag = CCAMR_TAG_FUNCTION;
        else if (kind == std::string_view("userdata")) out.tag = CCAMR_TAG_USERDATA;
        else if (kind == std::string_view("thread")) out.tag = CCAMR_TAG_THREAD;
        else out.tag = CCAMR_TAG_TABLE;
        out.as.object.handle = object;
        break;
    }
    default: break;
    }
    return out;
}

inline bool from_c_value(const ccamr_value *value, ccamr::Value &out) {
    if (value == nullptr) return false;
    switch (value->tag) {
    case CCAMR_TAG_NIL: out = ccamr::Value(); return true;
    case CCAMR_TAG_BOOLEAN: out = ccamr::Value(value->as.boolean != 0); return true;
    case CCAMR_TAG_INTEGER: out = ccamr::Value(static_cast<std::int64_t>(value->as.integer)); return true;
    case CCAMR_TAG_NUMBER: out = ccamr::Value(static_cast<double>(value->as.number)); return true;
    case CCAMR_TAG_STRING:
        if (value->as.string.bytes == nullptr) return false;
        out = ccamr::Value(std::string(value->as.string.bytes, value->as.string.size));
        return true;
    case CCAMR_TAG_TABLE:
    case CCAMR_TAG_FUNCTION:
    case CCAMR_TAG_USERDATA:
    case CCAMR_TAG_THREAD:
        out = ccamr::Value(const_cast<ccamr::Object *>(
            static_cast<const ccamr::Object *>(value->as.object.handle)));
        return true;
    }
    return false;
}

struct MultiResult {
    bool ok = true;
    ccamr::ValueList values{};
    ccamr::ErrorKind kind = ccamr::ErrorKind::runtime;
    std::string message{};
    ccamr::Span where{};
};

inline MultiResult call_protected_multi(ccamr_state &state, ccamr::NativeMultiFn fn,
                                        std::vector<ccamr::Value> args, ccamr::Span where) {
    MultiResult out;
    if (fn == nullptr) {
        out.ok = false;
        out.kind = ccamr::ErrorKind::invalid_argument;
        out.message = "null native function";
        out.where = where;
    } else if (state.engine.state() == nullptr || !state.engine.state()->enter_call()) {
        out.ok = false;
        out.kind = ccamr::ErrorKind::limit;
        out.message = "call nesting limit exceeded";
        out.where = where;
    } else {
        try {
            out.values = fn(*state.engine.state(), std::span<const ccamr::Value>(args.data(), args.size()), where);
        } catch (const ccamr::StateError &error) {
            out.ok = false;
            out.kind = error.kind();
            out.message = error.what();
            out.where = error.where();
        } catch (const ccamr::Error &error) {
            out.ok = false;
            out.kind = ccamr::ErrorKind::compile;
            out.message = error.what();
            out.where = error.where();
        } catch (const std::bad_alloc &) {
            out.ok = false;
            out.kind = ccamr::ErrorKind::out_of_memory;
            out.message = "out of memory in native function";
        } catch (const std::exception &error) {
            out.ok = false;
            out.kind = ccamr::ErrorKind::runtime;
            out.message = error.what();
        } catch (...) {
            out.ok = false;
            out.kind = ccamr::ErrorKind::runtime;
            out.message = "unknown error in native function";
        }
        state.engine.state()->leave_call();
    }
    if (!out.ok) record(state, out.kind, out.where, out.message);
    return out;
}

}  // namespace ccamr_c_detail

namespace ccamr_c_detail {

ccamr::ValueList c_dispatch(std::size_t slot, ccamr::State &state,
                            std::span<const ccamr::Value> args, ccamr::Span where);

/* One distinct thunk address per C-function slot: `NativeMultiFn` carries no
   userdata, so the slot index is carried by the function identity instead. */
template <int Slot>
inline ccamr::ValueList c_thunk(ccamr::State &state, std::span<const ccamr::Value> args,
                                ccamr::Span where) {
    return c_dispatch(static_cast<std::size_t>(Slot), state, args, where);
}

#define CCAMR_C_THUNK_ENTRY(n) &ccamr_c_detail::c_thunk<n>,
inline constexpr ccamr::NativeMultiFn c_thunks[max_c_functions] = {CCAMR_C_THUNK_ENTRY(0)
    CCAMR_C_THUNK_ENTRY(1) CCAMR_C_THUNK_ENTRY(2) CCAMR_C_THUNK_ENTRY(3)
    CCAMR_C_THUNK_ENTRY(4) CCAMR_C_THUNK_ENTRY(5) CCAMR_C_THUNK_ENTRY(6)
    CCAMR_C_THUNK_ENTRY(7) CCAMR_C_THUNK_ENTRY(8) CCAMR_C_THUNK_ENTRY(9)
    CCAMR_C_THUNK_ENTRY(10) CCAMR_C_THUNK_ENTRY(11) CCAMR_C_THUNK_ENTRY(12)
    CCAMR_C_THUNK_ENTRY(13) CCAMR_C_THUNK_ENTRY(14) CCAMR_C_THUNK_ENTRY(15)
    CCAMR_C_THUNK_ENTRY(16) CCAMR_C_THUNK_ENTRY(17) CCAMR_C_THUNK_ENTRY(18)
    CCAMR_C_THUNK_ENTRY(19) CCAMR_C_THUNK_ENTRY(20) CCAMR_C_THUNK_ENTRY(21)
    CCAMR_C_THUNK_ENTRY(22) CCAMR_C_THUNK_ENTRY(23) CCAMR_C_THUNK_ENTRY(24)
    CCAMR_C_THUNK_ENTRY(25) CCAMR_C_THUNK_ENTRY(26) CCAMR_C_THUNK_ENTRY(27)
    CCAMR_C_THUNK_ENTRY(28) CCAMR_C_THUNK_ENTRY(29) CCAMR_C_THUNK_ENTRY(30)
    CCAMR_C_THUNK_ENTRY(31)};
#undef CCAMR_C_THUNK_ENTRY

/* Single-value adapter per slot: the VM publishes native globals from the
   single-value table, so a C function is registered in both tables and the
   single adapter returns the first result (Lua's expression adjustment). */
template <int Slot>
inline ccamr::Value c_thunk_single(ccamr::State &state, std::span<const ccamr::Value> args,
                                   ccamr::Span where) {
    const ccamr::ValueList values = c_dispatch(static_cast<std::size_t>(Slot), state, args, where);
    return values.empty() ? ccamr::Value() : values[0];
}

#define CCAMR_C_SINGLE_ENTRY(n) &ccamr_c_detail::c_thunk_single<n>,
inline constexpr ccamr::NativeFn c_single_thunks[max_c_functions] = {CCAMR_C_SINGLE_ENTRY(0)
    CCAMR_C_SINGLE_ENTRY(1) CCAMR_C_SINGLE_ENTRY(2) CCAMR_C_SINGLE_ENTRY(3)
    CCAMR_C_SINGLE_ENTRY(4) CCAMR_C_SINGLE_ENTRY(5) CCAMR_C_SINGLE_ENTRY(6)
    CCAMR_C_SINGLE_ENTRY(7) CCAMR_C_SINGLE_ENTRY(8) CCAMR_C_SINGLE_ENTRY(9)
    CCAMR_C_SINGLE_ENTRY(10) CCAMR_C_SINGLE_ENTRY(11) CCAMR_C_SINGLE_ENTRY(12)
    CCAMR_C_SINGLE_ENTRY(13) CCAMR_C_SINGLE_ENTRY(14) CCAMR_C_SINGLE_ENTRY(15)
    CCAMR_C_SINGLE_ENTRY(16) CCAMR_C_SINGLE_ENTRY(17) CCAMR_C_SINGLE_ENTRY(18)
    CCAMR_C_SINGLE_ENTRY(19) CCAMR_C_SINGLE_ENTRY(20) CCAMR_C_SINGLE_ENTRY(21)
    CCAMR_C_SINGLE_ENTRY(22) CCAMR_C_SINGLE_ENTRY(23) CCAMR_C_SINGLE_ENTRY(24)
    CCAMR_C_SINGLE_ENTRY(25) CCAMR_C_SINGLE_ENTRY(26) CCAMR_C_SINGLE_ENTRY(27)
    CCAMR_C_SINGLE_ENTRY(28) CCAMR_C_SINGLE_ENTRY(29) CCAMR_C_SINGLE_ENTRY(30)
    CCAMR_C_SINGLE_ENTRY(31)};
#undef CCAMR_C_SINGLE_ENTRY

inline ccamr_status to_c_status_kind(ccamr::ErrorKind kind) noexcept {
    switch (kind) {
    case ccamr::ErrorKind::compile: return CCAMR_STATUS_COMPILE_ERROR;
    case ccamr::ErrorKind::runtime: return CCAMR_STATUS_RUNTIME_ERROR;
    case ccamr::ErrorKind::limit: return CCAMR_STATUS_LIMIT_EXCEEDED;
    case ccamr::ErrorKind::unsupported: return CCAMR_STATUS_UNSUPPORTED;
    case ccamr::ErrorKind::out_of_memory: return CCAMR_STATUS_OUT_OF_MEMORY;
    case ccamr::ErrorKind::invalid_argument: return CCAMR_STATUS_INVALID_ARGUMENT;
    }
    return CCAMR_STATUS_RUNTIME_ERROR;
}

/* Shared tail for every entry point: never let an exception escape. */
template <class Body>
inline ccamr_status guard(ccamr_state *state, ccamr_status fallback, Body &&body) noexcept {
    try {
        return body();
    } catch (const ccamr::Error &error) {
        if (state != nullptr) record(*state, ccamr::ErrorKind::runtime, error.where(), error.what());
        return fallback;
    } catch (const std::bad_alloc &) {
        if (state != nullptr) record(*state, ccamr::ErrorKind::out_of_memory, ccamr::Span{}, "out of memory");
        return CCAMR_STATUS_OUT_OF_MEMORY;
    } catch (const std::exception &error) {
        if (state != nullptr) record(*state, ccamr::ErrorKind::runtime, ccamr::Span{}, error.what());
        return fallback;
    } catch (...) {
        if (state != nullptr) record(*state, ccamr::ErrorKind::runtime, ccamr::Span{}, "unknown error");
        return fallback;
    }
}

inline ccamr::ValueList c_dispatch(std::size_t slot, ccamr::State &state,
                                   std::span<const ccamr::Value> args, ccamr::Span where) {
    ccamr_state *self = self_of(state);
    if (self == nullptr) ccamr::raise(ccamr::ErrorKind::runtime, where, "C ABI: state handle unavailable");
    if (slot >= self->functions.size() || self->functions[slot].fn == nullptr)
        ccamr::raise(ccamr::ErrorKind::invalid_argument, where, "C ABI: function is not registered");

    std::vector<ccamr::Value> copied(args.begin(), args.end());
    std::deque<std::string> pool;
    std::vector<ccamr_value> c_args(copied.size());
    for (std::size_t i = 0; i < copied.size(); ++i) c_args[i] = make_c_value(copied[i], pool);

    std::array<ccamr_value, max_c_results> results{};
    for (ccamr_value &result : results) result = ccamr_value_nil();
    std::size_t count = 0;
    self->pending_error.clear();
    ccamr_status status = self->functions[slot].fn(
        self, self->functions[slot].userdata, c_args.empty() ? nullptr : c_args.data(), c_args.size(),
        results.data(), results.size(), &count);
    if (status != CCAMR_STATUS_OK) {
        const ccamr_status code = status == CCAMR_STATUS_CLOSED ? CCAMR_STATUS_RUNTIME_ERROR : status;
        const std::string message =
            self->pending_error.empty() ? std::string(ccamr_status_name(code)) : self->pending_error;
        ccamr::raise(kind_of(code), where, message);
    }
    if (count > results.size()) count = results.size();
    ccamr::ValueList out;
    for (std::size_t i = 0; i < count; ++i) {
        ccamr::Value value;
        if (!from_c_value(&results[i], value))
            ccamr::raise(ccamr::ErrorKind::invalid_argument, where, "C ABI: invalid result value");
        out.push_back(std::move(value));
    }
    return out;
}

}  // namespace ccamr_c_detail

extern "C" {

int ccamr_detail_abi_version(void) { return CCAMR_C_ABI_VERSION; }

const char *ccamr_detail_tag_name(ccamr_tag tag) {
    switch (tag) {
    case CCAMR_TAG_NIL: return "nil";
    case CCAMR_TAG_BOOLEAN: return "boolean";
    case CCAMR_TAG_INTEGER: return "integer";
    case CCAMR_TAG_NUMBER: return "number";
    case CCAMR_TAG_STRING: return "string";
    case CCAMR_TAG_TABLE: return "table";
    case CCAMR_TAG_FUNCTION: return "function";
    case CCAMR_TAG_USERDATA: return "userdata";
    case CCAMR_TAG_THREAD: return "thread";
    }
    return "nil";
}

const char *ccamr_detail_value_string(const ccamr_value *value, size_t *size) {
    if (size != NULL) *size = 0;
    if (value == NULL || value->tag != CCAMR_TAG_STRING) return NULL;
    if (size != NULL) *size = value->as.string.size;
    return value->as.string.bytes;
}

ccamr_status ccamr_detail_value_to_integer(const ccamr_value *value, int64_t *out) {
    if (value == NULL || out == NULL) return CCAMR_STATUS_INVALID_ARGUMENT;
    if (value->tag == CCAMR_TAG_INTEGER) {
        *out = value->as.integer;
        return CCAMR_STATUS_OK;
    }
    if (value->tag == CCAMR_TAG_NUMBER) {
        const double number = value->as.number;
        if (!std::isfinite(number) || number != std::trunc(number)) return CCAMR_STATUS_INVALID_ARGUMENT;
        if (number < -9223372036854775808.0 || number >= 9223372036854775808.0)
            return CCAMR_STATUS_INVALID_ARGUMENT;
        *out = static_cast<int64_t>(number);
        return CCAMR_STATUS_OK;
    }
    return CCAMR_STATUS_INVALID_ARGUMENT;
}

ccamr_status ccamr_detail_value_to_number(const ccamr_value *value, double *out) {
    if (value == NULL || out == NULL) return CCAMR_STATUS_INVALID_ARGUMENT;
    if (value->tag == CCAMR_TAG_NUMBER) {
        *out = value->as.number;
        return CCAMR_STATUS_OK;
    }
    if (value->tag == CCAMR_TAG_INTEGER) {
        *out = static_cast<double>(value->as.integer);
        return CCAMR_STATUS_OK;
    }
    return CCAMR_STATUS_INVALID_ARGUMENT;
}

ccamr_status ccamr_detail_value_to_boolean(const ccamr_value *value, int *out) {
    if (out == NULL) return CCAMR_STATUS_INVALID_ARGUMENT;
    /* Lua truthiness: only nil and false are false. */
    const int false_like = (value == NULL || value->tag == CCAMR_TAG_NIL ||
                            (value->tag == CCAMR_TAG_BOOLEAN && value->as.boolean == 0));
    *out = false_like ? 0 : 1;
    return CCAMR_STATUS_OK;
}

ccamr_status ccamr_detail_report_error(ccamr_state *state, ccamr_status status, const char *message) {
    if (state == NULL) return CCAMR_STATUS_INVALID_ARGUMENT;
    try {
        state->pending_error = message != NULL ? std::string(message) : std::string(ccamr_status_name(status));
        return CCAMR_STATUS_OK;
    } catch (...) {
        return CCAMR_STATUS_OUT_OF_MEMORY;
    }
}

} /* extern "C" */

extern "C" {

ccamr_status ccamr_detail_options_default(ccamr_options *options) {
    if (options == NULL) return CCAMR_STATUS_INVALID_ARGUMENT;
    const ccamr::Limits defaults{};
    options->source_bytes = defaults.source_bytes;
    options->tokens = defaults.tokens;
    options->nesting = defaults.nesting;
    options->instructions = defaults.instructions;
    options->stack = defaults.stack;
    options->locals = defaults.locals;
    options->heap_budget = ccamr::default_heap_budget;
    options->allow_io = 0;
    options->allow_filesystem = 0;
    options->allow_process = 0;
    options->allow_native_modules = 0;
    options->allow_network = 0;
    return CCAMR_STATUS_OK;
}

ccamr_status ccamr_detail_open(const ccamr_options *options, ccamr_state **out_state) {
    if (out_state == NULL) return CCAMR_STATUS_INVALID_ARGUMENT;
    *out_state = NULL;
    try {
        ccamr_options defaults;
        if (ccamr_detail_options_default(&defaults) != CCAMR_STATUS_OK) return CCAMR_STATUS_INVALID_ARGUMENT;
        const ccamr_options &chosen = options != NULL ? *options : defaults;
        ccamr::StateOptions state_options{};
        const ccamr::Limits limit_defaults{};
        state_options.limits.source_bytes = chosen.source_bytes ? chosen.source_bytes : limit_defaults.source_bytes;
        state_options.limits.tokens = chosen.tokens ? chosen.tokens : limit_defaults.tokens;
        state_options.limits.nesting = chosen.nesting ? chosen.nesting : limit_defaults.nesting;
        state_options.limits.instructions = chosen.instructions ? chosen.instructions : limit_defaults.instructions;
        state_options.limits.stack = chosen.stack ? chosen.stack : limit_defaults.stack;
        state_options.limits.locals = chosen.locals ? chosen.locals : limit_defaults.locals;
        state_options.heap_budget = chosen.heap_budget ? chosen.heap_budget : ccamr::default_heap_budget;
        state_options.capabilities.io = chosen.allow_io != 0;
        state_options.capabilities.filesystem = chosen.allow_filesystem != 0;
        state_options.capabilities.process = chosen.allow_process != 0;
        state_options.capabilities.native_modules = chosen.allow_native_modules != 0;
        state_options.capabilities.network = chosen.allow_network != 0;
        std::unique_ptr<ccamr_state> handle(new ccamr_state(std::move(state_options)));
        if (!handle->engine.is_open()) return CCAMR_STATUS_OUT_OF_MEMORY;
        *out_state = handle.release();
        return CCAMR_STATUS_OK;
    } catch (const std::bad_alloc &) {
        return CCAMR_STATUS_OUT_OF_MEMORY;
    } catch (...) {
        *out_state = NULL;
        return CCAMR_STATUS_OUT_OF_MEMORY;
    }
}

ccamr_status ccamr_detail_close(ccamr_state *state) {
    if (state == NULL) return CCAMR_STATUS_INVALID_ARGUMENT;
    try {
        if (ccamr::State *inner = state->engine.state(); inner != nullptr) inner->unregister_value(ccamr_c_detail::self_key);
        delete state;
        return CCAMR_STATUS_OK;
    } catch (...) {
        return CCAMR_STATUS_RUNTIME_ERROR;
    }
}

ccamr_status ccamr_detail_execute(ccamr_state *state, const char *source, size_t length) {
    if (state == NULL) return CCAMR_STATUS_INVALID_ARGUMENT;
    if (source == NULL && length != 0) return CCAMR_STATUS_INVALID_ARGUMENT;
    return ccamr_c_detail::guard(state, CCAMR_STATUS_RUNTIME_ERROR, [&]() -> ccamr_status {
        if (!state->engine.is_open()) return CCAMR_STATUS_CLOSED;
        const char *text = source != NULL ? source : "";
        ccamr::EmbedResult result = state->engine.eval(std::string_view(text, length));
        return result.ok() ? CCAMR_STATUS_OK : ccamr_c_detail::to_c_status(result.status);
    });
}

const char *ccamr_detail_error(const ccamr_state *state, size_t *line, size_t *column) {
    if (line != NULL) *line = 1;
    if (column != NULL) *column = 1;
    if (state == NULL) return NULL;
    const std::string &message = state->engine.error_message();
    if (message.empty()) return NULL;
    const ccamr::Span where = state->engine.error_span();
    if (line != NULL) *line = where.begin.line == 0 ? 1 : where.begin.line;
    if (column != NULL) *column = where.begin.column == 0 ? 1 : where.begin.column;
    return message.c_str();
}

ccamr_status ccamr_detail_result(ccamr_state *state, ccamr_value *out) {
    if (state == NULL || out == NULL) return CCAMR_STATUS_INVALID_ARGUMENT;
    *out = ccamr_value_nil();
    return ccamr_c_detail::guard(state, CCAMR_STATUS_RUNTIME_ERROR, [&]() -> ccamr_status {
        if (!state->engine.is_open()) return CCAMR_STATUS_CLOSED;
        state->borrows.clear();
        *out = ccamr_c_detail::make_c_value(state->engine.last_value(), state->borrows);
        return CCAMR_STATUS_OK;
    });
}

ccamr_status ccamr_detail_global_set(ccamr_state *state, const char *name, const ccamr_value *value) {
    if (state == NULL || name == NULL || value == NULL) return CCAMR_STATUS_INVALID_ARGUMENT;
    return ccamr_c_detail::guard(state, CCAMR_STATUS_RUNTIME_ERROR, [&]() -> ccamr_status {
        if (!state->engine.is_open()) return CCAMR_STATUS_CLOSED;
        ccamr::Value converted;
        if (!ccamr_c_detail::from_c_value(value, converted)) return CCAMR_STATUS_INVALID_ARGUMENT;
        ccamr::EmbedResult result = state->engine.set_global(std::string_view(name), std::move(converted));
        return result.ok() ? CCAMR_STATUS_OK : ccamr_c_detail::to_c_status(result.status);
    });
}

ccamr_status ccamr_detail_global_get(ccamr_state *state, const char *name, ccamr_value *out) {
    if (state == NULL || name == NULL || out == NULL) return CCAMR_STATUS_INVALID_ARGUMENT;
    *out = ccamr_value_nil();
    return ccamr_c_detail::guard(state, CCAMR_STATUS_RUNTIME_ERROR, [&]() -> ccamr_status {
        if (!state->engine.is_open()) return CCAMR_STATUS_CLOSED;
        state->borrows.clear();
        *out = ccamr_c_detail::make_c_value(state->engine.get_global(std::string_view(name)), state->borrows);
        return CCAMR_STATUS_OK;
    });
}

ccamr_status ccamr_detail_register_function(ccamr_state *state, const char *name,
                                            ccamr_c_function fn, void *userdata) {
    if (state == NULL || name == NULL || name[0] == '\0' || fn == NULL) return CCAMR_STATUS_INVALID_ARGUMENT;
    return ccamr_c_detail::guard(state, CCAMR_STATUS_RUNTIME_ERROR, [&]() -> ccamr_status {
        ccamr::State *inner = state->engine.state();
        if (inner == nullptr) return CCAMR_STATUS_CLOSED;
        if (state->functions.size() >= ccamr_c_detail::max_c_functions) return CCAMR_STATUS_LIMIT_EXCEEDED;
        if (ccamr_c_detail::self_of(*inner) == nullptr) {
            const std::int64_t address = static_cast<std::int64_t>(reinterpret_cast<std::uintptr_t>(state));
            if (!inner->register_value(ccamr_c_detail::self_key, ccamr::Value(address)))
                return CCAMR_STATUS_LIMIT_EXCEEDED;
        }
        const std::size_t slot = state->functions.size();
        const std::string_view registry_name(name);
        if (!inner->register_multi_function(registry_name, ccamr_c_detail::c_thunks[slot]))
            return CCAMR_STATUS_INVALID_ARGUMENT; /* name already registered */
        if (!inner->register_function(registry_name, ccamr_c_detail::c_single_thunks[slot])) {
            inner->libraries().remove_multi(registry_name);
            return CCAMR_STATUS_INVALID_ARGUMENT;
        }
        state->functions.push_back(ccamr_c_detail::CFunctionEntry{fn, userdata});
        return CCAMR_STATUS_OK;
    });
}

ccamr_status ccamr_detail_call(ccamr_state *state, const char *name, const ccamr_value *args,
                               size_t argc, ccamr_value *results, size_t capacity, size_t *count) {
    if (count != NULL) *count = 0;
    if (state == NULL || name == NULL) return CCAMR_STATUS_INVALID_ARGUMENT;
    if (args == NULL && argc != 0) return CCAMR_STATUS_INVALID_ARGUMENT;
    if (results == NULL && capacity != 0) return CCAMR_STATUS_INVALID_ARGUMENT;
    return ccamr_c_detail::guard(state, CCAMR_STATUS_RUNTIME_ERROR, [&]() -> ccamr_status {
        ccamr::State *inner = state->engine.state();
        if (inner == nullptr) return CCAMR_STATUS_CLOSED;
        ccamr::NativeMultiFn fn = nullptr;
        if (const ccamr::NativeMultiFn *found = inner->find_multi_function(std::string_view(name))) fn = *found;
        if (fn == nullptr) return CCAMR_STATUS_INVALID_ARGUMENT;
        std::vector<ccamr::Value> converted;
        converted.reserve(argc);
        for (size_t i = 0; i < argc; ++i) {
            ccamr::Value value;
            if (!ccamr_c_detail::from_c_value(&args[i], value)) return CCAMR_STATUS_INVALID_ARGUMENT;
            converted.push_back(std::move(value));
        }
        const ccamr_c_detail::MultiResult result =
            ccamr_c_detail::call_protected_multi(*state, fn, std::move(converted), ccamr::Span{});
        if (!result.ok) return ccamr_c_detail::to_c_status_kind(result.kind);
        state->borrows.clear();
        std::size_t written = 0;
        for (std::size_t i = 0; i < result.values.size() && written < capacity; ++i) {
            results[written++] = ccamr_c_detail::make_c_value(result.values[i], state->borrows);
        }
        if (count != NULL) *count = written;
        return CCAMR_STATUS_OK;
    });
}

ccamr_status ccamr_detail_call_values(ccamr_state *state, const char *name,
                                      const ccamr_value *args, size_t argc,
                                      ccamr_values **out_values) {
    if (out_values != NULL) *out_values = NULL;
    if (state == NULL || name == NULL || out_values == NULL) return CCAMR_STATUS_INVALID_ARGUMENT;
    if (args == NULL && argc != 0) return CCAMR_STATUS_INVALID_ARGUMENT;
    return ccamr_c_detail::guard(state, CCAMR_STATUS_RUNTIME_ERROR, [&]() -> ccamr_status {
        ccamr::State *inner = state->engine.state();
        if (inner == nullptr) return CCAMR_STATUS_CLOSED;
        ccamr::NativeMultiFn fn = nullptr;
        if (const ccamr::NativeMultiFn *found = inner->find_multi_function(std::string_view(name))) fn = *found;
        if (fn == nullptr) return CCAMR_STATUS_INVALID_ARGUMENT;
        std::vector<ccamr::Value> converted;
        converted.reserve(argc);
        for (size_t i = 0; i < argc; ++i) {
            ccamr::Value value;
            if (!ccamr_c_detail::from_c_value(&args[i], value)) return CCAMR_STATUS_INVALID_ARGUMENT;
            converted.push_back(std::move(value));
        }
        const ccamr_c_detail::MultiResult result =
            ccamr_c_detail::call_protected_multi(*state, fn, std::move(converted), ccamr::Span{});
        if (!result.ok) return ccamr_c_detail::to_c_status_kind(result.kind);
        ccamr_values *raw = state->acquire_values();
        if (raw == nullptr) return CCAMR_STATUS_LIMIT_EXCEEDED; /* list pool exhausted */
        raw->values.reserve(result.values.size());
        for (const ccamr::Value &value : result.values)
            raw->values.push_back(ccamr_c_detail::make_c_value(value, raw->borrows));
        *out_values = raw;
        return CCAMR_STATUS_OK;
    });
}

ccamr_status ccamr_detail_values_count(const ccamr_values *values, size_t *count) {
    if (count != NULL) *count = 0;
    if (values == NULL || count == NULL || values->released) return CCAMR_STATUS_INVALID_ARGUMENT;
    *count = values->values.size();
    return CCAMR_STATUS_OK;
}

ccamr_status ccamr_detail_values_get(const ccamr_values *values, size_t index,
                                     ccamr_value *out) {
    if (out != NULL) *out = ccamr_value_nil();
    if (values == NULL || out == NULL || values->released || index >= values->values.size())
        return CCAMR_STATUS_INVALID_ARGUMENT;
    *out = values->values[index];
    return CCAMR_STATUS_OK;
}

ccamr_status ccamr_detail_values_release(ccamr_values *values) {
    /* The header belongs to the state, so it stays a valid pointer: a second
     * release is reported as INVALID_ARGUMENT instead of a double free. */
    if (values == NULL) return CCAMR_STATUS_INVALID_ARGUMENT;
    if (values->released) return CCAMR_STATUS_INVALID_ARGUMENT;
    values->released = true;
    values->borrows.clear();
    std::vector<ccamr_value>().swap(values->values);
    return CCAMR_STATUS_OK;
}

ccamr_status ccamr_detail_newtable(ccamr_state *state, ccamr_value *out) {
    if (out != NULL) *out = ccamr_value_nil();
    if (state == NULL || out == NULL) return CCAMR_STATUS_INVALID_ARGUMENT;
    return ccamr_c_detail::guard(state, CCAMR_STATUS_RUNTIME_ERROR, [&]() -> ccamr_status {
        ccamr::State *inner = state->engine.state();
        if (inner == nullptr) return CCAMR_STATUS_CLOSED;
        ccamr::GcHeap *heap = inner->gc_heap();
        if (heap == nullptr) return CCAMR_STATUS_UNSUPPORTED; /* no active VM heap */
        *out = ccamr_c_detail::make_c_value(heap->make_table(), state->borrows);
        return CCAMR_STATUS_OK;
    });
}

ccamr_status ccamr_detail_gettable(ccamr_state *state, const ccamr_value *table,
                                   const ccamr_value *key, ccamr_value *out) {
    if (out != NULL) *out = ccamr_value_nil();
    if (state == NULL || table == NULL || key == NULL || out == NULL)
        return CCAMR_STATUS_INVALID_ARGUMENT;
    return ccamr_c_detail::guard(state, CCAMR_STATUS_RUNTIME_ERROR, [&]() -> ccamr_status {
        ccamr::Value table_value;
        ccamr::Value key_value;
        if (!ccamr_c_detail::from_c_value(table, table_value) ||
            !ccamr_c_detail::from_c_value(key, key_value))
            return CCAMR_STATUS_INVALID_ARGUMENT;
        ccamr::TableObject *object = ccamr::as_table_object(table_value);
        if (object == nullptr) return CCAMR_STATUS_INVALID_ARGUMENT;
        *out = ccamr_c_detail::make_c_value(object->table.raw_get(key_value), state->borrows);
        return CCAMR_STATUS_OK;
    });
}

ccamr_status ccamr_detail_settable(ccamr_state *state, const ccamr_value *table,
                                   const ccamr_value *key, const ccamr_value *value) {
    if (state == NULL || table == NULL || key == NULL || value == NULL)
        return CCAMR_STATUS_INVALID_ARGUMENT;
    return ccamr_c_detail::guard(state, CCAMR_STATUS_RUNTIME_ERROR, [&]() -> ccamr_status {
        ccamr::Value table_value;
        ccamr::Value key_value;
        ccamr::Value stored_value;
        if (!ccamr_c_detail::from_c_value(table, table_value) ||
            !ccamr_c_detail::from_c_value(key, key_value) ||
            !ccamr_c_detail::from_c_value(value, stored_value))
            return CCAMR_STATUS_INVALID_ARGUMENT;
        ccamr::TableObject *object = ccamr::as_table_object(table_value);
        if (object == nullptr) return CCAMR_STATUS_INVALID_ARGUMENT;
        object->table.raw_set(key_value, std::move(stored_value));
        return CCAMR_STATUS_OK;
    });
}

ccamr_status ccamr_detail_rawlen(ccamr_state *state, const ccamr_value *value, size_t *out) {
    if (out != NULL) *out = 0;
    if (state == NULL || value == NULL || out == NULL) return CCAMR_STATUS_INVALID_ARGUMENT;
    return ccamr_c_detail::guard(state, CCAMR_STATUS_RUNTIME_ERROR, [&]() -> ccamr_status {
        ccamr::Value converted;
        if (!ccamr_c_detail::from_c_value(value, converted)) return CCAMR_STATUS_INVALID_ARGUMENT;
        if (const std::string *text = converted.as_string()) {
            *out = text->size();
            return CCAMR_STATUS_OK;
        }
        ccamr::TableObject *object = ccamr::as_table_object(converted);
        if (object == nullptr) return CCAMR_STATUS_INVALID_ARGUMENT;
        *out = object->table.raw_len();
        return CCAMR_STATUS_OK;
    });
}

ccamr_status ccamr_detail_next(ccamr_state *state, const ccamr_value *table,
                               const ccamr_value *key, ccamr_value *out_key,
                               ccamr_value *out_value, int *done) {
    if (out_key != NULL) *out_key = ccamr_value_nil();
    if (out_value != NULL) *out_value = ccamr_value_nil();
    if (done != NULL) *done = 0;
    if (state == NULL || table == NULL || out_key == NULL || out_value == NULL || done == NULL)
        return CCAMR_STATUS_INVALID_ARGUMENT;
    return ccamr_c_detail::guard(state, CCAMR_STATUS_RUNTIME_ERROR, [&]() -> ccamr_status {
        ccamr::Value table_value;
        if (!ccamr_c_detail::from_c_value(table, table_value)) return CCAMR_STATUS_INVALID_ARGUMENT;
        ccamr::TableObject *object = ccamr::as_table_object(table_value);
        if (object == nullptr) return CCAMR_STATUS_INVALID_ARGUMENT;
        const std::vector<ccamr::Value> keys = object->table.keys();
        std::size_t index = 0;
        if (key != NULL && key->tag != CCAMR_TAG_NIL) {
            ccamr::Value key_value;
            if (!ccamr_c_detail::from_c_value(key, key_value)) return CCAMR_STATUS_INVALID_ARGUMENT;
            bool found = false;
            for (std::size_t i = 0; i < keys.size(); ++i) {
                if (!ccamr::raw_equal(keys[i], key_value)) continue;
                index = i + 1;
                found = true;
                break;
            }
            if (!found) return CCAMR_STATUS_INVALID_ARGUMENT; /* Lua: invalid key to 'next' */
        }
        for (; index < keys.size(); ++index) {
            const ccamr::Value value = object->table.raw_get(keys[index]);
            if (value.is_nil()) continue;
            *out_key = ccamr_c_detail::make_c_value(keys[index], state->borrows);
            *out_value = ccamr_c_detail::make_c_value(value, state->borrows);
            return CCAMR_STATUS_OK;
        }
        *done = 1;
        return CCAMR_STATUS_OK;
    });
}

} /* extern "C" */
#endif /* CCAMR_C_IMPLEMENTATION */
