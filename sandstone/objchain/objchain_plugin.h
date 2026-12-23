#ifndef OBJCHAIN_PLUGIN_H
#define OBJCHAIN_PLUGIN_H
#include "objchain_api.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Versioned, synchronous C ABI. Plugins are trusted native code, loaded only
 * when explicitly requested. All request strings are borrowed during link(). */
#define OBJCHAIN_PLUGIN_ABI 1u
typedef enum {
    OBJCHAIN_LINK_REL=1, OBJCHAIN_LINK_STATIC=2, OBJCHAIN_LINK_SHARED=3,
    OBJCHAIN_LINK_PIE=4, OBJCHAIN_LINK_EXEC=5
} ObjChainLinkMode;
typedef struct {
    ObjChainLinkMode mode;
    const char *entry; /* optional except for static */
    const char *output; /* temporary output created by plugin */
    const char *workdir; /* private temporary directory */
    const char *const *inputs;
    size_t input_count;
    const char *const *options;
    size_t option_count;
} ObjChainLinkRequest;
typedef struct {
    unsigned abi_version;
    int (*run)(const char *tool, char *const argv[], ObjChainError *);
    int (*native_link)(ObjChainLinkMode, const char *entry, const char *output,
                       const char *const *inputs, size_t count, ObjChainError *);
} ObjChainPluginHost;
typedef struct {
    unsigned abi_version;
    const char *name;
    int (*link)(const ObjChainPluginHost *, const ObjChainLinkRequest *, ObjChainError *);
} ObjChainPlugin;
typedef const ObjChainPlugin *(*ObjChainPluginInit)(void);
/* Export objchain_plugin_init from each shared library. */
int objchain_plugin_link(const char *plugin, ObjChainLinkMode mode,
                         const char *entry, const char *output,
                         const char *const *inputs, size_t count,
                         const char *const *options, size_t option_count,
                         ObjChainError *);
#ifdef __cplusplus
}
#endif
#endif
