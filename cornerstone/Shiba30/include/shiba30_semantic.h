#ifndef SHIBA30_SEMANTIC_H
#define SHIBA30_SEMANTIC_H
#include "shiba30.h"
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* A provider or rule is called synchronously on the immutable prepared AST.
 * It may publish facts and diagnostics, but may not mutate the AST. Return
 * CHECKED if finished, INVALID for an error, INCOMPLETE for unknown.
 * Success does not establish conformance beyond the provider's rules. */
typedef enum {
    SH_SEMANTIC_NOT_RUN = 0, SH_SEMANTIC_CHECKED = 1,
    SH_SEMANTIC_INVALID = 2, SH_SEMANTIC_INCOMPLETE = 3,
    SH_SEMANTIC_STALE = 4
} sh_semantic_state;
typedef sh_semantic_state (*sh_semantic_provider)(sh_context *, void *);

typedef struct {
    const char *spelling;
    unsigned pointers;
    int is_unsigned, read_only, has_extent;
    size_t extent;
} sh_semantic_type;

/* Target-independent frontend configuration; no backend is selected.
 * The built-in profile uses the host's widths, unless explicitly set.
 * Widths are in bits; supported integer widths must be nonzero and ordered.
 * A custom provider may use its own ABI policy instead. */
typedef struct {
    unsigned char_bits, short_bits, int_bits, long_bits, long_long_bits, pointer_bits;
    int char_is_signed;
} sh_semantic_target;

int sh_semantic_set_target(sh_context *, const sh_semantic_target *);
int sh_semantic_get_target(const sh_context *, sh_semantic_target *);
/* Optional ABI alignment values in target C bytes. Zero means unknown. A
 * fresh host context starts with its actual host ABI values. Setting a
 * target width profile clears the alignment policy; use this call afterwards
 * to supply that target's alignments explicitly. Existing ABI is unchanged. */
typedef struct {
    size_t bool_alignment, short_alignment, int_alignment, long_alignment,
           long_long_alignment, data_pointer_alignment, function_pointer_alignment,
           float_alignment, double_alignment, long_double_alignment;
} sh_semantic_alignments;
int sh_semantic_set_alignments(sh_context *, const sh_semantic_alignments *);
int sh_semantic_get_alignments(const sh_context *, sh_semantic_alignments *);

/* Register named model and select it; "c23" is built in and reserved.
 * Registration and selection are context configuration; user pointers are
 * borrowed for as long as registered. A selected model enables analysis. */
int sh_semantic_register(sh_context *, const char *, sh_semantic_provider, void *);
int sh_semantic_select(sh_context *, const char *);
const char *sh_semantic_selected(const sh_context *);
int sh_semantic_add_rule(sh_context *, const char *, sh_semantic_provider, void *);
int sh_semantic_remove_rule(sh_context *, const char *);
/* The shipped C23 model is itself a composition of four services. Override
 * any one while retaining the others; NULL restores the built-in service.
 * A replacement is responsible for facts its downstream services consume.
 * Custom whole-model providers may implement their own stage architecture. */
typedef enum {
    SH_SEMANTIC_BIND_TYPES, SH_SEMANTIC_CONTROL,
    SH_SEMANTIC_CONSTANTS, SH_SEMANTIC_FLOW
} sh_semantic_stage;
int sh_semantic_set_stage(sh_context *, sh_semantic_stage, sh_semantic_provider, void *);

int sh_semantic_analyze(sh_context *);
sh_semantic_state sh_semantic_status(const sh_context *);
uint64_t sh_semantic_revision(const sh_context *);
int sh_semantic_type_at(const sh_context *, sh_id, sh_semantic_type *);
sh_id sh_semantic_declaration(const sh_context *, sh_id);
size_t sh_semantic_visible_count(const sh_context *, sh_id);
const char *sh_semantic_visible_at(const sh_context *, sh_id, size_t);
/* Fact publishers are usable only during a provider/rule callback.
 * All supplied strings are copied. Query results are borrowed until next
 * mutation, analysis, translation or destruction. */
int sh_semantic_publish_type(sh_context *, sh_id, const sh_semantic_type *);
int sh_semantic_publish_declaration(sh_context *, sh_id, sh_id);
int sh_semantic_publish_visible(sh_context *, sh_id, const char *);
int sh_semantic_emit(sh_context *, sh_id, const char *code, const char *message, int warning);

#ifdef __cplusplus
}
#endif
#endif
