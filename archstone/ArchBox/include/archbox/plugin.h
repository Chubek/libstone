#ifndef ARCHBOX_PLUGIN_H
#define ARCHBOX_PLUGIN_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ARCHBOX_PLUGIN_ABI_VERSION 1u
#define ARCHBOX_PLUGIN_ENTRY_POINT "archbox_plugin_configure_v1"

/* Options for set_option. The last three append to the existing lists. */
enum {
    ARCHBOX_PLUGIN_BACKEND = 1,      /* namespace or ebpf */
    ARCHBOX_PLUGIN_NETWORK = 2,      /* none, host, or filter */
    ARCHBOX_PLUGIN_PROXY = 3,        /* empty clears the proxy */
    ARCHBOX_PLUGIN_VIRTUAL_ENV = 4,  /* relative to project; empty clears */
    ARCHBOX_PLUGIN_WHITELIST = 5,    /* nonempty network address or prefix */
    ARCHBOX_PLUGIN_BLACKLIST = 6,    /* nonempty network address or prefix */
    ARCHBOX_PLUGIN_ENVIRONMENT = 7   /* NAME=VALUE; VALUE may be empty */
};

enum {
    ARCHBOX_PLUGIN_OK = 0,
    ARCHBOX_PLUGIN_INVALID_ARGUMENT = 1,
    ARCHBOX_PLUGIN_ERROR = 2
};

typedef struct archbox_plugin_api_v1 {
    uint32_t abi_version;
    uint32_t size;
    void *context;
    int32_t (*set_option)(void *context, uint32_t option, const char *value);
} archbox_plugin_api_v1;

typedef int32_t (*archbox_plugin_configure_v1_fn)(
    const archbox_plugin_api_v1 *api, char *diagnostic, size_t capacity);

/*
 * Native plugins are trusted code. ArchBox opens only explicitly configured
 * plugins, in list order, but loading, configuring, and unloading them runs
 * code with the caller's privileges, before the sandbox starts. Enable only
 * plugins and dependencies you trust, including any project-local copies.
 *
 * A plugin shared library exports the function below. Check abi_version and
 * size before using the API. Pass context unchanged and call set_option only
 * on the calling thread during this invocation. ArchBox copies each non-NULL,
 * NUL-terminated value before the callback returns. Do not retain the API,
 * context, or diagnostic pointers beyond this invocation.
 *
 * Return ARCHBOX_PLUGIN_OK on success or a nonzero status on failure. For a
 * failure the plugin may write a NUL-terminated message to diagnostic, within
 * capacity bytes. A failed set_option fails configuration even if the plugin
 * returns success. Configuration is validated before launch. C++ plugins
 * must catch their own exceptions before returning through this C ABI.
 */
#if defined(__GNUC__) || defined(__clang__)
__attribute__((visibility("default")))
#endif
int32_t archbox_plugin_configure_v1(
    const archbox_plugin_api_v1 *api, char *diagnostic, size_t capacity);

#ifdef __cplusplus
}
#endif

#endif
