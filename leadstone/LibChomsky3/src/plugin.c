#include "plugin_internal.h"

#include <stdlib.h>
#include <string.h>

struct chomsky3_plugin_entry {
    struct chomsky3_plugin_entry *next;
    chomsky3_plugin_validate_compile_t validate_compile;
    void *user_data;
    void (*destroy)(void *user_data);
    char name[];
};

/* Return the link to the named entry, or to the end of the list. */
static struct chomsky3_plugin_entry **find_plugin(
    chomsky3_context_t *ctx, const char *name
) {
    struct chomsky3_plugin_entry **link = &ctx->plugins;
    while (*link && strcmp((*link)->name, name) != 0) {
        link = &(*link)->next;
    }
    return link;
}

chomsky3_error_t chomsky3_context_register_plugin(
    chomsky3_context_t *ctx, const chomsky3_plugin_t *plugin
) {
    if (!ctx || !plugin) {
        return CHOMSKY3_ERROR_INVALID_ARGUMENT;
    }
    if (ctx->plugin_callback_active) {
        return CHOMSKY3_ERROR_EXEC_INVALID_STATE;
    }
    if (plugin->struct_size <
        offsetof(chomsky3_plugin_t, abi_version) + sizeof(plugin->abi_version)) {
        return CHOMSKY3_ERROR_INVALID_ARGUMENT;
    }
    if (plugin->abi_version != CHOMSKY3_PLUGIN_ABI_VERSION) {
        return CHOMSKY3_ERROR_IO_VERSION_MISMATCH;
    }
    if (plugin->struct_size < sizeof(*plugin) || !plugin->name ||
        !plugin->name[0] || !plugin->validate_compile) {
        return CHOMSKY3_ERROR_INVALID_ARGUMENT;
    }

    struct chomsky3_plugin_entry **link = find_plugin(ctx, plugin->name);
    if (*link) {
        return CHOMSKY3_ERROR_INVALID_ARGUMENT;
    }

    size_t length = strlen(plugin->name);
    if (length >= SIZE_MAX - sizeof(struct chomsky3_plugin_entry)) {
        return CHOMSKY3_ERROR_OUT_OF_MEMORY;
    }
    struct chomsky3_plugin_entry *entry = malloc(sizeof(*entry) + length + 1);
    if (!entry) {
        return CHOMSKY3_ERROR_OUT_OF_MEMORY;
    }
    entry->next = NULL;
    entry->validate_compile = plugin->validate_compile;
    entry->user_data = plugin->user_data;
    entry->destroy = plugin->destroy;
    memcpy(entry->name, plugin->name, length + 1);
    *link = entry;
    return CHOMSKY3_OK;
}

static void destroy_entry(struct chomsky3_plugin_entry *entry) {
    if (entry->destroy) {
        entry->destroy(entry->user_data);
    }
    free(entry);
}

chomsky3_error_t chomsky3_context_unregister_plugin(
    chomsky3_context_t *ctx, const char *name
) {
    if (!ctx || !name || !name[0]) {
        return CHOMSKY3_ERROR_INVALID_ARGUMENT;
    }
    if (ctx->plugin_callback_active) {
        return CHOMSKY3_ERROR_EXEC_INVALID_STATE;
    }

    struct chomsky3_plugin_entry **link = find_plugin(ctx, name);
    struct chomsky3_plugin_entry *entry = *link;
    if (!entry) {
        return CHOMSKY3_ERROR_INVALID_ARGUMENT;
    }
    *link = entry->next;
    ctx->plugin_callback_active = true;
    destroy_entry(entry);
    ctx->plugin_callback_active = false;
    return CHOMSKY3_OK;
}

chomsky3_error_t chomsky3_plugins_validate_compile(
    chomsky3_context_t *ctx, const char *pattern, chomsky3_target_t target,
    chomsky3_flags_t flags
) {
    if (ctx->plugin_callback_active) {
        return CHOMSKY3_ERROR_EXEC_INVALID_STATE;
    }
    if (!ctx->plugins) {
        return CHOMSKY3_OK;
    }

    chomsky3_error_t error = CHOMSKY3_OK;
    ctx->plugin_callback_active = true;
    for (struct chomsky3_plugin_entry *entry = ctx->plugins; entry; entry = entry->next) {
        error = entry->validate_compile(entry->user_data, pattern, target, flags);
        if (error != CHOMSKY3_OK) {
            break;
        }
    }
    ctx->plugin_callback_active = false;
    return error;
}

void chomsky3_plugins_destroy(chomsky3_context_t *ctx) {
    ctx->plugin_callback_active = true;
    while (ctx->plugins) {
        struct chomsky3_plugin_entry *entry = ctx->plugins;
        ctx->plugins = entry->next;
        destroy_entry(entry);
    }
}
