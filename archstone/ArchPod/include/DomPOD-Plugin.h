#ifndef DOMPOD_PLUGIN_H
#define DOMPOD_PLUGIN_H

#include <stdint.h>
#include <stddef.h>

#define DOMPOD_PLUGIN_API_VERSION 1

typedef struct dompod_plugin_info {
    const char *name;
    const char *version;
    const char *author;
    uint32_t api_version;
} dompod_plugin_info_t;

typedef struct dompod_runtime_context {
    const char *container_id;
    const char *bundle_path;
    void *user_data;
} dompod_runtime_context_t;

typedef enum {
    DOMPOD_HOOK_PRE_CREATE,
    DOMPOD_HOOK_POST_CREATE,
    DOMPOD_HOOK_PRE_START,
    DOMPOD_HOOK_POST_START,
    DOMPOD_HOOK_PRE_STOP,
    DOMPOD_HOOK_POST_STOP,
    DOMPOD_HOOK_PRE_DELETE,
    DOMPOD_HOOK_POST_DELETE
} dompod_hook_type_t;

typedef int (*dompod_plugin_init_fn)(void);
typedef void (*dompod_plugin_cleanup_fn)(void);
typedef int (*dompod_plugin_hook_fn)(dompod_hook_type_t hook, dompod_runtime_context_t *ctx);
typedef const dompod_plugin_info_t* (*dompod_plugin_info_fn)(void);

#define DOMPOD_PLUGIN_EXPORT __attribute__((visibility("default")))

DOMPOD_PLUGIN_EXPORT const dompod_plugin_info_t* dompod_plugin_get_info(void);
DOMPOD_PLUGIN_EXPORT int dompod_plugin_init(void);
DOMPOD_PLUGIN_EXPORT void dompod_plugin_cleanup(void);
DOMPOD_PLUGIN_EXPORT int dompod_plugin_execute_hook(dompod_hook_type_t hook, dompod_runtime_context_t *ctx);

#endif /* DOMPOD_PLUGIN_H */
