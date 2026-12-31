#include "internal.hpp"
#ifndef TILLY_WITH_KERNCC
#define TILLY_WITH_KERNCC 1
#endif

#include "host.hpp"
#if TILLY_WITH_KERNCC
#include "kerncc_import.hpp"
#endif
#include "manifest.hpp"
#include "tilly/TillyEmbed.hpp"
#include "meta.hpp"
#include "system.hpp"
#include "web.hpp"

#include "ccamr/ccamr.hpp"

#include "tilly/TillySDK.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

extern const char tilly_engine_source[];
extern "C" void tilly_host_release(void *state);

namespace {

using Args = std::span<const ccamr::Value>;
using Value = ccamr::Value;

/* The SDK is a C ABI and callbacks receive no user pointer, so the executor
 * for the current run lives here. Independent threads have independent runs. */
thread_local tilly_executor_t *g_executor = nullptr;
thread_local tilly::EmbeddedHost *g_embedded = nullptr;
thread_local std::vector<const tilly_form_t *> g_flat;
thread_local std::vector<size_t> g_roots;
thread_local std::unordered_map<const tilly_form_t *, size_t> g_ids;

void flatten(const tilly_forms_t *forms) {
    g_flat.clear();
    g_roots.clear();
    g_ids.clear();
    std::function<void(const tilly_form_t *)> add = [&](const tilly_form_t *form) {
        const size_t id = g_flat.size();
        g_flat.push_back(form);
        g_ids.emplace(form, id);
        const size_t children = tilly_form_child_count(form);
        for (size_t i = 0; i < children; ++i) add(tilly_form_child(form, i));
    };
    for (size_t i = 0; i < tilly_forms_count(forms); ++i) {
        g_roots.push_back(g_flat.size());
        add(tilly_forms_at(forms, i));
    }
}

std::string text(Args args, size_t i) {
    if (i >= args.size() || !args[i].as_string())
        throw std::runtime_error("expected a string argument");
    return *args[i].as_string();
}

int64_t integer(Args args, size_t i) {
    if (i >= args.size() || !args[i].is_integer())
        throw std::runtime_error("expected an integer argument");
    return std::get<int64_t>(args[i].storage());
}

const tilly_form_t *form_at(Args args) {
    const int64_t index = integer(args, 0);
    if (index < 0 || static_cast<size_t>(index) >= g_flat.size())
        throw std::runtime_error("form index out of range");
    return g_flat[static_cast<size_t>(index)];
}

tilly_string_t span(const std::string &s) { return tilly_string_t{s.data(), s.size()}; }
tilly_string_t span(const char *s) {
    return tilly_string_t{s, s ? std::strlen(s) : 0};
}

std::string quote_lua(const std::string &text) {
    std::string out = "\"";
    for (unsigned char c : text) {
        switch (c) {
        case '\\': out += "\\\\"; break;
        case '"': out += "\\\""; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 32 || c == 127) {
                char buffer[8];
                std::snprintf(buffer, sizeof(buffer), "\\%03u", c);
                out += buffer;
            } else {
                out += static_cast<char>(c);
            }
        }
    }
    out += '"';
    return out;
}

/* The registry handler for library directives.  The rewritten engine invokes
 * the host library itself; the descriptor exists so the SDK is the single
 * authority on which names are legal.  A direct call is refused rather than
 * silently doing nothing. */
tilly_status_t library_handler(tilly_executor_t *, tilly_call_t *, tilly_value_t *out) {
    if (out) *out = tilly_value_nil();
    return TILLY_UNSUPPORTED;
}

// User-declared Meta names belong to this execution, not to the reusable SDK.
struct MetaDirectives {
    tilly_directive_t *registry;
    std::vector<std::string> registered;

    ~MetaDirectives() {
        for (const auto &name : registered)
            tilly_directive_unregister(registry, span("Meta"), span(name));
    }

    void install(std::string_view names) {
        while (!names.empty()) {
            const size_t comma = names.find(',');
            const std::string name(names.substr(0, comma));
            if (!tilly_directive_lookup(registry, span("Meta"), span(name))) {
                registered.push_back(name);
                tilly_directive_desc_t desc{};
                desc.struct_size = sizeof(desc);
                desc.name_space = span("Meta");
                desc.name = span(name);
                desc.invoke = library_handler;
                if (tilly_directive_register(registry, &desc) != TILLY_OK) {
                    registered.pop_back();
                    throw std::runtime_error("cannot register Meta:" + name);
                }
            }
            if (comma == std::string_view::npos) break;
            names.remove_prefix(comma + 1);
        }
    }
};

void register_callback(ccamr::State &state, const char *name, ccamr::NativeFn fn) {
    state.register_function(name, std::move(fn));
}

} // namespace

extern "C" {

tilly_executor_t *tilly_executor_create(const tilly_executor_config_t *config) {
    if (!config || config->struct_size < sizeof(tilly_executor_config_t)) return nullptr;
    std::unique_ptr<tilly_executor_t> executor(new tilly_executor_t());
    executor->diagnostics = config->diagnostics;
    if (!executor->diagnostics) {
        executor->diagnostics = tilly_diagnostics_create();
        if (!executor->diagnostics) return nullptr;
        executor->owns_diagnostics = true;
    }
    executor->loader = config->loader;
    executor->directives = config->directives;
    executor->intrinsics = config->intrinsics;
    if (config->engine.size) executor->engine.assign(config->engine.data, config->engine.size);
    if (executor->engine.empty()) executor->engine = tilly_engine_source;
    if (config->library_bundle.size)
        executor->library_bundle.assign(config->library_bundle.data, config->library_bundle.size);
    if (config->manifest_json.size)
        executor->manifest_json.assign(config->manifest_json.data, config->manifest_json.size);
    if (config->preludes.size)
        executor->preludes.assign(config->preludes.data, config->preludes.size);
    else if (config->loader)
        executor->preludes = tilly_detail::copy(tilly_loader_preludes(config->loader));
    executor->sink = config->output;
    executor->sink_user = config->output ? config->output->user : nullptr;
    executor->host = config->host;
    if (config->max_forms) executor->max_forms = config->max_forms;
    if (config->max_call_depth) executor->max_call_depth = config->max_call_depth;
    if (config->max_output_bytes) executor->max_output_bytes = config->max_output_bytes;
    if (config->max_value_bytes) executor->max_value_bytes = config->max_value_bytes;
    executor->globals.reset(tilly_environ_create(executor->diagnostics));
    if (!executor->globals) {
        if (executor->owns_diagnostics) tilly_diagnostics_destroy(executor->diagnostics);
        return nullptr;
    }
    return executor.release();
}

void tilly_executor_destroy(tilly_executor_t *executor) {
    if (!executor) return;
    if (executor->host_state) {
        /* host.cpp owns the concrete type; deleting through this hook keeps the
         * SDK header free of host types. */
        tilly_host_release(executor->host_state);
        executor->host_state = nullptr;
    }
    if (executor->globals) {
        tilly_environ_destroy(executor->globals.release());
    }
    if (executor->owns_diagnostics) tilly_diagnostics_destroy(executor->diagnostics);
    delete executor;
}

tilly_diagnostics_t *tilly_executor_diagnostics(const tilly_executor_t *executor) {
    return executor ? executor->diagnostics : nullptr;
}
tilly_environ_t *tilly_executor_globals(tilly_executor_t *executor) {
    return executor ? executor->globals.get() : nullptr;
}
tilly_directive_t *tilly_executor_directives(const tilly_executor_t *executor) {
    return executor ? executor->directives : nullptr;
}
tilly_intrin_t *tilly_executor_intrinsics(const tilly_executor_t *executor) {
    return executor ? executor->intrinsics : nullptr;
}
tilly_loader_t *tilly_executor_loader(const tilly_executor_t *executor) {
    return executor ? executor->loader : nullptr;
}
void *tilly_executor_host(const tilly_executor_t *executor) {
    return executor ? executor->host : nullptr;
}
tilly_executor_mode_t tilly_executor_mode(const tilly_executor_t *executor) {
    return executor ? executor->mode : TILLY_MODE_CHECK;
}

tilly_status_t tilly_executor_emit(tilly_executor_t *executor, tilly_string_t chunk) {
    if (!executor) return TILLY_INVALID_ARGUMENT;
    if (executor->output.size() + chunk.size > executor->max_output_bytes) {
        return tilly_detail::fail(executor->diagnostics, "tilly.executor.output",
                                  TILLY_STRING("output budget exceeded"), TILLY_LIMIT);
    }
    executor->output.append(chunk.data ? chunk.data : "", chunk.size);
    if (executor->sink && executor->sink->write) {
        if (executor->sink->write(executor->sink_user, chunk) != TILLY_OK) {
            return TILLY_FAIL;
        }
    }
    return TILLY_OK;
}

tilly_string_t tilly_executor_output(const tilly_executor_t *executor) {
    if (!executor) return TILLY_STRING_EMPTY;
    return span(executor->output);
}
void tilly_executor_clear_output(tilly_executor_t *executor) {
    if (executor) executor->output.clear();
}
int tilly_executor_exit_code(const tilly_executor_t *executor) {
    return executor ? executor->exit_code : 1;
}
void tilly_executor_set_exit_code(tilly_executor_t *executor, int code) {
    if (executor) executor->exit_code = code;
}

tilly_status_t tilly_executor_get_global(const tilly_executor_t *executor, const char *name,
                                         tilly_value_t *out) {
    if (!executor || !name || !out) return TILLY_INVALID_ARGUMENT;
    return tilly_environ_lookup(executor->globals.get(), span(name), out);
}
tilly_status_t tilly_executor_set_global(tilly_executor_t *executor, const char *name,
                                         const tilly_value_t *value) {
    if (!executor || !name || !value) return TILLY_INVALID_ARGUMENT;
    return tilly_environ_define(executor->globals.get(), span(name), value,
                                TILLY_BINDING_DEFAULT, nullptr);
}

size_t tilly_executor_form_count(const tilly_executor_t *executor) {
    return executor ? executor->form_count : 0;
}
size_t tilly_executor_call_count(const tilly_executor_t *executor) {
    return executor ? executor->call_count : 0;
}

tilly_status_t tilly_executor_dispatch(tilly_executor_t *executor,
                                       const tilly_directive_desc_t *descriptor,
                                       tilly_call_t *call, tilly_value_t *out) {
    if (!executor || !descriptor || !call || !out) return TILLY_INVALID_ARGUMENT;
    if (tilly_directive_validate(descriptor, call, executor->diagnostics) != TILLY_OK)
        return TILLY_REJECT;
    if (!descriptor->invoke) return TILLY_UNSUPPORTED;
    ++executor->call_count;
    return descriptor->invoke(executor, call, out);
}

tilly_status_t tilly_executor_run(tilly_executor_t *executor, const tilly_forms_t *forms,
                                  const tilly_run_options_t *options) {
    if (!executor || !forms) return TILLY_INVALID_ARGUMENT;
    if (g_executor) return tilly_detail::fail(executor->diagnostics, "tilly.executor.reentry",
        TILLY_STRING("recursive Tilly execution is not supported"), TILLY_REJECT);
    struct RunCleanup {
        ~RunCleanup() { g_executor = nullptr; g_flat.clear(); g_roots.clear(); g_ids.clear(); }
    } cleanup;
    const tilly_run_options_t defaults{sizeof(tilly_run_options_t), TILLY_MODE_CHECK,
                                       nullptr, nullptr, 0, nullptr};
    const tilly_run_options_t *run = options ? options : &defaults;
    executor->mode = run->mode;
    executor->form_count = tilly_forms_count(forms);
    if (executor->form_count > executor->max_forms) {
        return tilly_detail::fail(executor->diagnostics, "tilly.executor.forms",
                                  TILLY_STRING("form budget exceeded"), TILLY_LIMIT);
    }
    flatten(forms);

    if (run->input_count && !run->inputs) return TILLY_INVALID_ARGUMENT;
    tilly_meta::State meta(*run, forms->source_name, executor->max_value_bytes);
    size_t root = 0;
    for (size_t i = 0; i < g_flat.size(); ++i) {
        const auto *form = g_flat[i];
        const bool top_level = root < g_roots.size() && g_roots[root] == i;
        if (top_level) ++root;
        if (form->head != "%meta") continue;
        try {
            if (!top_level) throw std::runtime_error("meta declarations must be top-level");
            meta.declare(form->payload);
        } catch (const std::exception &error) {
            const uint32_t offset = static_cast<uint32_t>(std::min(form->offset, size_t(UINT32_MAX)));
            tilly_diagnostics_error(executor->diagnostics, "tilly.meta.declaration",
                                    tilly_span_t{offset, offset}, "%s", error.what());
            executor->exit_code = 1;
            return TILLY_REJECT;
        }
    }

    std::string chunk;
    if (executor->loader) {
        tilly_owned_string_t rendered{};
        const size_t manifest_size = executor->manifest_json.size();
        if (tilly_loader_render_lua(
                executor->loader,
                tilly_string_t{executor->manifest_json.data(), manifest_size},
                &rendered) != TILLY_OK) {
            return TILLY_REJECT;
        }
        chunk.append(rendered.data ? rendered.data : "", rendered.size);
        tilly_owned_string_destroy(&rendered);
    } else {
        chunk += "local modules = {}\n";
        chunk += "local preludes = " + quote_lua(executor->preludes) + "\n";
        chunk += "local manifest_json = " + quote_lua(executor->manifest_json) + "\n";
        if (!executor->library_bundle.empty()) chunk += executor->library_bundle + "\n";
    }
    chunk += "local mode = " + quote_lua(run->mode == TILLY_MODE_RUN      ? "run"
                                          : run->mode == TILLY_MODE_CHECK ? "check"
                                          : run->mode == TILLY_MODE_INSPECT ? "inspect"
                                                                            : "daemon") +
             "\n";
    chunk += "local proc = " + (run->procedure ? quote_lua(run->procedure) : "nil") + "\n";
    chunk += "local inputs = {";
    for (size_t i = 0; i < run->input_count; ++i)
        chunk += quote_lua(run->inputs[i] ? run->inputs[i] : "") + ",";
    chunk += "}\n";
    chunk += "local daemon_log = " +
             quote_lua(run->daemon_log ? run->daemon_log : "") + "\n";
    chunk += g_embedded ? "local embedded = true\n" : "local embedded = false\n";
    chunk += TILLY_WITH_KERNCC ? "local have_kerncc = true\n" : "local have_kerncc = false\n";
    chunk += executor->engine;
    if (chunk.empty() || chunk.back() != '\n') chunk.push_back('\n');

    /* Tilly programs are long sequences of library calls; the engine and the
     * Markdown example both exceed CCAMR's conservative default instruction
     * budget.  The SDK's own form/output budgets bound the interesting work. */
    ccamr::StateOptions state_options;
    state_options.limits.instructions = 200000000;
    state_options.limits.stack = 16384;
    state_options.limits.locals = 16384;
    state_options.heap_budget = 256u * 1024u * 1024u;
    ccamr::State state(state_options);
    register_system(state);
    if (g_embedded) {
        register_callback(state, "tilly_embed_call", [](ccamr::State& state, Args args, ccamr::Span) {
            if (!g_embedded || args.empty()) throw std::runtime_error("missing embedded host operation");
            return g_embedded->invoke(state, text(args, 0), args.subspan(1));
        });
        register_callback(state, "tilly_embed_result", [](ccamr::State& state, Args args, ccamr::Span) {
            if (!g_embedded || args.size() != 1) throw std::runtime_error("invalid embedded result");
            g_embedded->result(state, args[0]);
            return Value();
        });
    }

    register_callback(state, "tilly_meta_names", [](ccamr::State &, Args, ccamr::Span) {
        return Value(tilly_meta::active().names());
    });
    register_callback(state, "tilly_meta_start", [](ccamr::State &, Args, ccamr::Span) {
        tilly_meta::active().start();
        return Value();
    });
    register_callback(state, "tilly_meta_value", [](ccamr::State &, Args args, ccamr::Span) {
        return tilly_meta::active().value(text(args, 0), args.size() > 1 ? args[1] : Value());
    });
    register_web(state, run->mode == TILLY_MODE_DAEMON ? run->daemon_log : nullptr);
    tilly_host::install(state, executor);
    g_executor = executor;

    register_callback(state, "tilly_form_count", [](ccamr::State &, Args, ccamr::Span) {
        return Value(static_cast<int64_t>(g_roots.size()));
    });
    register_callback(state, "tilly_form_root", [](ccamr::State &, Args args, ccamr::Span) {
        const int64_t index = integer(args, 0);
        if (index < 0 || static_cast<size_t>(index) >= g_roots.size())
            throw std::runtime_error("root form index out of range");
        return Value(static_cast<int64_t>(g_roots[static_cast<size_t>(index)]));
    });
    register_callback(state, "tilly_form_head", [](ccamr::State &, Args args, ccamr::Span) {
        return Value(std::string(tilly_detail::as_view(tilly_form_head(form_at(args)))));
    });
    register_callback(state, "tilly_form_args", [](ccamr::State &, Args args, ccamr::Span) {
        return Value(std::string(tilly_detail::as_view(tilly_form_arguments(form_at(args)))));
    });
    register_callback(state, "tilly_form_raw", [](ccamr::State &, Args args, ccamr::Span) {
        return Value(std::string(tilly_detail::as_view(tilly_form_payload(form_at(args)))));
    });
    register_callback(state, "tilly_form_offset", [](ccamr::State &, Args args, ccamr::Span) {
        return Value(static_cast<int64_t>(tilly_form_offset(form_at(args))));
    });
    register_callback(state, "tilly_form_child_count",
                      [](ccamr::State &, Args args, ccamr::Span) {
                          return Value(static_cast<int64_t>(
                              tilly_form_child_count(form_at(args))));
                      });
    register_callback(state, "tilly_form_child", [](ccamr::State &, Args args, ccamr::Span) {
        const auto *parent = form_at(args);
        const int64_t index = integer(args, 1);
        const auto *child = tilly_form_child(parent, static_cast<size_t>(index));
        if (!child) throw std::runtime_error("form child out of range");
        return Value(static_cast<int64_t>(g_ids.at(child)));
    });
    register_callback(state, "tilly_emit", [](ccamr::State &, Args args, ccamr::Span) {
        tilly_executor_emit(g_executor, span(text(args, 0)));
        return Value();
    });
    register_callback(state, "tilly_diag", [](ccamr::State &, Args args, ccamr::Span) {
        const std::string code = text(args, 0);
        const std::string message = text(args, 1);
        const int64_t offset = args.size() > 2 ? integer(args, 2) : 0;
        tilly_span_t where{};
        where.begin = where.end = static_cast<uint32_t>(offset);
        tilly_diagnostics_error(tilly_executor_diagnostics(g_executor), code.c_str(), where,
                                "%s", message.c_str());
        return Value();
    });
    register_callback(state, "tilly_import", [](ccamr::State &, Args args, ccamr::Span) {
        const std::string alias = text(args, 0);
        const std::string path = text(args, 1);
        if (tilly_loader_bind(tilly_executor_loader(g_executor), span(alias), span(path)) !=
            TILLY_OK)
            return Value(false);
        return Value(true);
    });
    register_callback(state, "tilly_resolve", [](ccamr::State &, Args args, ccamr::Span) {
        const std::string alias = text(args, 0);
        const tilly_string_t path =
            tilly_loader_resolve(tilly_executor_loader(g_executor), span(alias));
        return Value(std::string(tilly_detail::as_view(path)));
    });
    register_callback(state, "tilly_prelude_bind", [](ccamr::State &, Args, ccamr::Span) {
        return Value(static_cast<int64_t>(tilly_loader_bind_prelude_defaults(
            tilly_executor_loader(g_executor))));
    });
    register_callback(state, "tilly_directive_present",
                      [](ccamr::State &, Args args, ccamr::Span) {
                          const std::string ns = text(args, 0);
                          const std::string op = text(args, 1);
                          return Value(tilly_directive_lookup(
                                           tilly_executor_directives(g_executor), span(ns),
                                           span(op)) != nullptr);
                      });
    register_callback(state, "tilly_directive_register_ops",
                      [](ccamr::State &, Args args, ccamr::Span) {
                          const std::string ns = text(args, 0);
                          const std::string ops = text(args, 1);
                          size_t start = 0;
                          while (start <= ops.size()) {
                              const size_t comma = ops.find(',', start);
                              const size_t end = comma == std::string::npos ? ops.size() : comma;
                              std::string op = ops.substr(start, end - start);
                              const size_t first = op.find_first_not_of(" \t");
                              const size_t last = op.find_last_not_of(" \t");
                              if (first != std::string::npos) {
                                  op = op.substr(first, last - first + 1);
                                  if (tilly_directive_lookup(
                                          tilly_executor_directives(g_executor),
                                          span(ns), span(op)) != nullptr) {
                                      if (comma == std::string::npos) break;
                                      start = comma + 1;
                                      continue;
                                  }
                                  tilly_directive_desc_t desc{};
                                  desc.struct_size = sizeof(desc);
                                  desc.name_space = span(ns);
                                  desc.name = span(op);
                                  desc.invoke = library_handler;
                                  tilly_directive_register(
                                      tilly_executor_directives(g_executor), &desc);
                              }
                              if (comma == std::string::npos) break;
                              start = comma + 1;
                          }
                          return Value();
                      });

    try {
        tilly_meta::Active activation(meta);
        // Kernel imports are execution-local. Check and inspect still project
        // headers with KernCC, but do not build or load native libraries.
#if TILLY_WITH_KERNCC
        tilly_kerncc::Session kernels(state,
            run->mode == TILLY_MODE_CHECK || run->mode == TILLY_MODE_INSPECT);
#endif
        MetaDirectives meta_directives{tilly_executor_directives(executor), {}};
        if (meta_directives.registry) meta_directives.install(meta.names());
        Value result = ccamr::run(state, chunk);
        g_executor = nullptr;
        if (result.as_string()) {
            const std::string &out = *result.as_string();
            if (!out.empty()) {
                const tilly_status_t status = tilly_executor_emit(executor, span(out));
                if (status != TILLY_OK) return status;
            }
        }
        return TILLY_OK;
    } catch (const std::exception &error) {
        g_executor = nullptr;
        tilly_diagnostics_error(executor->diagnostics, "tilly.executor.run", tilly_span_t{},
                                "%s", error.what());
        executor->exit_code = 1;
        return TILLY_REJECT;
    }
}

} // extern "C"

namespace tilly {
tilly_status_t run_embedded(std::string_view source, EmbeddedHost& host, std::string& diagnostic) {
    diagnostic.clear();
    if (g_executor || g_embedded) { diagnostic = "recursive Tilly execution is not supported"; return TILLY_REJECT; }
    if (source.size() > 1024u * 1024u) { diagnostic = "embedded source limit exceeded"; return TILLY_LIMIT; }
    if (source.find('\0') != source.npos) { diagnostic = "NUL in embedded source"; return TILLY_INVALID_ARGUMENT; }
    struct Reset { ~Reset() { g_embedded = nullptr; } } reset;
    g_embedded = &host;
    try {
        std::string body(source);
        auto manifest = extract_manifest(body);
        if (manifest.empty()) throw std::runtime_error("embedded Tilly requires a Program manifest");
        auto metadata = validate_manifest(manifest);
        if (metadata.sandbox_requested) throw std::runtime_error("embedded Tilly cannot supply a declared sandbox");
        tilly_sdk_config_t config{}; config.struct_size = sizeof(config);
        config.manifest_json = metadata.json.c_str();
        config.preludes = TILLY_PRELUDES;
        std::unique_ptr<tilly_sdk_t, decltype(&tilly_sdk_destroy)> sdk(tilly_sdk_create(&config), tilly_sdk_destroy);
        if (!sdk) { diagnostic = "cannot create Tilly SDK"; return TILLY_OUT_OF_MEMORY; }
        tilly_run_options_t options{}; options.struct_size = sizeof(options); options.mode = TILLY_MODE_RUN;
        auto status = tilly_sdk_run_source(sdk.get(), {body.data(), body.size()}, "<embedded>", &options);
        if (status != TILLY_OK) {
            tilly_owned_string_t message{};
            if (tilly_sdk_render_diagnostics(sdk.get(), &message) == TILLY_OK) {
                diagnostic.assign(message.data ? message.data : "", message.size);
                tilly_owned_string_destroy(&message);
            }
            if (diagnostic.empty()) diagnostic = tilly_status_name(status);
        }
        return status;
    } catch (const std::bad_alloc&) { diagnostic = "out of memory"; return TILLY_OUT_OF_MEMORY; }
      catch (const std::exception& e) { diagnostic = e.what(); return TILLY_REJECT; }
}
}
