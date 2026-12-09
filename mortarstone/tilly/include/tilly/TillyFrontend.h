/*
 * TillyFrontend.h - source bytes to an immutable form forest.
 *
 * The frontend is intentionally tiny.  It recognizes exactly one syntactic
 * construct, `Ns:Op(args){payload}` / `Ns:Op(args){children}`, plus the
 * file declaration form.  Meaning is entirely the directive registry's job.
 *
 * A parsed forest is owned by the frontend and remains valid until the next
 * parse or until the frontend is destroyed.  Every string accessor returns a
 * borrowed slice into that arena.
 */
#ifndef TILLY_FRONTEND_H
#define TILLY_FRONTEND_H

#include "TillyCore.h"
#include "TillyDiagnostics.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct tilly_form tilly_form_t;
typedef struct tilly_forms tilly_forms_t;

typedef enum tilly_declaration_kind {
    TILLY_DECLARATION_NONE = 0,
    TILLY_DECLARATION_PROGRAM = 1,
    TILLY_DECLARATION_MODULE = 2,
    TILLY_DECLARATION_INTERFACE = 3
} tilly_declaration_kind_t;

typedef struct tilly_declaration {
    size_t struct_size;
    tilly_declaration_kind_t kind;
    tilly_string_t alias;      /* "as Intf" alias, empty when absent */
    tilly_string_t name;       /* qualified or raw declared name */
    tilly_string_t arguments;  /* declaration argument text */
    const tilly_form_t *form;  /* the declaration form itself */
} tilly_declaration_t;

typedef struct tilly_frontend tilly_frontend_t;

tilly_frontend_t *tilly_frontend_create(tilly_diagnostics_t *diagnostics);
void tilly_frontend_destroy(tilly_frontend_t *frontend);

/* Parses UTF-8 source.  Embedded NUL bytes are rejected.  On success
 * `*forms` receives a borrowed forest.  On failure the diagnostics object
 * holds a syntax record and `*forms` is NULL. */
tilly_status_t tilly_frontend_parse(tilly_frontend_t *frontend,
                                    tilly_string_t source, const char *source_name,
                                    const tilly_forms_t **forms);
tilly_status_t tilly_frontend_parse_file(tilly_frontend_t *frontend,
                                         const char *path,
                                         const tilly_forms_t **forms);

/* The source text of the most recent successful parse. */
tilly_string_t tilly_frontend_source(const tilly_frontend_t *frontend);
/* Byte offset of the most recent syntax error, or source size when none. */
size_t tilly_frontend_error_offset(const tilly_frontend_t *frontend);

size_t tilly_forms_count(const tilly_forms_t *forms);
const tilly_form_t *tilly_forms_at(const tilly_forms_t *forms, size_t index);

tilly_string_t tilly_form_head(const tilly_form_t *form);
tilly_string_t tilly_form_arguments(const tilly_form_t *form);
tilly_string_t tilly_form_payload(const tilly_form_t *form);
size_t tilly_form_offset(const tilly_form_t *form);
size_t tilly_form_child_count(const tilly_form_t *form);
const tilly_form_t *tilly_form_child(const tilly_form_t *form, size_t index);
const tilly_forms_t *tilly_form_children(const tilly_form_t *form);

/* Splits "Ns:Op" into borrowed slices.  A head without ':' yields an empty
 * namespace and the whole head as the name. */
tilly_status_t tilly_form_split_head(tilly_form_t const *form,
                                     tilly_string_t *name_space,
                                     tilly_string_t *name);

/* Inspects the first form as a file declaration.  `G:Declare(Program, ...)`,
 * `G:Declare(Module)`, and `G:Declare(Interface as Intf)` are the accepted
 * shapes.  Returns TILLY_NOT_FOUND when the first form is not G:Declare. */
tilly_status_t tilly_frontend_declaration(const tilly_forms_t *forms,
                                          tilly_declaration_t *out,
                                          tilly_diagnostics_t *diagnostics);

/* Validates that every top-level form after the declaration has a head of the
 * form "Ns:Op" and that children are well formed.  The frontend already
 * enforces the syntax; this helper additionally reports a stable diagnostic
 * for a missing/duplicate declaration. */
tilly_status_t tilly_frontend_check_declaration(const tilly_forms_t *forms,
                                                tilly_diagnostics_t *diagnostics);

/* Render a form forest back to canonical Tilly source.  Owned by caller. */
tilly_status_t tilly_frontend_render(const tilly_forms_t *forms,
                                     tilly_owned_string_t *out);

#ifdef __cplusplus
}
#endif

#endif /* TILLY_FRONTEND_H */
