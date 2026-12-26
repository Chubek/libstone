#ifndef SHIBA30_DIAG_H
#define SHIBA30_DIAG_H
#include "shiba30.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef enum { SH_DIAG_INFO, SH_DIAG_NOTE, SH_DIAG_WARNING, SH_DIAG_ERROR, SH_DIAG_FATAL } sh_diag_severity;
typedef struct {
    const char *code, *message;
    sh_diag_severity severity;
    /* Original physical source bytes, NOT preprocessed source offsets.
       If has_span is zero, file is NULL and begin/end/line/column are zero. */
    int has_span;
    const char *file;
    size_t begin, end, line, byte_column;
    const char *logical_file; /* NULL if unavailable; independent of physical span */
    size_t logical_line;
} sh_diag_record;
typedef struct {
    const char *code, *title, *category, *documentation;
    sh_diag_severity severity;
} sh_diag_descriptor;
typedef void (*sh_diag_consumer)(void *user, const sh_diag_record *record);
typedef enum { SH_DIAG_TEXT, SH_DIAG_JSON } sh_diag_format;

/* Reports survive failed translations, and are replaced at the next run.
   Borrowed strings remain valid until reports are modified or cleared. */
size_t sh_diag_count(const sh_context *);
int sh_diag_at(const sh_context *, size_t index, sh_diag_record *);
int sh_diag_has_errors(const sh_context *);
/* Renders a single diagnostic through LibDiag to a borrowed writer. */
int sh_diag_render(const sh_context *, size_t index, sh_diag_format, sh_write, void *);
/* Descriptor strings are copied; duplicate codes are rejected. Catalog and
   consumer configuration persist for subsequent translations. */
int sh_diag_register(sh_context *, const sh_diag_descriptor *);
size_t sh_diag_catalog_count(const sh_context *);
int sh_diag_catalog_at(const sh_context *, size_t index, sh_diag_descriptor *);
int sh_diag_catalog_find(const sh_context *, const char *code, sh_diag_descriptor *);
int sh_diag_set_consumer(sh_context *, sh_diag_consumer, void *user);
/* Emit a registered descriptor with its default severity. NULL/empty message
   selects catalog title. No source span is invented; any supplied original
   byte span must be valid. This is diagnostic-only; the current compiler run
   still owns its stage result. Recursive emission from a consumer is rejected. */
int sh_diag_report(sh_context *, const char *code, const char *message,
                   int has_span, size_t begin, size_t end,
                   const char *logical_file, size_t logical_line);
/* Structured details: every span refers to the current ORIGINAL source.
   Alternatives in a suggestion are mutually exclusive. Each fix is an atomic
   edit set; invalid/conflicting/no-op edits reject the entire report. Nothing
   writes source or disk. Replacement bytes are copied, not borrowed. */
typedef struct { const char *message; int has_span; size_t begin, end; } sh_diag_info;
typedef struct { const char *message; size_t begin, end; } sh_diag_label;
typedef struct { size_t begin, end; const char *replacement; size_t replacement_size; } sh_diag_edit;
typedef enum { SH_DIAG_UNSPECIFIED, SH_DIAG_MAYBE_INCORRECT, SH_DIAG_PLACEHOLDERS, SH_DIAG_MACHINE_APPLICABLE } sh_diag_applicability;
typedef struct {
    const char *explanation;
    const sh_diag_edit *edits; size_t edit_count;
    sh_diag_applicability applicability;
} sh_diag_fix;
typedef struct {
    const char *explanation;
    const sh_diag_fix *alternatives; size_t alternative_count;
} sh_diag_suggestion;
typedef struct {
    const sh_diag_info *information; size_t information_count;
    const sh_diag_label *labels; size_t label_count;
    const sh_diag_fix *fixes; size_t fix_count;
    const sh_diag_suggestion *suggestions; size_t suggestion_count;
} sh_diag_details;
int sh_diag_report_details(sh_context *, const char *code, const char *message,
    int has_span, size_t begin, size_t end, const char *logical_file, size_t logical_line,
    const sh_diag_details *);
/* Locale templates are copied, indexed by registered diagnostic code and
   locale. Exact locale falls back to "en", then descriptor title. Placeholders
   are zero-based {0}, {1}, etc.; {{ and }} escape braces. Invalid templates or
   missing arguments fail without a report. A NULL locale selects "en". */
int sh_diag_message(sh_context *, const char *locale, const char *code, const char *template_text);
int sh_diag_set_locale(sh_context *, const char *locale);
int sh_diag_report_message(sh_context *, const char *code, const char *const *arguments, size_t count,
                           int has_span, size_t begin, size_t end, const char *logical_file, size_t logical_line);
typedef struct {
    sh_diag_severity minimum;
    int warnings_as_errors, deduplicate;
    size_t maximum_reports;
} sh_diag_policy;
/* Suppressing or limiting an original error or a warning promoted to an error
   never makes it successful. */
int sh_diag_set_policy(sh_context *, const sh_diag_policy *);
int sh_diag_get_policy(const sh_context *, sh_diag_policy *);
#ifdef __cplusplus
}
#endif
#endif
