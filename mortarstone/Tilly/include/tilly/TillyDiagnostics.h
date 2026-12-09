/*
 * TillyDiagnostics.h - structured diagnostics for every SDK stage.
 *
 * A diagnostics object owns its messages and source name.  Stages append to
 * it; the embedder decides how to render them.  The SDK never writes to
 * stderr on its own.  The default sink stores records in the object so
 * tilly_diagnostics_count()/at() can be queried after a failed call.
 */
#ifndef TILLY_DIAGNOSTICS_H
#define TILLY_DIAGNOSTICS_H

#include <stdarg.h>

#include "TillyCore.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum tilly_severity {
    TILLY_SEVERITY_NOTE = 0,
    TILLY_SEVERITY_WARNING = 1,
    TILLY_SEVERITY_ERROR = 2,
    TILLY_SEVERITY_FATAL = 3
} tilly_severity_t;

const char *tilly_severity_name(tilly_severity_t severity);

/* One immutable diagnostic record.  All pointers are owned by the
 * diagnostics object and remain valid until it is destroyed or cleared. */
typedef struct tilly_diagnostic {
    size_t struct_size;
    tilly_severity_t severity;
    const char *code;    /* stable ASCII token, e.g. "tilly.frontend.syntax" */
    const char *message; /* human readable, UTF-8 */
    const char *source;  /* optional source name, may be NULL */
    tilly_span_t span;
} tilly_diagnostic_t;

/* A sink is called synchronously while the reporting stage holds the
 * diagnostics object.  It must not reenter the diagnostics object. */
typedef void (*tilly_diag_sink_fn)(void *user, const tilly_diagnostic_t *diagnostic);

typedef struct tilly_diag_sink {
    size_t struct_size;
    tilly_diag_sink_fn emit;
    void *user;
} tilly_diag_sink_t;

typedef struct tilly_diagnostics tilly_diagnostics_t;

tilly_diagnostics_t *tilly_diagnostics_create(void);
void tilly_diagnostics_destroy(tilly_diagnostics_t *diagnostics);

/* Installs a sink.  Passing NULL restores the default in-memory collector. */
tilly_status_t tilly_diagnostics_set_sink(tilly_diagnostics_t *diagnostics,
                                          const tilly_diag_sink_t *sink);
/* Sets the default source name copied into diagnostics that omit one.
 * Passing NULL clears it. */
tilly_status_t tilly_diagnostics_set_source(tilly_diagnostics_t *diagnostics,
                                            const char *source);

size_t tilly_diagnostics_report(tilly_diagnostics_t *diagnostics,
                                tilly_severity_t severity, const char *code,
                                tilly_span_t span, const char *format, ...);
size_t tilly_diagnostics_vreport(tilly_diagnostics_t *diagnostics,
                                 tilly_severity_t severity, const char *code,
                                 tilly_span_t span, const char *format, va_list args);

/* Convenience wrappers.  They return 1 on success and 0 when the record could
 * not be stored (allocation failure or a NULL diagnostics object). */
int tilly_diagnostics_error(tilly_diagnostics_t *diagnostics, const char *code,
                            tilly_span_t span, const char *format, ...);
int tilly_diagnostics_warning(tilly_diagnostics_t *diagnostics, const char *code,
                              tilly_span_t span, const char *format, ...);
int tilly_diagnostics_note(tilly_diagnostics_t *diagnostics, const char *code,
                           tilly_span_t span, const char *format, ...);

/* True when at least one ERROR or FATAL record exists. */
int tilly_diagnostics_failed(const tilly_diagnostics_t *diagnostics);
size_t tilly_diagnostics_count(const tilly_diagnostics_t *diagnostics,
                               tilly_severity_t minimum);
const tilly_diagnostic_t *tilly_diagnostics_at(const tilly_diagnostics_t *diagnostics,
                                               size_t index);
void tilly_diagnostics_clear(tilly_diagnostics_t *diagnostics);

/* Renders every stored diagnostic as "source:line:column: severity[code]: msg".
 * The returned string is owned by the caller. */
tilly_status_t tilly_diagnostics_render(const tilly_diagnostics_t *diagnostics,
                                        tilly_owned_string_t *out);

#ifdef __cplusplus
}
#endif

#endif /* TILLY_DIAGNOSTICS_H */
