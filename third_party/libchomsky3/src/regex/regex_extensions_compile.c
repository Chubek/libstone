#include "chomsky3/regex_extensions.h"

chomsky3_error_t chomsky3_regex_extensions_define_builder(
    chomsky3_regex_extensions_t *extensions, const char *name,
    const chomsky3_regex_builder_t *builder
) {
    chomsky3_error_t error;
    const char *fragment = chomsky3_regex_builder_pattern(builder, &error);
    return fragment ? chomsky3_regex_extensions_define(extensions, name, fragment) : error;
}

chomsky3_pattern_t *chomsky3_regex_extensions_compile(
    const chomsky3_regex_extensions_t *extensions, chomsky3_context_t *ctx,
    const char *pattern, chomsky3_target_t target, chomsky3_flags_t flags,
    chomsky3_error_t *error
) {
    char *expanded = chomsky3_regex_extensions_expand(extensions, pattern, error);
    if (!expanded) {
        return NULL;
    }
    chomsky3_pattern_t *result = chomsky3_compile(ctx, expanded, target, flags, error);
    chomsky3_regex_extensions_free_pattern(expanded);
    return result;
}
