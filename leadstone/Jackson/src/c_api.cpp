#include "dombuild.h"
#include "dombuild/project.h"
#include "dombuild/buildlet.h"
#include "dombuild/beeld_parser.h"
#include "dombuild/bindlet_bridge.h"
#include "dombuild/executor.h"
#include "dombuild/diagnostics.h"
#include "dombuild/cache.h"
#include "dombuild/meta_emitter.h"
#include "dombuild/plugin.h"
#if DOMBUILD_WITH_BINDLETS
#include "bindlets/bindlets.h"
#endif
#include <cstring>
#include <string>
#include <mutex>
#include <cstdlib>

namespace {

static thread_local std::string g_last_error;
static bool g_runtime_initialized = false;
static std::mutex g_runtime_mutex;

void set_last_error(const std::string &msg) {
    g_last_error = msg;
}

} // anonymous namespace

// ── Lifecycle ───────────────────────────────────────────────────────

int dombuild_runtime_init(const char *domainlet_path) {
    std::lock_guard<std::mutex> lock(g_runtime_mutex);
    if (g_runtime_initialized) return DOMBUILD_OK;

#if DOMBUILD_WITH_BINDLETS
    const char *path = (domainlet_path && *domainlet_path) ? domainlet_path : "domainlet";
    int rc = bindlets_init_runtime(path);
    if (rc != 0) {
        set_last_error(std::string("bindlets_init_runtime failed: ") + bindlets_error_string(static_cast<c_bindlet_error_t>(rc)));
        return DOMBUILD_INTERNAL_ERROR;
    }
#else
    (void)domainlet_path;
#endif

    g_runtime_initialized = true;
    return DOMBUILD_OK;
}

void dombuild_runtime_shutdown() {
    std::lock_guard<std::mutex> lock(g_runtime_mutex);
    if (!g_runtime_initialized) return;
    dombuild::global_plugin_manager().unload_all();
#if DOMBUILD_WITH_BINDLETS
    bindlets_shutdown_runtime();
#endif
    g_runtime_initialized = false;
}

const char *dombuild_last_error() {
    return g_last_error.c_str();
}

const char *dombuild_status_name(int status) {
    switch (status) {
        case DOMBUILD_OK: return "OK";
        case DOMBUILD_INVALID_ARGUMENT: return "INVALID_ARGUMENT";
        case DOMBUILD_PARSE_ERROR: return "PARSE_ERROR";
        case DOMBUILD_SEMANTIC_ERROR: return "SEMANTIC_ERROR";
        case DOMBUILD_EXECUTION_FAILED: return "EXECUTION_FAILED";
        case DOMBUILD_CACHE_ERROR: return "CACHE_ERROR";
        case DOMBUILD_HERMETIC_VIOLATION: return "HERMETIC_VIOLATION";
        case DOMBUILD_INTERNAL_ERROR: return "INTERNAL_ERROR";
        default: return "UNKNOWN";
    }
}

// ── Plugin management ──────────────────────────────────────────────

int dombuild_plugin_load(const char *path) {
    if (!path || !*path) return DOMBUILD_INVALID_ARGUMENT;

    std::lock_guard<std::mutex> lock(g_runtime_mutex);
    if (!g_runtime_initialized) {
        set_last_error("runtime not initialized");
        return DOMBUILD_INTERNAL_ERROR;
    }

    auto &manager = dombuild::global_plugin_manager();
    if (!manager.load(path)) {
        set_last_error(manager.last_error());
        return DOMBUILD_INTERNAL_ERROR;
    }

    return DOMBUILD_OK;
}

int dombuild_plugin_unload(const char *name) {
    if (!name || !*name) return DOMBUILD_INVALID_ARGUMENT;

    std::lock_guard<std::mutex> lock(g_runtime_mutex);
    if (!g_runtime_initialized) {
        set_last_error("runtime not initialized");
        return DOMBUILD_INTERNAL_ERROR;
    }

    auto &manager = dombuild::global_plugin_manager();
    if (!manager.unload(name)) {
        set_last_error(manager.last_error());
        return DOMBUILD_INTERNAL_ERROR;
    }

    return DOMBUILD_OK;
}

int dombuild_plugin_count(int *out_count) {
    if (!out_count) return DOMBUILD_INVALID_ARGUMENT;

    std::lock_guard<std::mutex> lock(g_runtime_mutex);
    if (!g_runtime_initialized) {
        set_last_error("runtime not initialized");
        return DOMBUILD_INTERNAL_ERROR;
    }

    *out_count = static_cast<int>(dombuild::global_plugin_manager().count());
    return DOMBUILD_OK;
}

char *dombuild_plugin_name(int index) {
    std::lock_guard<std::mutex> lock(g_runtime_mutex);
    if (!g_runtime_initialized) {
        set_last_error("runtime not initialized");
        return nullptr;
    }

    const auto *plugin = dombuild::global_plugin_manager().at(static_cast<std::size_t>(index));
    if (!plugin || !plugin->descriptor || !plugin->descriptor->info || !plugin->descriptor->info->name) {
        set_last_error("invalid plugin index");
        return nullptr;
    }

    return strdup(plugin->descriptor->info->name);
}

char *dombuild_plugin_version(int index) {
    std::lock_guard<std::mutex> lock(g_runtime_mutex);
    if (!g_runtime_initialized) {
        set_last_error("runtime not initialized");
        return nullptr;
    }

    const auto *plugin = dombuild::global_plugin_manager().at(static_cast<std::size_t>(index));
    if (!plugin || !plugin->descriptor || !plugin->descriptor->info || !plugin->descriptor->info->version) {
        set_last_error("invalid plugin index");
        return nullptr;
    }

    return strdup(plugin->descriptor->info->version);
}

char *dombuild_plugin_path(int index) {
    std::lock_guard<std::mutex> lock(g_runtime_mutex);
    if (!g_runtime_initialized) {
        set_last_error("runtime not initialized");
        return nullptr;
    }

    const auto *plugin = dombuild::global_plugin_manager().at(static_cast<std::size_t>(index));
    if (!plugin) {
        set_last_error("invalid plugin index");
        return nullptr;
    }

    return strdup(plugin->path.c_str());
}

// ── Project management ─────────────────────────────────────────────

int dombuild_project_create(const char *file_path, dombuild_project_t **out_project) {
    if (!file_path || !out_project) return DOMBUILD_INVALID_ARGUMENT;

    dombuild::BeeldParser parser;
    auto result = parser.parse_file(file_path);

    if (!result.errors.empty()) {
        set_last_error(result.errors[0]);
        return DOMBUILD_PARSE_ERROR;
    }

    if (!result.project) {
        set_last_error("no project found");
        return DOMBUILD_PARSE_ERROR;
    }

    *out_project = reinterpret_cast<dombuild_project_t *>(result.project.release());
    return DOMBUILD_OK;
}

void dombuild_project_destroy(dombuild_project_t *project) {
    delete reinterpret_cast<dombuild::Project *>(project);
}

char *dombuild_project_name(dombuild_project_t *project) {
    auto *p = reinterpret_cast<dombuild::Project *>(project);
    return strdup(p->name().c_str());
}

char *dombuild_project_language(dombuild_project_t *project) {
    auto *p = reinterpret_cast<dombuild::Project *>(project);
    return strdup(p->language().c_str());
}

int dombuild_project_mode(dombuild_project_t *project, dombuild_mode_t *out_mode) {
    auto *p = reinterpret_cast<dombuild::Project *>(project);
    *out_mode = p->mode();
    return DOMBUILD_OK;
}

int dombuild_project_set_mode(dombuild_project_t *project, dombuild_mode_t mode) {
    auto *p = reinterpret_cast<dombuild::Project *>(project);
    p->set_mode(mode);
    return DOMBUILD_OK;
}

int dombuild_project_buildlet_count(dombuild_project_t *project, int *out_count) {
    auto *p = reinterpret_cast<dombuild::Project *>(project);
    *out_count = p->buildlet_count();
    return DOMBUILD_OK;
}

int dombuild_project_get_buildlet(dombuild_project_t *project, int index,
                                   dombuild_buildlet_t **out_buildlet) {
    auto *p = reinterpret_cast<dombuild::Project *>(project);
    if (index < 0 || index >= p->buildlet_count()) {
        return DOMBUILD_INVALID_ARGUMENT;
    }
    *out_buildlet = reinterpret_cast<dombuild_buildlet_t *>(p->buildlets()[index].get());
    return DOMBUILD_OK;
}

// ── Buildlet operations ────────────────────────────────────────────

char *dombuild_buildlet_name(dombuild_buildlet_t *buildlet) {
    auto *b = reinterpret_cast<dombuild::Buildlet *>(buildlet);
    return strdup(b->name().c_str());
}

int dombuild_buildlet_kind(dombuild_buildlet_t *buildlet, dombuild_buildlet_kind_t *out_kind) {
    auto *b = reinterpret_cast<dombuild::Buildlet *>(buildlet);
    *out_kind = b->kind();
    return DOMBUILD_OK;
}

char *dombuild_buildlet_language(dombuild_buildlet_t *buildlet) {
    auto *b = reinterpret_cast<dombuild::Buildlet *>(buildlet);
    return strdup(b->language().c_str());
}

int dombuild_buildlet_source_count(dombuild_buildlet_t *buildlet, int *out_count) {
    auto *b = reinterpret_cast<dombuild::Buildlet *>(buildlet);
    *out_count = b->source_count();
    return DOMBUILD_OK;
}

char *dombuild_buildlet_source(dombuild_buildlet_t *buildlet, int index) {
    auto *b = reinterpret_cast<dombuild::Buildlet *>(buildlet);
    if (index < 0 || index >= b->source_count()) return nullptr;
    return strdup(b->sources()[index].c_str());
}

int dombuild_buildlet_dep_count(dombuild_buildlet_t *buildlet, int *out_count) {
    auto *b = reinterpret_cast<dombuild::Buildlet *>(buildlet);
    *out_count = b->dep_count();
    return DOMBUILD_OK;
}

char *dombuild_buildlet_dep(dombuild_buildlet_t *buildlet, int index) {
    auto *b = reinterpret_cast<dombuild::Buildlet *>(buildlet);
    if (index < 0 || index >= b->dep_count()) return nullptr;
    return strdup(b->dependencies()[index].c_str());
}

// ── Build execution ────────────────────────────────────────────────

struct CExecutor {
    dombuild::Project *project = nullptr;
    dombuild::DiagnosticEngine diag;
    dombuild::BindletBridge bridge;
    std::unique_ptr<dombuild::Executor> executor;
};

int dombuild_executor_create(dombuild_project_t *project, dombuild_executor_t **out_executor) {
    if (!project || !out_executor) return DOMBUILD_INVALID_ARGUMENT;
    auto *p = reinterpret_cast<dombuild::Project *>(project);

    auto *ex = new CExecutor();
    ex->project = p;
    ex->bridge.init("domainlet");
    ex->executor = std::make_unique<dombuild::Executor>(*p, ex->bridge, ex->diag);

    *out_executor = reinterpret_cast<dombuild_executor_t *>(ex);
    return DOMBUILD_OK;
}

void dombuild_executor_destroy(dombuild_executor_t *executor) {
    if (!executor) return;
    auto *ex = reinterpret_cast<CExecutor *>(executor);
    ex->bridge.shutdown();
    delete ex;
}

int dombuild_executor_build(dombuild_executor_t *executor,
                             const char **target_names, int target_count) {
    if (!executor) return DOMBUILD_INVALID_ARGUMENT;
    auto *ex = reinterpret_cast<CExecutor *>(executor);
    ex->diag.clear();

    dombuild::StringList targets;
    for (int i = 0; i < target_count; ++i) {
        targets.push_back(target_names[i]);
    }

    bool ok = targets.empty() ? ex->executor->build_default() : ex->executor->build(targets);
    return ok ? DOMBUILD_OK : DOMBUILD_EXECUTION_FAILED;
}

int dombuild_executor_diagnostic_count(dombuild_executor_t *executor, int *out_count) {
    if (!executor || !out_count) return DOMBUILD_INVALID_ARGUMENT;
    auto *ex = reinterpret_cast<CExecutor *>(executor);
    *out_count = ex->diag.count();
    return DOMBUILD_OK;
}

int dombuild_executor_get_diagnostic(dombuild_executor_t *executor, int index,
                                      dombuild_diagnostic_t **out_diag) {
    if (!executor || !out_diag) return DOMBUILD_INVALID_ARGUMENT;
    auto *ex = reinterpret_cast<CExecutor *>(executor);
    const auto &diags = ex->diag.diagnostics();
    if (index < 0 || index >= static_cast<int>(diags.size())) return DOMBUILD_INVALID_ARGUMENT;

    const auto &src = diags[static_cast<size_t>(index)];
    auto *copy = static_cast<dombuild_diagnostic_t *>(std::malloc(sizeof(dombuild_diagnostic_t)));
    if (!copy) return DOMBUILD_INTERNAL_ERROR;

    std::memset(copy, 0, sizeof(*copy));
    copy->code = src.code ? strdup(src.code) : nullptr;
    copy->message = src.message ? strdup(src.message) : nullptr;
    copy->source_file = src.source_file ? strdup(src.source_file) : nullptr;
    copy->line = src.line;
    copy->column = src.column;
    copy->target_name = src.target_name ? strdup(src.target_name) : nullptr;
    copy->action_name = src.action_name ? strdup(src.action_name) : nullptr;
    copy->cause = src.cause ? strdup(src.cause) : nullptr;
    copy->path = src.path ? strdup(src.path) : nullptr;
    copy->suggestion = src.suggestion ? strdup(src.suggestion) : nullptr;
    copy->severity = src.severity;

    *out_diag = copy;
    return DOMBUILD_OK;
}

// ── Meta-build emission ────────────────────────────────────────────

int dombuild_emit(dombuild_project_t *project, dombuild_backend_t backend,
                   const char *output_dir) {
    auto *p = reinterpret_cast<dombuild::Project *>(project);
    dombuild::DiagnosticEngine diag;
    dombuild::MetaEmitter emitter(*p, diag);

    if (!emitter.emit(backend, output_dir)) {
        set_last_error(diag.format_all());
        return DOMBUILD_EXECUTION_FAILED;
    }

    return DOMBUILD_OK;
}

// ── Cache management ───────────────────────────────────────────────

int dombuild_cache_create(const char *cache_dir, dombuild_cache_t **out_cache) {
    auto *c = new dombuild::Cache(cache_dir);
    *out_cache = reinterpret_cast<dombuild_cache_t *>(c);
    return DOMBUILD_OK;
}

void dombuild_cache_destroy(dombuild_cache_t *cache) {
    delete reinterpret_cast<dombuild::Cache *>(cache);
}

int dombuild_cache_lookup(dombuild_cache_t *cache, const dombuild_fingerprint_t *fp,
                           int *out_found) {
    auto *c = reinterpret_cast<dombuild::Cache *>(cache);
    bool found = false;
    c->lookup(*fp, found);
    *out_found = found ? 1 : 0;
    return DOMBUILD_OK;
}

int dombuild_cache_store(dombuild_cache_t *cache, const dombuild_fingerprint_t *fp,
                          const char **output_paths, int output_count) {
    auto *c = reinterpret_cast<dombuild::Cache *>(cache);
    std::vector<std::string> paths;
    for (int i = 0; i < output_count; ++i) paths.push_back(output_paths[i]);
    c->store(*fp, paths);
    return DOMBUILD_OK;
}

int dombuild_cache_invalidate(dombuild_cache_t *cache, const dombuild_fingerprint_t *fp) {
    auto *c = reinterpret_cast<dombuild::Cache *>(cache);
    c->invalidate(*fp);
    return DOMBUILD_OK;
}

// ── Memory management ──────────────────────────────────────────────

void dombuild_diagnostic_free(dombuild_diagnostic_t *diag) {
    if (!diag) return;
    free(diag->code);
    free(diag->message);
    free(diag->source_file);
    free(diag->target_name);
    free(diag->action_name);
    free(diag->cause);
    free(diag->path);
    free(diag->suggestion);
    free(diag);
}

void dombuild_fingerprint_free(dombuild_fingerprint_t *fp) {
    if (!fp) return;
    free(fp->hash);
    free(fp->inputs_json);
    free(fp->toolchain_id);
    free(fp->profile_name);
    free(fp->platform_id);
}

void dombuild_string_free(char *str) {
    free(str);
}
