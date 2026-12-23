/**
 * Reusable named fragments of Chomsky3's extended regular expression syntax.
 */
#ifndef CHOMSKY3_REGEX_EXTENSIONS_H
#define CHOMSKY3_REGEX_EXTENSIONS_H

#include "chomsky3/regex_builder.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct chomsky3_regex_extensions chomsky3_regex_extensions_t;

/** Create an empty, caller-owned registry. Returns NULL on allocation failure. */
CHOMSKY3_API chomsky3_regex_extensions_t *chomsky3_regex_extensions_new(void);

/** Free a registry. Accepts NULL. Callers must synchronize access with edits/free. */
CHOMSKY3_API void chomsky3_regex_extensions_free(chomsky3_regex_extensions_t *extensions);

/**
 * Register a nonempty ERE fragment under a case-sensitive ASCII identifier
 * ([A-Za-z_][A-Za-z0-9_]*). Copies both NUL-terminated strings. References
 * may point to later registrations. Regex syntax is checked when used.
 *
 * Returns INVALID_ARGUMENT for invalid inputs or REGEX_DUPLICATE_DEFINITION
 * for a previously registered name. On error the registry is unchanged.
 */
CHOMSKY3_API chomsky3_error_t chomsky3_regex_extensions_define(
    chomsky3_regex_extensions_t *extensions, const char *name, const char *fragment);

/** Register a snapshot of a complete, nonempty regex builder's ERE. */
CHOMSKY3_API chomsky3_error_t chomsky3_regex_extensions_define_builder(
    chomsky3_regex_extensions_t *extensions, const char *name,
    const chomsky3_regex_builder_t *builder);

/**
 * Expand {name} outside escapes and bracket classes. Each occurrence becomes
 * a noncapturing group around the expanded fragment. A fragment's explicit
 * captures and numeric backreferences follow numbering in the expanded ERE.
 * Numeric quantifiers such as {2,4} are unchanged.
 *
 * On success returns independent NUL-terminated storage; free it with
 * chomsky3_regex_extensions_free_pattern. On failure returns NULL and, if
 * error is non-NULL, sets it to the error code. This checks expansion syntax,
 * undefined references, cycles and limits (64 levels; 8 KiB of output)
 * but does not parse the result as an ERE.
 */
CHOMSKY3_API char *chomsky3_regex_extensions_expand(
    const chomsky3_regex_extensions_t *extensions, const char *pattern,
    chomsky3_error_t *error);

/** Free an expanded pattern. Accepts NULL. */
CHOMSKY3_API void chomsky3_regex_extensions_free_pattern(char *pattern);

/**
 * Expand a pattern and pass it to chomsky3_compile. Context compile plugins
 * receive the expanded ERE. The result is independent of the registry; the
 * normal context and result ownership rules of chomsky3_compile apply.
 */
CHOMSKY3_API chomsky3_pattern_t *chomsky3_regex_extensions_compile(
    const chomsky3_regex_extensions_t *extensions, chomsky3_context_t *ctx,
    const char *pattern, chomsky3_target_t target, chomsky3_flags_t flags,
    chomsky3_error_t *error);

#ifdef __cplusplus
}
#endif

#endif /* CHOMSKY3_REGEX_EXTENSIONS_H */
