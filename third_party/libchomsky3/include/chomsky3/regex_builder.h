/**
 * libchomsky3 - Programmatic construction of byte-oriented regex patterns.
 */

#ifndef CHOMSKY3_REGEX_BUILDER_H
#define CHOMSKY3_REGEX_BUILDER_H

#include "chomsky3/chomsky3.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct chomsky3_regex_builder chomsky3_regex_builder_t;

typedef struct {
    uint8_t first;
    uint8_t last;
} chomsky3_regex_byte_range_t;

typedef enum {
    CHOMSKY3_REGEX_TOKEN_DOT,
    CHOMSKY3_REGEX_TOKEN_START,
    CHOMSKY3_REGEX_TOKEN_END,
    CHOMSKY3_REGEX_TOKEN_WORD_BOUNDARY,
    CHOMSKY3_REGEX_TOKEN_NON_WORD_BOUNDARY,
    CHOMSKY3_REGEX_TOKEN_DIGIT,
    CHOMSKY3_REGEX_TOKEN_NON_DIGIT,
    CHOMSKY3_REGEX_TOKEN_WORD,
    CHOMSKY3_REGEX_TOKEN_NON_WORD,
    CHOMSKY3_REGEX_TOKEN_SPACE,
    CHOMSKY3_REGEX_TOKEN_NON_SPACE,
} chomsky3_regex_token_t;

/**
 * Create an empty builder, or return NULL on allocation failure.
 * The caller owns the builder and may compile it repeatedly.
 *
 * Each editing operation returns CHOMSKY3_OK or an error. On error the
 * builder is unchanged, so the caller may correct the operation and retry.
 * Editing operations do not retain pointers to caller-supplied data.
 */
chomsky3_regex_builder_t *chomsky3_regex_builder_new(void);

/** Free the builder and its storage. Accepts NULL. */
void chomsky3_regex_builder_free(chomsky3_regex_builder_t *builder);

/**
 * Append a literal byte sequence, including any embedded NUL or regex
 * metacharacters. A later repeat applies to the whole sequence. Length zero
 * is a no-op; bytes may be NULL only if length is zero.
 */
chomsky3_error_t chomsky3_regex_builder_literal(
    chomsky3_regex_builder_t *builder, const char *bytes, size_t length);

/**
 * Append a character class containing the union of one or more inclusive byte
 * ranges, or its complement if negated is true. Use equal endpoints for a
 * single byte. Each first endpoint must be less than or equal to its last.
 */
chomsky3_error_t chomsky3_regex_builder_char_class(
    chomsky3_regex_builder_t *builder, const chomsky3_regex_byte_range_t *ranges,
    size_t count, bool negated);

/** Append a dot, anchor, boundary, or shorthand character class. */
chomsky3_error_t chomsky3_regex_builder_token(
    chomsky3_regex_builder_t *builder, chomsky3_regex_token_t token);

/** Begin a group. Capturing groups are numbered from 1 in opening order. */
chomsky3_error_t chomsky3_regex_builder_begin_group(
    chomsky3_regex_builder_t *builder, bool capturing);

/** Close the innermost open group. Groups cannot be empty. */
chomsky3_error_t chomsky3_regex_builder_end_group(chomsky3_regex_builder_t *builder);

/** Begin the next alternative in the current group or at the top level. */
chomsky3_error_t chomsky3_regex_builder_alternate(chomsky3_regex_builder_t *builder);

/** Append a backreference to a capturing group already opened in this builder. */
chomsky3_error_t chomsky3_regex_builder_backref(
    chomsky3_regex_builder_t *builder, uint32_t group_id);

/**
 * Quantify the preceding literal sequence, class, dot, group or backreference.
 * Use UINT32_MAX for an unbounded maximum, or set min == max for an exact
 * count. Pass greedy == false for lazy matching. To repeat an already
 * quantified item, enclose it in a group first.
 */
chomsky3_error_t chomsky3_regex_builder_repeat(
    chomsky3_regex_builder_t *builder, uint32_t min, uint32_t max, bool greedy);

/**
 * Get the generated NUL-terminated ERE, or NULL if the builder is invalid or
 * incomplete (open group or dangling alternative). The returned string is
 * borrowed until the next successful edit or until the builder is freed.
 * An empty builder returns "". If error is non-NULL, it receives the status.
 * Native parser/compiler limits are checked when the ERE is compiled.
 */
const char *chomsky3_regex_builder_pattern(
    const chomsky3_regex_builder_t *builder, chomsky3_error_t *error);

/**
 * Compile through chomsky3_compile. Context, target, flags and optional error
 * have the same meaning as in that API. The caller owns the result and must
 * free it with chomsky3_pattern_free. The result does not depend on the
 * builder's lifetime. Compilation does not modify the builder.
 */
chomsky3_pattern_t *chomsky3_regex_builder_compile(
    const chomsky3_regex_builder_t *builder, chomsky3_context_t *ctx,
    chomsky3_target_t target, chomsky3_flags_t flags, chomsky3_error_t *error);

#ifdef __cplusplus
}
#endif

#endif /* CHOMSKY3_REGEX_BUILDER_H */
