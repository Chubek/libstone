#ifndef DOMBUILD_H
#define DOMBUILD_H

/*
 * dombuild.h -- Stable C API for DOMBuild, the language-agnostic,
 *              hermetic build system.
 *
 * All handles are opaque and must be released with their matching
 * destroy function. Functions return an int status code; on failure,
 * dombuild_last_error() provides a thread-local diagnostic.
 */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32) && defined(DOMBUILD_BUILD_SHARED)
#  if defined(DOMBUILD_EXPORTS)
#    define DOMBUILD_API __declspec(dllexport)
#  else
#    define DOMBUILD_API __declspec(dllimport)
#  endif
#else
#  define DOMBUILD_API
#endif

/* ── Status codes ─────────────────────────────────────────────────── */

typedef enum dombuild_status {
    DOMBUILD_OK = 0,
    DOMBUILD_INVALID_ARGUMENT = 1,
    DOMBUILD_PARSE_ERROR = 2,
    DOMBUILD_SEMANTIC_ERROR = 3,
    DOMBUILD_EXECUTION_FAILED = 4,
    DOMBUILD_CACHE_ERROR = 5,
    DOMBUILD_HERMETIC_VIOLATION = 6,
    DOMBUILD_INTERNAL_ERROR = 99,
} dombuild_status_t;

/* ── Build mode ───────────────────────────────────────────────────── */

typedef enum dombuild_mode {
    DOMBUILD_MODE_DIRECT = 0,
    DOMBUILD_MODE_META = 1,
    DOMBUILD_MODE_HYBRID = 2,
} dombuild_mode_t;

/* ── Meta backend ─────────────────────────────────────────────────── */

typedef enum dombuild_backend {
    DOMBUILD_BACKEND_MAKE = 0,
    DOMBUILD_BACKEND_NINJA = 1,
    DOMBUILD_BACKEND_CMAKE = 2,
    DOMBUILD_BACKEND_MESON = 3,
    DOMBUILD_BACKEND_BAZEL = 4,
} dombuild_backend_t;

/* ── Buildlet kind ────────────────────────────────────────────────── */

typedef enum dombuild_buildlet_kind {
    DOMBUILD_KIND_EXECUTABLE = 0,
    DOMBUILD_KIND_STATIC_LIBRARY = 1,
    DOMBUILD_KIND_SHARED_LIBRARY = 2,
    DOMBUILD_KIND_OBJECT_LIBRARY = 3,
    DOMBUILD_KIND_MODULE = 4,
    DOMBUILD_KIND_PACKAGE = 5,
    DOMBUILD_KIND_GENERATED = 6,
    DOMBUILD_KIND_TEST = 7,
    DOMBUILD_KIND_BENCHMARK = 8,
    DOMBUILD_KIND_EXAMPLE = 9,
    DOMBUILD_KIND_PHONY = 10,
    DOMBUILD_KIND_CUSTOM = 11,
} dombuild_buildlet_kind_t;

/* ── Severity for diagnostics ─────────────────────────────────────── */

typedef enum dombuild_severity {
    DOMBUILD_SEVERITY_INFO = 0,
    DOMBUILD_SEVERITY_WARNING = 1,
    DOMBUILD_SEVERITY_ERROR = 2,
    DOMBUILD_SEVERITY_CRITICAL = 3,
} dombuild_severity_t;

/* ── Opaque handle types ──────────────────────────────────────────── */

typedef struct dombuild_project dombuild_project_t;
typedef struct dombuild_buildlet dombuild_buildlet_t;
typedef struct dombuild_action dombuild_action_t;
typedef struct dombuild_executor dombuild_executor_t;
typedef struct dombuild_cache dombuild_cache_t;

/* ── Plugin management ────────────────────────────────────────────── */

/** Load a DOMBuild plugin shared library into the active runtime. */
DOMBUILD_API int dombuild_plugin_load(const char *path);

/** Unload a previously loaded plugin by its stable name. */
DOMBUILD_API int dombuild_plugin_unload(const char *name);

/** Get the number of plugins currently loaded in the active runtime. */
DOMBUILD_API int dombuild_plugin_count(int *out_count);

/** Get a plugin name by index. Caller must free the returned string. */
DOMBUILD_API char *dombuild_plugin_name(int index);

/** Get a plugin version by index. Caller must free the returned string. */
DOMBUILD_API char *dombuild_plugin_version(int index);

/** Get a plugin library path by index. Caller must free the returned string. */
DOMBUILD_API char *dombuild_plugin_path(int index);

/* ── Diagnostic structure ─────────────────────────────────────────── */

typedef struct dombuild_diagnostic {
    char *code;
    char *message;
    char *source_file;
    int line;
    int column;
    char *target_name;
    char *action_name;
    char *cause;
    char *path;
    char *suggestion;
    dombuild_severity_t severity;
} dombuild_diagnostic_t;

/* ── Fingerprint structure ────────────────────────────────────────── */

typedef struct dombuild_fingerprint {
    char *hash;
    char *inputs_json;
    char *toolchain_id;
    char *profile_name;
    char *platform_id;
} dombuild_fingerprint_t;

/* ── Hermetic policy ──────────────────────────────────────────────── */

typedef struct dombuild_hermetic_policy {
    char *environment;
    char *network;
    char *undeclared_reads;
    char *undeclared_writes;
    char *timestamps;
} dombuild_hermetic_policy_t;

/* ── Lifecycle ────────────────────────────────────────────────────── */

/** Initialize the DOMBuild runtime, including the bindlet engine.
 *  \param domainlet_path  Path to the domainlet Python package.
 *  \return DOMBUILD_OK on success. */
DOMBUILD_API int dombuild_runtime_init(const char *domainlet_path);

/** Shut down the DOMBuild runtime. */
DOMBUILD_API void dombuild_runtime_shutdown(void);

/** Return a human-readable description of the last C API error. */
DOMBUILD_API const char *dombuild_last_error(void);

/** Return a stable name for a status code. */
DOMBUILD_API const char *dombuild_status_name(int status);

/* ── Project management ───────────────────────────────────────────── */

/** Create a project from a DOMBuildFile path. */
DOMBUILD_API int dombuild_project_create(const char *file_path,
                                          dombuild_project_t **out_project);

/** Destroy a project and release all associated resources. */
DOMBUILD_API void dombuild_project_destroy(dombuild_project_t *project);

/** Get the project name. Caller must free the returned string. */
DOMBUILD_API char *dombuild_project_name(dombuild_project_t *project);

/** Get the overarching language. Caller must free the returned string. */
DOMBUILD_API char *dombuild_project_language(dombuild_project_t *project);

/** Get the build mode. */
DOMBUILD_API int dombuild_project_mode(dombuild_project_t *project,
                                        dombuild_mode_t *out_mode);

/** Set the build mode. */
DOMBUILD_API int dombuild_project_set_mode(dombuild_project_t *project,
                                            dombuild_mode_t mode);

/** Get the number of buildlets in the project. */
DOMBUILD_API int dombuild_project_buildlet_count(dombuild_project_t *project,
                                                  int *out_count);

/** Get a buildlet by index. The returned handle is owned by the project. */
DOMBUILD_API int dombuild_project_get_buildlet(dombuild_project_t *project,
                                                int index,
                                                dombuild_buildlet_t **out_buildlet);

/* ── Buildlet operations ──────────────────────────────────────────── */

/** Get the buildlet name. */
DOMBUILD_API char *dombuild_buildlet_name(dombuild_buildlet_t *buildlet);

/** Get the buildlet kind. */
DOMBUILD_API int dombuild_buildlet_kind(dombuild_buildlet_t *buildlet,
                                         dombuild_buildlet_kind_t *out_kind);

/** Get the language of the buildlet. */
DOMBUILD_API char *dombuild_buildlet_language(dombuild_buildlet_t *buildlet);

/** Get the number of sources. */
DOMBUILD_API int dombuild_buildlet_source_count(dombuild_buildlet_t *buildlet,
                                                 int *out_count);

/** Get a source path by index. Caller must free the returned string. */
DOMBUILD_API char *dombuild_buildlet_source(dombuild_buildlet_t *buildlet,
                                             int index);

/** Get the number of dependencies. */
DOMBUILD_API int dombuild_buildlet_dep_count(dombuild_buildlet_t *buildlet,
                                              int *out_count);

/** Get a dependency name by index. Caller must free the returned string. */
DOMBUILD_API char *dombuild_buildlet_dep(dombuild_buildlet_t *buildlet,
                                          int index);

/* ── Build execution ──────────────────────────────────────────────── */

/** Create an executor for a project. */
DOMBUILD_API int dombuild_executor_create(dombuild_project_t *project,
                                           dombuild_executor_t **out_executor);

/** Destroy an executor. */
DOMBUILD_API void dombuild_executor_destroy(dombuild_executor_t *executor);

/** Execute the build (direct mode). */
DOMBUILD_API int dombuild_executor_build(dombuild_executor_t *executor,
                                          const char **target_names,
                                          int target_count);

/** Get the number of diagnostics after execution. */
DOMBUILD_API int dombuild_executor_diagnostic_count(
    dombuild_executor_t *executor, int *out_count);

/** Get a diagnostic by index. Caller must free with dombuild_diagnostic_free. */
DOMBUILD_API int dombuild_executor_get_diagnostic(
    dombuild_executor_t *executor, int index,
    dombuild_diagnostic_t **out_diag);

/* ── Meta-build emission ──────────────────────────────────────────── */

/** Emit build files for the specified backend. */
DOMBUILD_API int dombuild_emit(dombuild_project_t *project,
                                dombuild_backend_t backend,
                                const char *output_dir);

/* ── Cache management ─────────────────────────────────────────────── */

/** Create a cache handle. */
DOMBUILD_API int dombuild_cache_create(const char *cache_dir,
                                        dombuild_cache_t **out_cache);

/** Destroy a cache handle. */
DOMBUILD_API void dombuild_cache_destroy(dombuild_cache_t *cache);

/** Look up an action fingerprint in the cache. Returns 1 if found, 0 if not. */
DOMBUILD_API int dombuild_cache_lookup(dombuild_cache_t *cache,
                                        const dombuild_fingerprint_t *fp,
                                        int *out_found);

/** Store an artifact in the cache. */
DOMBUILD_API int dombuild_cache_store(dombuild_cache_t *cache,
                                       const dombuild_fingerprint_t *fp,
                                       const char **output_paths,
                                       int output_count);

/** Invalidate a cache entry. */
DOMBUILD_API int dombuild_cache_invalidate(dombuild_cache_t *cache,
                                            const dombuild_fingerprint_t *fp);

/* ── Memory management ────────────────────────────────────────────── */

/** Free a diagnostic structure. */
DOMBUILD_API void dombuild_diagnostic_free(dombuild_diagnostic_t *diag);

/** Free a fingerprint structure. */
DOMBUILD_API void dombuild_fingerprint_free(dombuild_fingerprint_t *fp);

/** Free a string returned by the API. */
DOMBUILD_API void dombuild_string_free(char *str);

#ifdef __cplusplus
}
#endif

#endif /* DOMBUILD_H */
