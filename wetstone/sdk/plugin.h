#ifndef WETSTONE_PLUGIN_H
#define WETSTONE_PLUGIN_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define WETSTONE_PLUGIN_ABI 1u
/* All strings are length delimited; callbacks are valid only during run.
   Plugins are trusted native code, but their analysis facts are not proofs. */
struct wetstone_plugin_host_v1 {
    void *context;
    int (*spend)(void *,size_t);
    int (*publish)(void *,const char *,size_t,const char *,size_t);
    int (*lookup)(void *,const char *,size_t,const char **,size_t *);
};
struct wetstone_plugin_v1 {
    uint32_t abi;
    const char *name;
    const char *version;
    const char *const *dependencies;
    size_t dependency_count;
    /* 0 is complete, 1 incomplete, any other return is failure. */
    int (*run)(const struct wetstone_plugin_host_v1 *,const char *wir2,size_t length);
};
typedef const struct wetstone_plugin_v1 *(*wetstone_plugin_entry_fn)(void);
/* Export a function named wetstone_plugin_entry from the shared object. */
#ifdef __cplusplus
}
#endif
#endif
