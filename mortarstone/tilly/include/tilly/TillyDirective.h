/*
 * TillyDirective.h - the language surface.
 *
 * Tilly has no expression grammar of its own: every form `Ns:Op{...}` is a
 * call to a directive exported by a library module.  A directive descriptor
 * is the complete contract for one callable name:
 *
 *   - which named arguments it accepts and what shape each has;
 *   - whether it takes a raw payload or nested child forms;
 *   - who implements it (a native handler or a host-library trampoline).
 *
 * The registry is a flat namespace keyed by (namespace, name).  The loader
 * owns namespace alias resolution; the registry never guesses.
 */
#ifndef TILLY_DIRECTIVE_H
#define TILLY_DIRECTIVE_H

#include "TillyCore.h"
#include "TillyDiagnostics.h"

#ifdef __cplusplus
extern "C" {
#endif

struct tilly_executor;
struct tilly_environ;
struct tilly_form;
typedef struct tilly_executor tilly_executor_t;
typedef struct tilly_environ tilly_environ_t;
typedef struct tilly_form tilly_form_t;

/* Argument value shapes.  ANY accepts whatever the decoder produced. */
typedef enum tilly_arg_kind {
    TILLY_ARG_ANY = 0,
    TILLY_ARG_STRING = 1,
    TILLY_ARG_NUMBER = 2,
    TILLY_ARG_BOOLEAN = 3,
    TILLY_ARG_IDENTIFIER = 4,
    TILLY_ARG_EXPRESSION = 5
} tilly_arg_kind_t;

typedef struct tilly_option_spec {
    tilly_string_t name;
    tilly_arg_kind_t kind;
    int required;
} tilly_option_spec_t;

typedef enum tilly_directive_flags {
    TILLY_DIRECTIVE_DEFAULT = 0,
    /* The call takes its payload as raw text; nested forms are not parsed. */
    TILLY_DIRECTIVE_RAW = 1 << 0,
    /* The call takes nested child forms; a raw payload is rejected. */
    TILLY_DIRECTIVE_BODY = 1 << 1,
    /* No statements follow this form in its enclosing body. */
    TILLY_DIRECTIVE_TERMINAL = 1 << 2,
    /* The call has no observable effect and may be reordered/folded. */
    TILLY_DIRECTIVE_PURE = 1 << 3,
    /* The call is part of the runtime, not of a user library. */
    TILLY_DIRECTIVE_INTERNAL = 1 << 4,
    /* The call produces a declaration rather than a statement value. */
    TILLY_DIRECTIVE_DECLARATION = 1 << 5,
    /* The call opens a site (HTTP listener, daemon) during run mode. */
    TILLY_DIRECTIVE_SITE = 1 << 6
} tilly_directive_flags_t;

/* A decoded named argument owned by the call. */
typedef struct tilly_arg {
    tilly_string_t name;
    tilly_arg_kind_t kind;
    tilly_value_t value;
} tilly_arg_t;

/* One directive invocation.  `form` is borrowed for the duration of the
 * call; `args` and `env` are owned by the executor. */
typedef struct tilly_call {
    size_t struct_size;
    const tilly_form_t *form;
    tilly_environ_t *env;
    const tilly_arg_t *args;
    size_t arg_count;
    size_t child_count;
    void *user;
} tilly_call_t;

typedef tilly_status_t (*tilly_directive_fn)(tilly_executor_t *executor,
                                             tilly_call_t *call,
                                             tilly_value_t *out);

typedef struct tilly_directive_desc {
    size_t struct_size;
    tilly_string_t name;      /* Op, e.g. "Define" */
    tilly_string_t name_space;/* Ns, e.g. "Proc" (empty = global) */
    uint32_t flags;
    const tilly_option_spec_t *options;
    size_t option_count;
    tilly_directive_fn invoke;
    void *user;
} tilly_directive_desc_t;

typedef struct tilly_directive tilly_directive_t;

tilly_directive_t *tilly_directive_registry_create(tilly_diagnostics_t *diagnostics);
void tilly_directive_registry_destroy(tilly_directive_t *registry);

/* Registers a descriptor.  The registry copies the name, namespace, and option
 * table; `invoke` and `user` are borrowed.  Duplicate (ns,name) pairs are
 * rejected. */
tilly_status_t tilly_directive_register(tilly_directive_t *registry,
                                        const tilly_directive_desc_t *descriptor);
tilly_status_t tilly_directive_unregister(tilly_directive_t *registry,
                                          tilly_string_t name_space,
                                          tilly_string_t name);
const tilly_directive_desc_t *tilly_directive_lookup(const tilly_directive_t *registry,
                                                     tilly_string_t name_space,
                                                     tilly_string_t name);
size_t tilly_directive_count(const tilly_directive_t *registry);
const tilly_directive_desc_t *tilly_directive_at(const tilly_directive_t *registry,
                                                 size_t index);

/* Decodes `text` ("a: 1, b: two") against a descriptor's option table.
 * `decoder` turns one trimmed token into a value; when NULL the SDK applies a
 * conservative default (quoted string, decimal integer/real, true/false,
 * otherwise an identifier string).  On success the call owns its arguments
 * and must be released with tilly_call_destroy(). */
typedef tilly_status_t (*tilly_arg_decoder_fn)(void *user, tilly_string_t token,
                                               tilly_value_t *out);
tilly_status_t tilly_directive_parse_args(const tilly_directive_desc_t *descriptor,
                                          tilly_string_t text,
                                          tilly_arg_decoder_fn decoder, void *user,
                                          tilly_diagnostics_t *diagnostics,
                                          tilly_call_t *out);
void tilly_call_destroy(tilly_call_t *call);
const tilly_arg_t *tilly_call_arg(const tilly_call_t *call, tilly_string_t name);
const tilly_value_t *tilly_call_value(const tilly_call_t *call, const char *name);
int tilly_call_has(const tilly_call_t *call, const char *name);

/* Splits an argument list at top-level commas, respecting (), [], {}, and
 * double quotes.  Writes at most `capacity` slices and returns the total
 * count.  A NULL `out` only measures. */
size_t tilly_directive_split_args(tilly_string_t text, tilly_string_t *out,
                                  size_t capacity, tilly_diagnostics_t *diagnostics);

/* Validates that a call satisfies the descriptor's option table.  The
 * executor invokes this before `invoke`; embedders calling handlers directly
 * should do the same. */
tilly_status_t tilly_directive_validate(const tilly_directive_desc_t *descriptor,
                                        const tilly_call_t *call,
                                        tilly_diagnostics_t *diagnostics);

#ifdef __cplusplus
}
#endif

#endif /* TILLY_DIRECTIVE_H */
