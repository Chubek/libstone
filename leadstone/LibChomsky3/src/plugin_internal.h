#ifndef CHOMSKY3_PLUGIN_INTERNAL_H
#define CHOMSKY3_PLUGIN_INTERNAL_H

#include "chomsky3/plugin.h"

struct chomsky3_plugin_entry;

/* The public context remains opaque to embedders. */
struct chomsky3_context {
    size_t max_steps;
    size_t max_backtrack;
    size_t max_stack_depth;
    int jit_disabled;
    struct chomsky3_plugin_entry *plugins;
    bool plugin_callback_active;
};

chomsky3_error_t chomsky3_plugins_validate_compile(
    chomsky3_context_t *ctx,
    const char *pattern,
    chomsky3_target_t target,
    chomsky3_flags_t flags
);

void chomsky3_plugins_destroy(chomsky3_context_t *ctx);

#endif /* CHOMSKY3_PLUGIN_INTERNAL_H */
