/*
 * TillyEnviron.h - named scopes for Tilly library calls.
 *
 * Every Tilly procedure executes against a frame.  A frame is an environment
 * with an optional parent; lookup walks the parent chain.  Values are owned
 * by the environment and cloned on read/define, so a caller can release its
 * own copy immediately.
 *
 * The environment is the only mutable state the SDK mandates.  Library
 * directives may keep additional state behind tilly_value_host() values.
 */
#ifndef TILLY_ENVIRON_H
#define TILLY_ENVIRON_H

#include "TillyCore.h"
#include "TillyDiagnostics.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct tilly_environ tilly_environ_t;

/* Binding properties.  READONLY rejects assignment but still permits
 * removal by scope teardown.  IMMUTABLE marks a value that may not be
 * replaced or removed.  LAZY marks a slot whose initializer has not yet run;
 * the library owns that protocol and the SDK never invokes it implicitly. */
typedef enum tilly_binding_flags {
    TILLY_BINDING_DEFAULT = 0,
    TILLY_BINDING_READONLY = 1 << 0,
    TILLY_BINDING_IMMUTABLE = 1 << 1,
    TILLY_BINDING_LAZY = 1 << 2,
    TILLY_BINDING_CELL = 1 << 3,
    TILLY_BINDING_BORROWED = 1 << 4
} tilly_binding_flags_t;

typedef struct tilly_binding_info {
    size_t struct_size;
    tilly_string_t name;
    uint32_t flags;
    const char *type_name; /* optional declared type, may be NULL */
} tilly_binding_info_t;

tilly_environ_t *tilly_environ_create(tilly_diagnostics_t *diagnostics);
/* Creates a child scope.  The parent is borrowed and must outlive the child. */
tilly_environ_t *tilly_environ_child(tilly_environ_t *parent,
                                     tilly_diagnostics_t *diagnostics);
void tilly_environ_destroy(tilly_environ_t *environ);

tilly_environ_t *tilly_environ_parent(const tilly_environ_t *environ);
size_t tilly_environ_depth(const tilly_environ_t *environ);
size_t tilly_environ_size(const tilly_environ_t *environ);

/* Defines a binding in this scope.  A duplicate name in the same scope is
 * rejected.  `value` is cloned. */
tilly_status_t tilly_environ_define(tilly_environ_t *environ, tilly_string_t name,
                                    const tilly_value_t *value, uint32_t flags,
                                    const char *type_name);
/* Assigns an existing binding, searching the parent chain.  Respects
 * READONLY/IMMUTABLE. */
tilly_status_t tilly_environ_assign(tilly_environ_t *environ, tilly_string_t name,
                                    const tilly_value_t *value);
/* Looks up the nearest binding, copying its value into `out`.  `out` must be
 * zeroed or already destroyed. */
tilly_status_t tilly_environ_lookup(const tilly_environ_t *environ,
                                    tilly_string_t name, tilly_value_t *out);
/* Looks up a binding without copying its value.  The returned pointer is
 * borrowed and invalidated by define/assign/remove and destruction. */
const tilly_value_t *tilly_environ_peek(const tilly_environ_t *environ,
                                        tilly_string_t name);
int tilly_environ_contains(const tilly_environ_t *environ, tilly_string_t name);
tilly_status_t tilly_environ_remove(tilly_environ_t *environ, tilly_string_t name);
tilly_status_t tilly_environ_info(const tilly_environ_t *environ,
                                  tilly_string_t name, tilly_binding_info_t *info);

/* Snapshot iteration in insertion order.  The name and value are borrowed
 * until the next mutation.  Returns 0 when `index` is out of range. */
int tilly_environ_entry(const tilly_environ_t *environ, size_t index,
                        tilly_string_t *name, const tilly_value_t **value,
                        uint32_t *flags);

/* A frame is a stack of environments used by one procedure invocation. */
typedef struct tilly_frame tilly_frame_t;
tilly_frame_t *tilly_frame_create(tilly_environ_t *globals,
                                  tilly_diagnostics_t *diagnostics);
void tilly_frame_destroy(tilly_frame_t *frame);
tilly_environ_t *tilly_frame_locals(tilly_frame_t *frame);
tilly_status_t tilly_frame_push(tilly_frame_t *frame);
tilly_status_t tilly_frame_pop(tilly_frame_t *frame);
size_t tilly_frame_depth(const tilly_frame_t *frame);

#ifdef __cplusplus
}
#endif

#endif /* TILLY_ENVIRON_H */
