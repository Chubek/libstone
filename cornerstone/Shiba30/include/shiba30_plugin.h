#ifndef SHIBA30_PLUGIN_H
#define SHIBA30_PLUGIN_H

#include "shiba30.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SH_LUA_PLUGIN_SYMBOL "shiba30_lua_plugin_v1"

/* A trusted native Lua module exports this function. Arguments are borrowed.
 * The writer adds bytes to the Lua result; return one on success or zero on
 * failure. Do not retain the writer or call it after returning. */
typedef int (*sh_lua_plugin_fn)(const char *operation, const void *data, size_t size,
                                sh_write write, void *writer);
int shiba30_lua_plugin_v1(const char *operation, const void *data, size_t size,
                         sh_write write, void *writer);

/* Register a name for Lua load_plugin(name). Libraries are opened on demand.
 * Paths are passed to the native loader; use an absolute path for local files. */
int sh_lua_plugin(sh_context *, const char *name, const char *path);

#ifdef __cplusplus
}
#endif
#endif
