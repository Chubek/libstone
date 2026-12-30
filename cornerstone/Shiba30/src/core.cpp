#include "internal.hpp"
#include "shiba30_features.h"
#include "shiba30_plugin.h"
#include "shiba30_shard.h"
#include <cstring>
#include <charconv>
#if SHIBA30_ENABLE_NATIVE_PLUGINS
#include <dynload.hpp>
#endif
#include <type_traits>

#if SHIBA30_ENABLE_NATIVE_PLUGINS
struct Shard {
    tdyn::Library library;
    vector<sh_shard_pass_v1> passes;
};
#endif

namespace {
#if SHIBA30_ENABLE_NATIVE_PLUGINS
constexpr sh_shard_host_v1 shardHost{
    SH_SHARD_ABI_VERSION, sizeof(sh_shard_host_v1), sh_fail, sh_source, sh_location,
    sh_pragma_count, sh_pragma_at, sh_count, sh_root, sh_get, sh_walk, sh_add,
    sh_set_root, sh_rewrite, sh_replace, sh_clear_ir, sh_emit, sh_connect,
    sh_instruction_count, sh_instruction_at, sh_edge_count, sh_edge_at, sh_reachable
};

int runShardPass(sh_context *c, void *data) {
    auto &pass = *static_cast<const sh_shard_pass_v1 *>(data);
    return pass.run(c, &shardHost) == 1;
}
#endif

// C callers can pass values outside a C++ enum's range.
template <class E> bool inRange(const E &value, E first, E last) {
    std::underlying_type_t<E> raw;
    std::memcpy(&raw, &value, sizeof raw);
    return raw >= first && raw <= last;
}
bool valid(const sh_tree &t) {
    return inRange(t, SH_AST, SH_CST);
}
struct CallbackScope {
    sh_context &context;
    bool wasRunning;
    explicit CallbackScope(const sh_context &c)
        : context(const_cast<sh_context &>(c)), wasRunning(std::exchange(context.running, true)) {}
    ~CallbackScope() { context.running = wasRunning; }
};
template <class F> int configure(sh_context *c, F f) {
    return c && c->protect([&] {
        require(!c->running, "configuration locked during compilation or callbacks");
        c->error.clear();
        f();
    });
}
struct Buffer {
    string data;
    bool ok = true;
    size_t cap = limit;
    static int write(void *opaque, const void *p, size_t n) noexcept {
        if (!opaque) return 0;
        auto &b = *static_cast<Buffer *>(opaque);
        if (!b.ok || (!p && n) || b.data.size() > b.cap || n > b.cap - b.data.size()) return b.ok = false;
        try {
            if (n) b.data.append(static_cast<const char *>(p), n);
            return 1;
        } catch (...) {
            return b.ok = false;
        }
    }
};
struct EventCallback {
    sh_event fn;
    void *user;
    static int invoke(void *opaque, const char *name, const char *value, size_t depth) noexcept {
        auto &callback = *static_cast<EventCallback *>(opaque);
        try {
            return callback.fn(callback.user, name, value, depth);
        } catch (...) {
            return 0;
        }
    }
};
Node copyNode(const sh_context &c, const sh_tree &t, const sh_node *p) {
    require(valid(t) && p && p->kind && *p->kind && p->begin <= p->end &&
                p->end <= c.source.size() && p->count <= c.trees[t].nodes.size() &&
                (!p->count || p->children),
            "invalid node");
    Node node{p->kind, p->text ? p->text : "", p->begin, p->end, {}};
    for (size_t j = 0; j < p->count; ++j) {
        auto id = p->children[j];
        require(id < c.trees[t].nodes.size(), "invalid child");
        node.children.push_back(id);
    }
    return node;
}
template <class F> void traverse(const Tree &tree, F fn, bool post = false) {
    struct Frame {
        sh_id id;
        size_t index;
    };
    require(tree.root < tree.nodes.size(), "missing tree root");
    vector<bool> seen(tree.nodes.size());
    vector<Frame> stack{{tree.root, 0}};
    while (!stack.empty()) {
        auto &f = stack.back();
        const auto &n = tree.nodes.at(f.id);
        if (!f.index) {
            // A visitor can add nodes and link them with sh_replace.
            if (f.id >= seen.size()) seen.resize(tree.nodes.size());
            require(!seen[f.id], "cyclic tree or shared child");
            seen[f.id] = true;
            if (!post) fn(f.id, n, stack.size() - 1);
        }
        if (f.index >= n.children.size()) {
            if (post) fn(f.id, n, stack.size() - 1);
            stack.pop_back();
        } else {
            auto child = n.children[f.index++];
            stack.push_back({child, 0});
        }
    }
}
} // namespace
sh_context *sh_new() {
    try {
        auto c = std::make_unique<sh_context>();
        if (!sh_has_capability("language.c23")) {
            c->language = "none";
            c->preparer = "identity";
            c->semanticProvider = "none";
        }
        if (sh_has_capability("script.lua"))
            c->hooks[{SH_BLOCK, "Lua"}] = {nullptr, nullptr, "lua", ""};
        if (sh_has_capability("script.tcl"))
            c->hooks[{SH_BLOCK, "Tcl"}] = {nullptr, nullptr, "tcl", ""};
        return c.release();
    } catch (...) {
        return nullptr;
    }
}
void sh_free(sh_context *c) {
    if (c && !c->running) delete c;
}
const char *sh_error(const sh_context *c) {
    return c ? c->error.c_str() : "null context";
}
int sh_fail(sh_context *c, const char *msg) {
    if (c && !c->diagnostics.notifying()) c->protect([&] { c->error = msg && *msg ? msg : "callback failed"; });
    return 0;
}
int sh_include(sh_context *c, const char *p) {
    return configure(c, [&] {
        require(p && *p, "missing include directory");
        c->includes.emplace_back(p);
    });
}
int sh_define(sh_context *c, const char *d) {
    return configure(c, [&] {
        require(d && *d, "missing definition");
        c->defines.emplace_back(d);
    });
}
int sh_set_c_standard(sh_context *c, unsigned version) {
    return configure(c,[&]{ require(version==201112 || version==202311, "unsupported C standard"); c->cStandard=version; });
}
int sh_register(sh_context *c, sh_hook hook, const char *name, sh_handler fn, void *user) {
    return configure(c, [&] {
        require(inRange(hook, SH_DIRECTIVE, SH_LEXER) && name && *name && fn, "invalid hook");
        CallbackScope locked(*c);
        c->hooks[{hook, name}] = {fn, user, {}, {}};
    });
}
int sh_load_pragma(sh_context *c, const char *name, const char *path) {
#if SHIBA30_ENABLE_NATIVE_PLUGINS
    return configure(c, [&] {
        require(sh_policy_allows(c, SH_ALLOW_NATIVE), "native plugins denied by trust policy");
        require(name && *name && path && *path, "missing pragma name or library path");
        CallbackScope locked(*c);
        auto library = std::make_shared<tdyn::Library>(tdyn::Library::open(path));
        auto handler = library->symbol<sh_handler>(SH_PRAGMA_SYMBOL);
        require(handler != nullptr, "null pragma entry point");
        c->hooks.insert_or_assign({SH_PRAGMA, name},
                                  Handler{handler, nullptr, {}, {}, std::move(library)});
    });
#else
    (void)name; (void)path;
    return sh_fail(c, "native plugins unavailable in this build");
#endif
}
int sh_script_hook(sh_context *c, sh_hook hook, const char *name, const char *engine,
                   const char *script) {
    return configure(c, [&] {
        require((inRange(hook, SH_DIRECTIVE, SH_SINK) || hook == SH_PREPARE || hook == SH_LEXER) && name && *name && engine && script &&
                    (string_view(engine) == "lua" || string_view(engine) == "tcl"),
                "invalid script hook");
        require(sh_policy_allows(c, SH_ALLOW_SCRIPTS), "scripts denied by trust policy");
        require(sh_has_capability(string_view(engine) == "lua" ? "script.lua" : "script.tcl"),
                "script engine unavailable in this build");
        CallbackScope locked(*c);
        c->hooks[{hook, name}] = {nullptr, nullptr, engine, script};
    });
}
int sh_lua_plugin(sh_context *c, const char *name, const char *path) {
    return configure(c, [&] {
        require(sh_policy_allows(c, SH_ALLOW_NATIVE | SH_ALLOW_SCRIPTS), "Lua native plugins denied by trust policy");
        require(sh_has_capability("native.plugins") && sh_has_capability("script.lua"),
                "Lua native plugins unavailable in this build");
        require(name && *name && path && *path, "invalid Lua plugin");
        c->luaPlugins.insert_or_assign(name, path);
    });
}
int sh_add_pass(sh_context *c, sh_phase phase, sh_pass pass, void *user) {
    return configure(c, [&] {
        require(inRange(phase, SH_ANALYZE, SH_DESUGAR) && pass, "invalid pass");
        c->passes[phase].emplace_back(pass, user);
    });
}
int sh_load_shard(sh_context *c, const char *path) {
#if SHIBA30_ENABLE_NATIVE_PLUGINS
    return configure(c, [&] {
        require(sh_policy_allows(c, SH_ALLOW_NATIVE), "native plugins denied by trust policy");
        require(path && *path, "missing shard library path");
        CallbackScope locked(*c);
        auto library = tdyn::Library::open(path);
        auto entry = library.symbol<sh_shard_entry_v1>(SH_SHARD_SYMBOL);
        require(entry != nullptr, "null shard entry point");
        const auto *dispatch = entry();
        require(dispatch && dispatch->version == SH_SHARD_ABI_VERSION &&
                    dispatch->size >= sizeof(sh_shard_dispatch_v1),
                "incompatible Shiba30 shard dispatch table");
        require(dispatch->name && *dispatch->name, "missing shard name");
        string name = dispatch->name;
        require(!c->shards.contains(name), "shard already loaded: " + name);
        require(dispatch->passes && dispatch->pass_count, "shard has no passes: " + name);

        auto shard = std::make_shared<Shard>();
        shard->library = std::move(library);
        auto passes = c->passes;
        for (size_t i = 0; i < dispatch->pass_count; ++i) {
            const auto &pass = dispatch->passes[i];
            require(inRange(pass.phase, SH_ANALYZE, SH_DESUGAR) && pass.run,
                    "invalid pass in shard: " + name);
            shard->passes.push_back(pass);
        }
        for (auto &pass : shard->passes)
            passes[pass.phase].emplace_back(runShardPass, &pass);
        c->shards.emplace(std::move(name), std::move(shard));
        c->passes.swap(passes);
    });
#else
    (void)path;
    return sh_fail(c, "native plugins unavailable in this build");
#endif
}
int sh_set_pipeline(sh_context *c, const char *s) {
    return configure(c, [&] { c->pipeline = s ? s : ""; });
}
int sh_set_language(sh_context *c, const char *s) {
    return configure(c, [&] {
        require(s && *s, "missing language");
        require(string_view(s) != "c23" || sh_has_capability("language.c23"),
                "C23 frontend unavailable in this build");
        c->language = s; c->invalidateSemantics();
    });
}
const char *sh_language_selected(const sh_context *c) { return c ? c->language.c_str() : nullptr; }
int sh_set_preparer(sh_context *c, const char *name) {
    return configure(c, [&] {
        require(name && *name, "missing preparation provider");
        require(string_view(name) != "c23" || sh_has_capability("language.c23"),
                "C23 preprocessor unavailable in this build");
        require(string_view(name) == "identity" || string_view(name) == "c23" ||
                c->hooks.contains({SH_PREPARE, name}), "unknown preparation provider");
        c->preparer = name;
    });
}
const char *sh_preparer_selected(const sh_context *c) { return c ? c->preparer.c_str() : nullptr; }
int sh_scripts_allowed(const sh_context *c) { return c && !c->no_scripts; }
int sh_prepare_map(sh_context *c, size_t begin, size_t end, size_t original) {
    return c && c->protect([&] {
        require(c->preparing, "preparation map must be published during a preparing callback");
        require(begin < end && end <= limit && original <= c->original.size() &&
                    end - begin <= c->original.size() - original, "invalid preparation mapping bounds");
        require(c->preparedMappings.empty() || begin >= c->preparedMappings.back().end,
                "preparation mappings must be ordered and nonoverlapping");
        require(c->preparedMappings.size() < 2000000, "preparation mapping limit exceeded");
        c->preparedMappings.push_back({begin,end,original});
    });
}
int sh_set_semantic_analysis(sh_context *c, int enabled) {
    return configure(c, [&] { c->semanticAnalysis = enabled != 0; c->invalidateSemantics(); });
}
int sh_set_streams(sh_context *c, sh_write out, void *out_user, sh_write err, void *err_user) {
    return configure(c, [&] {
        c->stdoutWriter = out;
        c->stdoutUser = out_user;
        c->stderrWriter = err;
        c->stderrUser = err_user;
    });
}
int sh_atx(sh_context *c, sh_slot slot, const char *label, const char *ebnf) {
    if (!inRange(slot, SH_DECLARATION, SH_PRIMARY)) return sh_fail(c, "invalid ATX contract");
    sh_atx_spec spec{slot, label, ebnf, nullptr, 0, 0};
    return sh_atx_register(c, &spec);
}
int sh_atx_register(sh_context *c, const sh_atx_spec *spec) {
    return configure(c, [&] {
        require(spec && inRange(spec->slot, SH_DECLARATION, SH_PRIMARY), "invalid ATX contract");
        register_atx(*c, *spec);
    });
}
size_t sh_atx_count(const sh_context *c) { return c ? c->atx.size() : 0; }
int sh_atx_remove(sh_context *c, size_t index) {
    return configure(c, [&] {
        require(index < c->atx.size(), "invalid ATX index");
        c->atx.erase(c->atx.begin() + index);
    });
}
int sh_contract_child(sh_context *c, const char *parent, size_t index,
                      const char *kind, const char *text) {
    return configure(c, [&] {
        require(parent && *parent && (!kind || *kind) && index != SIZE_MAX,
                "invalid child contract");
        if (!kind && !text) {
            auto it = c->childContracts.find(parent);
            if (it != c->childContracts.end()) {
                it->second.erase(index);
                if (it->second.empty()) c->childContracts.erase(it);
            }
        } else {
            ChildContract rule{kind ? kind : "", text ? text : "", text != nullptr};
            c->childContracts[parent].insert_or_assign(index, std::move(rule));
        }
    });
}
int sh_validate(sh_context *c) {
    return configure(c, [&] {
        c->validate();
    });
}
int sh_parse_c(sh_context *c, const void *data, size_t size, const char *file) {
    return c && c->withTranslation([&] {
        c->setInput(data, size, file);
        c->no_scripts = true;
        c->repairRawMode = true;
        c->no_pp = true;
        c->source = c->original;
        c->stage = sh_context::prepared;
        parse_c(*c);
        c->validate();
        c->stage = sh_context::parsed;
        if (c->semanticAnalysis) c->analyzeSelected();
    });
}
int sh_contract(sh_context *c, const char *kind, size_t min, size_t max) {
    return configure(c, [&] {
        require(kind && *kind && min <= max, "invalid node contract");
        c->contracts[kind] = {min, max};
    });
}
int sh_compile(sh_context *c, const void *data, size_t size, const char *file,
               const sh_options *options) {
    return c && c->withTranslation([&] {
        sh_options opt = options ? *options : sh_options{};
        // Option strings may also point into the previous result.
        string target(opt.target ? opt.target : "ast");
        string format(opt.format ? opt.format : "json");
        string sink(opt.sink ? opt.sink : "memory");
        string path(opt.path ? opt.path : "");
        c->setInput(data, size, file);
        if (c->semanticAnalysis) {
            require(target != "source", "semantic analysis needs a parsed target");
            require(c->semanticProvider != "c23" || c->language == "c23",
                    "C23 semantic analysis requires the built-in C23 parser");
        }
        c->target = std::move(target);
        c->format = std::move(format);
        c->sink = std::move(sink);
        c->path = std::move(path);
        c->repairRawMode = false;
        c->no_pp = opt.no_preprocess;
        c->imports = opt.allow_import && sh_policy_allows(c, SH_ALLOW_IMPORTS);
        c->no_system = opt.no_system_includes || !sh_policy_allows(c, SH_ALLOW_IMPORTS);
        c->no_scripts = opt.no_scripts || !sh_policy_allows(c, SH_ALLOW_SCRIPTS);
        c->run();
    });
}
const void *sh_output(const sh_context *c, size_t *len) {
    if (len) *len = c ? c->output.size() : 0;
    return c ? c->output.data() : nullptr;
}
const char *sh_source(const sh_context *c, size_t *len) {
    if (len) *len = c ? c->source.size() : 0;
    return c ? c->source.c_str() : nullptr;
}
int sh_location(const sh_context *c, size_t offset, const char **file, size_t *line) {
    if (!c || c->stage == sh_context::idle || !file || !line || offset > c->source.size()) return 0;
    if (c->customPrepared) {
        if (auto physical = c->preparedSpan(offset, offset < c->source.size() ? offset+1 : offset)) {
            *file = c->file.c_str();
            *line = 1 + std::count(c->original.begin(), c->original.begin() + physical->first, '\n');
        } else {
            *file = c->generatedFile.c_str();
            *line = 1 + std::count(c->source.begin(), c->source.begin() + offset, '\n');
        }
        return 1;
    }
    auto it = std::upper_bound(c->origins.begin(), c->origins.end(), offset,
                               [](size_t off, const auto &loc) { return off < loc.offset; });
    if (it == c->origins.begin()) {
        *file = c->file.c_str();
        *line = 1 + std::count(c->source.begin(), c->source.begin() + offset, '\n');
    } else {
        --it;
        *file = it->name->c_str();
        *line = it->line;
    }
    return 1;
}
int sh_physical_file(const sh_context *c, size_t offset, const char **file) {
    if (!c || c->stage == sh_context::idle || !file || offset > c->source.size()) return 0;
    if (c->customPrepared) {
        *file = c->preparedSpan(offset, offset < c->source.size() ? offset+1 : offset)
                    ? c->file.c_str() : c->generatedFile.c_str();
        return 1;
    }
    auto it = std::upper_bound(c->origins.begin(), c->origins.end(), offset,
                               [](size_t off, const auto &loc) { return off < loc.offset; });
    *file = it == c->origins.begin() ? c->file.c_str() : std::prev(it)->physical->c_str();
    return 1;
}
size_t sh_included_file_count(const sh_context *c) {
    return c ? c->includedFiles.size() : 0;
}
const char *sh_included_file(const sh_context *c, size_t index) {
    return c && index < c->includedFiles.size() ? c->includedFiles[index].c_str() : nullptr;
}
int sh_source_span(const sh_context *c, size_t begin, size_t end, size_t *original_begin, size_t *original_end) {
    if (!c || !original_begin || !original_end || c->stage == sh_context::idle) return 0;
    try {
        auto span = c->originalSpan(begin,end);
        if (!span) return 0;
        *original_begin=span->first; *original_end=span->second; return 1;
    } catch (...) { return 0; }
}
size_t sh_pragma_count(const sh_context *c) {
    return c ? c->pragmas.size() : 0;
}
int sh_pragma_at(const sh_context *c, size_t i, sh_pragma *p) {
    if (!c || !p || i >= c->pragmas.size()) return 0;
    auto &v = c->pragmas[i];
    *p = {v.name.c_str(), v.arg.c_str(), v.line};
    return 1;
}
size_t sh_count(const sh_context *c, sh_tree t) {
    return c && valid(t) ? c->trees[t].nodes.size() : 0;
}
sh_id sh_root(const sh_context *c, sh_tree t) {
    return c && valid(t) ? c->trees[t].root : SH_NONE;
}
int sh_get(const sh_context *c, sh_tree t, sh_id id, sh_node *p) {
    if (!c || !valid(t) || !p || id >= c->trees[t].nodes.size()) return 0;
    *p = c->trees[t].nodes[id].view();
    return 1;
}
int sh_walk(const sh_context *c, sh_tree t, sh_visit fn, void *user) {
    if (!c || !valid(t) || !fn) return 0;
    CallbackScope active(*c);
    try {
        traverse(c->trees[t], [&](sh_id id, const Node &n, size_t depth) {
            auto v = n.view();
            require(fn(user, id, &v, depth), "walk cancelled");
        });
        return 1;
    } catch (...) {
        return 0;
    }
}
int sh_events(const sh_context *c, sh_event fn, void *user) {
    if (!c || !fn || sh_root(c, SH_AST) == SH_NONE) return 0;
    CallbackScope active(*c);
    try {
        auto xml = xml_tree(*c);
        EventCallback callback{fn, user};
        return stream_xml(xml.data(), xml.size(), EventCallback::invoke, &callback) == 1;
    } catch (...) {
        return 0;
    }
}
sh_id sh_add(sh_context *c, sh_tree t, const sh_node *n) {
    sh_id id = SH_NONE;
    if (c)
        c->protect([&] {
            require(c->pipelineAllowsAstMutation(), "pipeline artifact is not mutable AST");
            require(!c->semanticPublishing && !c->diagnostics.notifying(), "semantic/diagnostic callback cannot mutate AST");
            auto node = copyNode(*c, t, n);
            id = c->trees[t].add(std::move(node));
            if (t == SH_AST) c->invalidateSemantics();
        });
    return id;
}
int sh_set_root(sh_context *c, sh_tree t, sh_id id) {
    return c && c->protect([&] {
        require(c->pipelineAllowsAstMutation(), "pipeline artifact is not mutable AST");
        require(!c->semanticPublishing && !c->diagnostics.notifying(), "semantic/diagnostic callback cannot mutate AST");
        require(valid(t) && id < c->trees[t].nodes.size(), "invalid root");
        c->trees[t].root = id;
        if (t == SH_AST) c->invalidateSemantics();
    });
}
int sh_replace(sh_context *c, sh_id id, const sh_node *n) {
    return c && c->protect([&] {
        require(c->pipelineAllowsAstMutation(), "pipeline artifact is not mutable AST");
        require(!c->semanticPublishing && !c->diagnostics.notifying(), "semantic/diagnostic callback cannot mutate AST");
        require(id < sh_count(c, SH_AST), "invalid rewrite id");
        auto updated = copyNode(*c, SH_AST, n);
        c->trees[0].nodes[id] = std::move(updated);
        c->invalidateSemantics();
    });
}
int sh_rewrite(sh_context *c, sh_id id, const char *kind, const char *text) {
    sh_node n;
    if (!sh_get(c, SH_AST, id, &n)) return sh_fail(c, "invalid node");
    n.kind = kind;
    n.text = text;
    return sh_replace(c, id, &n);
}
int sh_clear_ir(sh_context *c) {
    if (!c) return 0;
    if (!c->pipelineAllowsIrMutation()) return sh_fail(c, "pipeline artifact is not mutable IR");
    c->ir.clear();
    c->edges.clear();
    c->invalidateIRVerification();
    return 1;
}
sh_id sh_emit(sh_context *c, const sh_instruction *p) {
    sh_id id = SH_NONE;
    if (c)
        c->protect([&] {
            require(c->pipelineAllowsIrMutation(), "pipeline artifact is not mutable IR");
            require(p && p->op && *p->op &&
                        (p->origin == SH_NONE || p->origin < sh_count(c, SH_AST)) &&
                        c->ir.size() < 2000000,
                    "invalid instruction");
            c->ir.push_back({p->op, p->text ? p->text : "", p->origin});
            c->invalidateIRVerification();
            id = c->ir.size() - 1;
        });
    return id;
}
int sh_connect(sh_context *c, const sh_edge *p) {
    return c && c->protect([&] {
        require(c->pipelineAllowsIrMutation(), "pipeline artifact is not mutable IR");
        require(p && p->from < c->ir.size() && p->to < c->ir.size() && p->relation && *p->relation,
                "invalid IR edge");
        c->edges.push_back({p->from, p->to, p->relation});
        c->invalidateIRVerification();
    });
}
size_t sh_instruction_count(const sh_context *c) {
    return c ? c->ir.size() : 0;
}
size_t sh_edge_count(const sh_context *c) {
    return c ? c->edges.size() : 0;
}
int sh_instruction_at(const sh_context *c, sh_id id, sh_instruction *p) {
    if (!p || id >= sh_instruction_count(c)) return 0;
    auto &n = c->ir[id];
    *p = {n.op.c_str(), n.text.c_str(), n.origin};
    return 1;
}
int sh_edge_at(const sh_context *c, size_t i, sh_edge *p) {
    if (!p || i >= sh_edge_count(c)) return 0;
    auto &e = c->edges[i];
    *p = {e.from, e.to, e.relation.c_str()};
    return 1;
}
int sh_reachable(const sh_context *c, sh_id a, sh_id b) {
    if (!c || a >= c->ir.size() || b >= c->ir.size()) return 0;
    try {
        vector<Ids> adj(c->ir.size());
        for (auto &e : c->edges)
            adj[e.from].push_back(e.to);
        vector<bool> seen(adj.size());
        Ids q{a};
        while (!q.empty()) {
            auto id = q.back();
            q.pop_back();
            if (id == b) return 1;
            if (seen[id]) continue;
            seen[id] = true;
            for (auto j : adj[id])
                if (!seen[j]) q.push_back(j);
        }
    } catch (...) {
    }
    return 0;
}
string sh_context::script(const string &engine, const string &program, const string &arg,
                          size_t line, string_view data) {
    sh_script_data d{logicalFile.empty() ? file.c_str() : logicalFile.c_str(),
                     source.c_str(),
                     arg.c_str(),
                     line,
                     this,
                     data.data(),
                     data.size()};
    require(sh_policy_allows(this, SH_ALLOW_SCRIPTS), "scripts denied by trust policy");
    Buffer buf;
    buf.cap = policy.output_bytes;
    char msg[1024] = {};
    auto fn = engine == "lua" ? sh_lua : sh_tcl;
    int ok = fn(program.c_str(), &d, Buffer::write, &buf, msg, sizeof msg);
    check(ok && buf.ok, engine + " extension failed: " + msg);
    return std::move(buf.data);
}
string sh_context::invoke(sh_hook hook, const string &name, const string &arg, string_view bytes,
                          size_t line) {
    auto it = hooks.find({hook, name});
    require(it != hooks.end(), "unregistered extension: " + name);
    auto &h = it->second;
    if (!h.fn) {
        require(!no_scripts, "script extensions disabled");
        return script(h.language, h.script.empty() && hook == SH_BLOCK ? string(bytes) : h.script,
                      arg, line, bytes);
    }
    require(!h.library || sh_policy_allows(this, SH_ALLOW_NATIVE),
            "native plugins denied by trust policy");
    Buffer b;
    b.cap = policy.output_bytes;
    sh_request req{name.c_str(), arg.c_str(), bytes.data(), bytes.size(), line, Buffer::write, &b};
    check(h.fn(this, &req, h.user) && b.ok, "extension failed: " + name);
    return std::move(b.data);
}
int sh_lex(sh_context *c,const char *name,sh_lex_visit visit,void *user) {
    return c && c->protect([&]{
        require(name&&*name&&visit&&c->stage>=sh_context::prepared,
                "lexer requires prepared input, name and visitor");
        // Prevent re-entry/translation invalidation while callbacks borrow
        // source text. A lexer itself must not call another lexer on this context.
        static thread_local std::vector<const sh_context*> lexing;
        require(std::find(lexing.begin(),lexing.end(),c)==lexing.end(),
                "recursive lexical provider call");
        CallbackScope locked(*c);
        lexing.push_back(c);
        struct Pop { std::vector<const sh_context*>& v; ~Pop(){v.pop_back();} } pop{lexing};
        // Do not admit an invalid provider result partially.
        auto wire=c->invoke(SH_LEXER,name,c->file,c->source,1);
        string_view remaining(wire);
        require(remaining.starts_with("SHIBA30-LEX/1\n"),"invalid lexer response header");
        remaining.remove_prefix(14);
        struct Record { string kind; size_t begin,end; };
        vector<Record> records;
        size_t previous=0;
        auto number=[](string_view text) {
            size_t value{};auto [end,ec]=std::from_chars(text.data(),text.data()+text.size(),value);
            require(ec==std::errc{}&&end==text.data()+text.size(),"invalid lexer offset");
            return value;
        };
        while(!remaining.empty()) {
            auto line_end=remaining.find('\n');
            require(line_end!=string_view::npos,"unterminated lexer record");
            auto line=remaining.substr(0,line_end);remaining.remove_prefix(line_end+1);
            auto first=line.find('\t'),last=line.rfind('\t');
            require(first!=string_view::npos&&last!=first,"malformed lexer record");
            auto kind=line.substr(0,first);
            require(!kind.empty()&&kind.size()<=256&&std::all_of(kind.begin(),kind.end(),[](unsigned char ch) {
                return (ch>='a'&&ch<='z')||(ch>='A'&&ch<='Z')||(ch>='0'&&ch<='9')||ch=='_'||ch=='.'||ch=='-';
            }),"invalid lexer token kind");
            auto begin=number(line.substr(first+1,last-first-1)),end=number(line.substr(last+1));
            require(begin>=previous&&begin<end&&end<=c->source.size(),"invalid lexer token span");
            require(records.size()<2000000,"lexer token limit");
            records.push_back({string(kind),begin,end});previous=end;
        }
        for(const auto& token:records) {
            sh_lexeme value{token.kind.c_str(),c->source.data()+token.begin,
                token.end-token.begin,token.begin,token.end};
            c->check(visit(user,&value)==1,"lexer visitor rejected token");
        }
    });
}
void sh_context::validate() {
    auto &a = trees[SH_AST];
    traverse(a, [&](sh_id, const Node &n, size_t) {
        require(n.begin <= n.end && n.end <= source.size(), "bad span: " + n.kind);
        auto fail = [&](const string &reason) {
            const char *where = file.c_str();
            size_t line = 1;
            sh_location(this, n.begin, &where, &line);
            throw std::runtime_error(string(where) + ":" + std::to_string(line) +
                                     ": contract failed: " + n.kind + ": " + reason);
        };
        if (auto it = contracts.find(n.kind); it != contracts.end()) {
            auto [min, max] = it->second;
            if (n.children.size() < min || n.children.size() > max)
                fail("expected " + std::to_string(min) + ".." + std::to_string(max) +
                     " children, got " + std::to_string(n.children.size()));
        }
        if (auto it = childContracts.find(n.kind); it != childContracts.end()) {
            for (const auto &[index, rule] : it->second) {
                auto child = [&] { return "child " + std::to_string(index); };
                if (index >= n.children.size()) fail("missing " + child());
                const auto &actual = a.nodes.at(n.children[index]);
                if (!rule.kind.empty() && actual.kind != rule.kind)
                    fail(child() + " expected kind " + rule.kind + ", got " + actual.kind);
                if (rule.checkText && actual.text != rule.text)
                    fail(child() + " expected '" + rule.text + "', got '" + actual.text + "'");
            }
        }
    });
    if (trees[SH_CST].root != SH_NONE) traverse(trees[SH_CST], [](auto, auto &, auto) {});
}
void sh_context::parse() {
    if (language == "c23")
        parse_c(*this);
    else
        invoke(SH_LANGUAGE, language, file, source);
    validate();
}
void sh_context::passesFor(sh_phase phase) {
    require(shards.empty() || sh_policy_allows(this, SH_ALLOW_NATIVE), "native shards denied by trust policy");
    for (auto [fn, user] : passes[phase]) {
        check(fn(this, user), "pipeline pass failed");
        validate();
        require(!diagnostics.has_errors(), diagnostics.last_error());
    }
}
void sh_context::desugar() {
    passesFor(SH_DESUGAR);
    checkDesugared();
}
void sh_context::checkDesugared() {
    traverse(trees[SH_AST], [&](sh_id id, const Node &n, size_t) {
        auto ext = extensionNodes.find(id);
        if (ext == extensionNodes.end()) return;
        const auto &[slot, originalKind] = ext->second;
        const auto is = [&](std::initializer_list<string_view> kinds) {
            return std::find(kinds.begin(), kinds.end(), n.kind) != kinds.end();
        };
        bool lowered = slot == SH_DECLARATION
            ? is({"declaration", "typedef", "function", "empty-declaration", "static-assert"})
            : slot == SH_STATEMENT
                ? is({"compound", "attributed", "label", "if", "switch", "while", "do", "for",
                      "return", "break", "continue", "goto", "expression-statement"})
                : is({"identifier", "number", "character", "constant", "string-literal", "group",
                      "binary", "assignment", "conditional", "unary", "cast", "compound-literal",
                      "generic", "access", "call", "subscript", "postfix"});
        auto count = n.children.size();
        if (is({"return", "expression-statement"})) lowered &= count <= 1;
        if (is({"break", "continue", "identifier", "number", "character", "constant"}))
            lowered &= count == 0;
        if (is({"unary", "group", "postfix", "goto"})) lowered &= count == 1;
        if (is({"binary", "assignment", "access", "subscript", "cast", "compound-literal",
                "while", "switch", "do"})) lowered &= count == 2;
        if (n.kind == "conditional") lowered &= count == 3;
        if (n.kind == "if") lowered &= count == 2 || count == 3;
        if (n.kind == "for") lowered &= count == 3 || count == 4;
        if (n.kind == "generic") lowered &= count >= 2;
        if (is({"call", "string-literal", "attributed", "static-assert"})) lowered &= count >= 1;
        if (lowered && originalKind != n.kind) return;
        const char *where = file.c_str();
        size_t line = 1;
        sh_location(this, n.begin, &where, &line);
        throw std::runtime_error(string(where) + ":" + std::to_string(line) +
                                 ": unlowered ATX node '" + originalKind + "' before C23 semantic analysis");
    });
}
void sh_context::adapt() {
    Ids index(trees[0].nodes.size(), SH_NONE);
    traverse(
        trees[0],
        [&](sh_id id, const Node &n, size_t) {
            index[id] = ir.size();
            ir.push_back({n.kind, n.text, id});
            for (auto child : n.children)
                edges.push_back({index[id], index[child], "operand"});
        },
        true);
    passesFor(SH_ADAPT);
}
