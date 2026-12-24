/*
 * cephyrpp_plugin.cpp — CephyrPP Plugin Manager
 * ========================================
 *
 * Inspects native plugin exports with ObjChain and loads them with dlopen.
 * Exposes a C-compatible API for the rest of CephyrPP.
 *
 * ── Architecture ────────────────────────────────────────────────────
 *
 *   Plugin directory (e.g. /usr/lib/cephyrpp/plugins/)
 *     ├── my_plugin.so
 *     ├── another.so
 *     └── ...
 *
 *   Each .so exports:
 *       const cephyrpp_plugin_desc_t *cephyrpp_plugin_get_desc(void);
 *
 *   The plugin manager:
 *     1. Scans the plugin directory for .so files
 *     2. Checks and loads each native ELF shared object
 *     3. Calls cephyrpp_plugin_get_desc() to get the descriptor
 *     4. Registers directive/pragma/include handlers
 *     5. Calls the plugin's init() hook
 *
 *   Dispatch:
 *     When the preprocessor encounters a directive, it calls
 *     cephyrpp_plugin_dispatch_directive() which iterates registered
 *     handlers.  The first handler that returns 0 "wins".
 *
 * Lua plugins are resolved with XBind and evaluated with CCAMR.
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <fstream>
#include <iterator>
#include <memory>
#include <new>
#include <string>
#include <vector>
#include <dirent.h>
#include <dlfcn.h>
#include <sys/stat.h>

#include <ccamr/ccamr.hpp>
#include <objchain/objchain_api.h>
#include <xbind.h>
#include "cephyrpp_plugin.h"
#include "cephyrpp_priv.h"

/* ── loaded plugin entry ───────────────────────────────────────────── */

struct close_plugin {
    void operator()(void *handle) const noexcept { dlclose(handle); }
};

struct loaded_plugin {
    std::unique_ptr<void, close_plugin> handle;
    cephyrpp_plugin_desc_t desc;
};

/* ── global plugin registry ────────────────────────────────────────── */

struct plugin_registry {
    std::vector<loaded_plugin> native;
    std::vector<std::string> lua;
    plugin_registry *previous = nullptr;
};

static thread_local plugin_registry default_registry;
static thread_local plugin_registry *plugins = &default_registry;

/* ── internal: load a single plugin ────────────────────────────────── */

static int load_one_plugin(const char *path)
{
    try {
        const char entry[] = "cephyrpp_plugin_get_desc";
        ObjChainError error;
        if (objchain_require_exported_function(path, entry, &error) != 0) {
            fprintf(stderr, "cephyrpp: plugin: %s: %s\n", path, error.message);
            return -1;
        }
        std::unique_ptr<void, close_plugin> handle(dlopen(path, RTLD_NOW | RTLD_LOCAL));
        if (!handle) {
            fprintf(stderr, "cephyrpp: plugin: %s: %s\n", path, dlerror());
            return -1;
        }
        using get_desc_fn = const cephyrpp_plugin_desc_t *(CEPHYRPP_PLUGIN_CALL *)(void);
        dlerror();
        auto get_desc = reinterpret_cast<get_desc_fn>(dlsym(handle.get(), entry));
        if (!get_desc) {
            const char *message = dlerror();
            fprintf(stderr, "cephyrpp: plugin: %s: %s\n", path,
                    message ? message : "entry has no callable address");
            return -1;
        }
        const auto *desc = get_desc();
        if (!desc || (desc->init && desc->init() != 0)) {
            fprintf(stderr, "cephyrpp: plugin initialization failed: %s\n", path);
            return -1;
        }
        plugins->native.push_back({std::move(handle), *desc});
    } catch (const std::exception &e) {
        fprintf(stderr, "cephyrpp: plugin: %s: %s\n", path, e.what());
        return -1;
    }
    return 0;
}

static int dispatch_lua(cephyrpp_lexer_state_t *ls, const char *kind, const char *name)
{
    for (const auto &script : plugins->lua) {
        ccamr::Engine engine;
        if (!engine.set_global("kind", ccamr::Value(std::string(kind))).ok() ||
            !engine.set_global("name", ccamr::Value(std::string(name))).ok() ||
            !engine.set_global("line", ccamr::Value(static_cast<std::int64_t>(ls->line))).ok())
            return -1;
        const auto result = engine.eval(script);
        if (!result.ok()) {
            fprintf(stderr, "cephyrpp: Lua plugin: %s\n", result.message.c_str());
            return -1;
        }
        if (const auto *text = std::get_if<std::string>(&result.value.storage())) {
            cephyrpp_plugin_emit_text(ls, text->c_str());
            return 0;
        }
    }
    return 1;
}

/* ── public C API ──────────────────────────────────────────────────── */

extern "C" {

int cephyrpp_plugin_begin(void)
{
    auto *registry = new (std::nothrow) plugin_registry;
    if (!registry) return -1;
    registry->previous = plugins;
    plugins = registry;
    return 0;
}

void cephyrpp_plugin_end(void)
{
    cephyrpp_plugin_unload_all();
    auto *registry = plugins;
    plugins = registry->previous;
    delete registry;
}

/*
 * Load all .so plugins from a directory.
 * Returns the number of plugins successfully loaded.
 */
int cephyrpp_plugin_load_dir(const char *dir_path)
{
    DIR *dir = opendir(dir_path);
    if (!dir) {
        fprintf(stderr, "cephyrpp: plugin: cannot open directory %s\n", dir_path);
        return -1;
    }

    std::vector<std::string> names;
    struct dirent *entry;

    while ((entry = readdir(dir)) != NULL) {
        const char *name = entry->d_name;

        /* skip . and .. */
        if (name[0] == '.') continue;

        /* check for supported shared-library extensions */
        size_t len = strlen(name);
        if (len < 4) continue;
        bool shared = (len >= 3 && strcmp(name + len - 3, ".so") == 0) ||
                      (len >= 6 && strcmp(name + len - 6, ".dylib") == 0) ||
                      (len >= 4 && strcmp(name + len - 4, ".dll") == 0);
        bool lua = len >= 4 && strcmp(name + len - 4, ".lua") == 0;
        if (!shared && !lua) continue;

        /* build full path */
        std::string full = std::string(dir_path) + "/" + name;

        /* check it's a regular file */
        struct stat st;
        if (stat(full.c_str(), &st) != 0 || !S_ISREG(st.st_mode))
            continue;

        names.emplace_back(name);
    }

    closedir(dir);
    std::sort(names.begin(), names.end());
    int count = 0;
    for (const auto &name : names) {
        if (name.ends_with(".lua")) {
            char path[4096];
            if (xbind_resolve_spec(dir_path, name.c_str(), path, sizeof(path)) != XBIND_STATUS_OK)
                continue;
            std::ifstream input(path);
            if (!input) continue;
            plugins->lua.emplace_back(std::istreambuf_iterator<char>(input),
                                      std::istreambuf_iterator<char>());
            ++count;
        } else if (load_one_plugin((std::string(dir_path) + "/" + name).c_str()) == 0) {
            ++count;
        }
    }
    return count;
}

/*
 * Unload all plugins.  Calls shutdown() hooks, then closes handles.
 */
void cephyrpp_plugin_unload_all(void)
{
    for (auto &lp : plugins->native) {
        if (lp.desc.shutdown)
            lp.desc.shutdown();
    }
    plugins->native.clear();
    plugins->lua.clear();
}

/*
 * Dispatch a directive to registered plugins.
 * Returns 0 if a plugin handled it, nonzero if no plugin handled it
 * (caller should fall through to built-in handling).
 */
int cephyrpp_plugin_dispatch_directive(cephyrpp_lexer_state_t *ls,
                                    cephyrpp_hash_t *ht,
                                    const char *directive_name)
{
    for (auto &lp : plugins->native) {
        if (!lp.desc.directive_names || !lp.desc.directive_handlers)
            continue;

        for (int i = 0; i < lp.desc.directive_count; i++) {
            if (lp.desc.directive_names[i] &&
                strcmp(lp.desc.directive_names[i], directive_name) == 0) {
                int ret = lp.desc.directive_handlers[i](ls, ht);
                if (ret == 0) return 0; /* handled */
            }
        }
    }
    return dispatch_lua(ls, "directive", directive_name);
}

/*
 * Dispatch a pragma to registered plugins.
 * Returns 0 if a plugin handled it.
 */
int cephyrpp_plugin_dispatch_pragma(cephyrpp_lexer_state_t *ls,
                                 cephyrpp_hash_t *ht,
                                 const char *pragma_name)
{
    if (!strcmp(pragma_name, "once")) {
        cephyrpp_plugin_mark_once(ls);
        return 0;
    }
    for (auto &lp : plugins->native) {
        if (!lp.desc.pragma_names || !lp.desc.pragma_handlers)
            continue;

        for (int i = 0; i < lp.desc.pragma_count; i++) {
            if (lp.desc.pragma_names[i] &&
                strcmp(lp.desc.pragma_names[i], pragma_name) == 0) {
                int ret = lp.desc.pragma_handlers[i](ls, ht, pragma_name);
                if (ret == 0) return 0;
            }
        }
    }
    return dispatch_lua(ls, "pragma", pragma_name);
}

/*
 * Dispatch an #include to registered plugins.
 * Returns 0 if a plugin handled it.
 */
int cephyrpp_plugin_dispatch_include(cephyrpp_lexer_state_t *ls,
                                  cephyrpp_hash_t *ht,
                                  const char *path,
                                  int angled)
{
    for (auto &lp : plugins->native) {
        if (lp.desc.include_handler) {
            int ret = lp.desc.include_handler(ls, ht, path, angled);
            if (ret == 0) return 0;
        }
    }
    return dispatch_lua(ls, "include", path);
}

/*
 * Check if any plugin has registered a handler for a given directive name.
 * Used by the preprocessor to know whether to skip built-in handling.
 */
int cephyrpp_plugin_has_directive(const char *directive_name)
{
    for (auto &lp : plugins->native) {
        if (!lp.desc.directive_names) continue;
        for (int i = 0; i < lp.desc.directive_count; i++) {
            if (lp.desc.directive_names[i] &&
                strcmp(lp.desc.directive_names[i], directive_name) == 0)
                return 1;
        }
    }
    return 0;
}

int cephyrpp_plugin_next_token(cephyrpp_lexer_state_t *ls)
{
    return cephyrpp_next_token(ls);
}

const char *cephyrpp_plugin_current_token_name(const cephyrpp_lexer_state_t *ls)
{
    return (ls && ls->ctok) ? cephyrpp_token_name(ls->ctok) : nullptr;
}

int cephyrpp_plugin_current_token_type(const cephyrpp_lexer_state_t *ls)
{
    return (ls && ls->ctok) ? ls->ctok->type : -1;
}

long cephyrpp_plugin_current_line(const cephyrpp_lexer_state_t *ls)
{
    return ls ? ls->line : 0;
}

int cephyrpp_plugin_emit_text(cephyrpp_lexer_state_t *ls, const char *text)
{
    if (!ls || !text) return -1;
    cephyrpp_token_t token{PRAGMA, ls->line, const_cast<char *>(text)};
    cephyrpp_print_token(ls, &token, 0);
    return 0;
}

int cephyrpp_plugin_consume_line(cephyrpp_lexer_state_t *ls)
{
    int t;
    if (!ls) return -1;
    do { t = cephyrpp_next_token(ls); } while (t != NEWLINE && t != NONE);
    return 0;
}

int cephyrpp_plugin_mark_once(cephyrpp_lexer_state_t *ls)
{
    if (!ls || !ls->source_name) return -1;
    for (size_t i = 0; i < ls->once_count; ++i)
        if (!strcmp(ls->once_names[i], ls->source_name)) return 0;
    if (ls->once_count == ls->once_mem) {
        size_t cap = ls->once_mem ? ls->once_mem * 2 : 8;
        char **names = (char **)realloc(ls->once_names, cap * sizeof(*names));
        if (!names) return -1;
        ls->once_names = names;
        ls->once_mem = cap;
    }
    ls->once_names[ls->once_count++] = strdup(ls->source_name);
    return 0;
}

} /* extern "C" */
