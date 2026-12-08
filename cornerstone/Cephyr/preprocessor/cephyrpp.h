/*
 * cephyrpp.h — CephyrPP C Preprocessor Public API
 * =========================================
 *
 * CephyrPP provides an embeddable preprocessor and native and Lua plugins
 * for custom directives, pragmas and includes. The Cephyr driver retains
 * ucpp compatibility for C11 constructs that CephyrPP does not yet cover.
 *
 * Hide-set design:
 *   Each macro carries a `nest` counter.  When a macro is being expanded,
 *   its nest is incremented.  If a recursive reference is encountered
 *   (nest > reject_nested), the identifier is left as a plain token.
 *   This is the standard ISO C approach to preventing infinite recursion.
 */

#ifndef CEPHYRPP_H
#define CEPHYRPP_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ── result codes ─────────────────────────────────────────────────── */

typedef enum {
    CEPHYRPP_OK = 0,
    CEPHYRPP_ERR_FILE_OPEN,
    CEPHYRPP_ERR_SYNTAX,
    CEPHYRPP_ERR_MEMORY,
    CEPHYRPP_ERR_NEST_LIMIT,
    CEPHYRPP_ERR_INTERNAL,
    CEPHYRPP_ERR_IO,
} cephyrpp_error_t;

/* ── language standard ─────────────────────────────────────────────── */

typedef enum {
    CEPHYRPP_LANG_C89,
    CEPHYRPP_LANG_C99,
    CEPHYRPP_LANG_C11,
    CEPHYRPP_LANG_C17,
    CEPHYRPP_LANG_C23,
    CEPHYRPP_LANG_GNUC,
} cephyrpp_lang_t;

/* ── options ───────────────────────────────────────────────────────── */

typedef struct {
    int define;
    const char *text;
} cephyrpp_macro_option_t;

typedef struct {
    cephyrpp_lang_t   lang;
    const char   **include_paths;
    size_t         include_count;
    const char   **defines;
    size_t         define_count;
    const char   **undefines;
    size_t         undefine_count;
    int            discard_comments;
    int            emit_line_directives;
    int            handle_trigraphs;
    int            warn_standard;
    int            werror;
    const char    *plugin_dir;          /* directory of native and Lua plugins */
    const cephyrpp_macro_option_t *macros; /* ordered, applied after defines/undefines */
    size_t         macro_count;
    int            freestanding;
} cephyrpp_options_t;

/* ── result ────────────────────────────────────────────────────────── */

typedef struct {
    cephyrpp_error_t  error;
    char          *error_message;
    long           error_line;
    int            warning_count;
    int            error_count;
} cephyrpp_result_t;

/* ── API ───────────────────────────────────────────────────────────── */

int cephyrpp_preprocess(const char *input_path,
                     const char *output_path,
                     const cephyrpp_options_t *options,
                     cephyrpp_result_t *result);

int cephyrpp_preprocess_string(const char *source,
                            const char *source_name,
                            FILE *output,
                            const cephyrpp_options_t *options,
                            cephyrpp_result_t *result);

int cephyrpp_preprocess_stream(FILE *input, const char *source_name, FILE *output,
                              const cephyrpp_options_t *options, cephyrpp_result_t *result);

void cephyrpp_result_free(cephyrpp_result_t *result);

const char *cephyrpp_error_string(cephyrpp_error_t e);

cephyrpp_options_t cephyrpp_options_default(cephyrpp_lang_t lang);

#ifdef __cplusplus
}
#endif

#endif /* CEPHYRPP_H */
