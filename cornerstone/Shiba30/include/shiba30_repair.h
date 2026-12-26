#ifndef SHIBA30_REPAIR_H
#define SHIBA30_REPAIR_H
#include "shiba30.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SH_REPAIR_VALIDATED, SH_REPAIR_INCONCLUSIVE, SH_REPAIR_UNVERIFIED, SH_REPAIR_REJECTED
} sh_repair_state;
typedef enum { SH_REPAIR_PASS, SH_REPAIR_FAIL, SH_REPAIR_UNKNOWN } sh_repair_verdict;
typedef enum {
    SH_REPAIR_UNSPECIFIED, SH_REPAIR_MAYBE_INCORRECT, SH_REPAIR_PLACEHOLDERS, SH_REPAIR_MACHINE_APPLICABLE
} sh_repair_applicability;
typedef struct {
    const char *file, *code, *message, *source;
    size_t size, begin, end;
    uint64_t revision;
    int has_span;
} sh_repair_request;
typedef struct {
    size_t begin, end;
    const char *replacement;
    size_t replacement_size;
} sh_repair_edit;
typedef struct {
    const char *id, *explanation;
    const sh_repair_edit *edits;
    size_t count, cost;
    sh_repair_applicability applicability;
} sh_repair_proposal;
typedef int (*sh_repair_emit)(void *, const sh_repair_proposal *);
typedef int (*sh_repair_provider)(void *, const sh_repair_request *, size_t remaining,
                                  sh_repair_emit, void *emitter);
typedef sh_repair_verdict (*sh_repair_validator)(void *, const sh_repair_request *,
                                                const char *preview, size_t preview_size);
typedef struct {
    const char *id, *provider, *explanation;
    sh_repair_state state;
    sh_repair_applicability applicability;
    size_t cost, edit_count, validation_count;
} sh_repair_view;
typedef struct {
    const char *name, *explanation;
    sh_repair_verdict verdict;
} sh_repair_evidence;
typedef struct {
    size_t max_candidates, max_validation_calls;
} sh_repair_limits;
typedef struct {
    size_t candidates, validation_calls, provider_issues;
    int candidate_limit_reached, validation_limit_reached;
} sh_repair_summary;

/* Trusted callbacks. Registration copies names; user pointers remain borrowed.
 * Callbacks receive immutable request and preview buffers, no live context.
 * Proposal arrays/replacements are copied during emit. Return 1 on success. */
int sh_repair_add_provider(sh_context *, const char *, sh_repair_provider, void *);
int sh_repair_add_validator(sh_context *, const char *, sh_repair_validator, void *);
/* Diagnostic index refers to the current structured diagnostic snapshot.
 * A NULL limits pointer selects bounded defaults; zero fields mean zero.
 * Generation never changes input bytes, AST, files, or diagnostic history. */
int sh_repair_generate(sh_context *, size_t diagnostic_index, const sh_repair_limits *, sh_repair_summary *);
size_t sh_repair_count(const sh_context *);
int sh_repair_get(const sh_context *, size_t, sh_repair_view *);
int sh_repair_edit_at(const sh_context *, size_t, size_t, sh_repair_edit *);
int sh_repair_evidence_at(const sh_context *, size_t, size_t, sh_repair_evidence *);
int sh_repair_issue_at(const sh_context *, size_t, const char **provider, const char **message);
/* Explicit preview of the guarded edit transaction, even if unvalidated.
 * Caller chooses whether to use the result. Never commits changes.
 * Views are borrowed until re-generation, clearing or a new translation. */
const char *sh_repair_preview(sh_context *, size_t, size_t *);
void sh_repair_clear_results(sh_context *);
#ifdef __cplusplus
}
#endif
#endif
