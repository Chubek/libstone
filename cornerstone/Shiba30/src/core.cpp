#include "internal.hpp"
#include <cstring>

namespace {
bool valid(sh_tree t) {
    return t == SH_AST || t == SH_CST;
}
template <class F> int configure(sh_context *c, F f) {
    return c && c->protect([&] {
        require(!c->running, "configuration locked during compilation");
        c->error.clear();
        f();
    });
}
struct Buffer {
    string data;
    bool ok = true;
    static int write(void *opaque, const void *p, size_t n) noexcept {
        auto &b = *static_cast<Buffer *>(opaque);
        if (!b.ok || (!p && n) || n > limit - b.data.size()) return b.ok = false;
        try {
            if (n) b.data.append(static_cast<const char *>(p), n);
            return 1;
        } catch (...) {
            return b.ok = false;
        }
    }
};
Node copyNode(const sh_context &c, sh_tree t, const sh_node *p) {
    require(p && valid(t) && p->kind && *p->kind && p->begin <= p->end &&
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
            require(!seen[f.id], "cyclic tree or shared child");
            seen[f.id] = true;
            if (!post) fn(f.id, n, stack.size() - 1);
        }
        if (f.index == n.children.size()) {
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
        c->hooks[{SH_BLOCK, "Lua"}] = {nullptr, nullptr, "lua", ""};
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
    if (c) c->protect([&] { c->error = msg ? msg : "callback failed"; });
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
int sh_register(sh_context *c, sh_hook hook, const char *name, sh_handler fn, void *user) {
    return configure(c, [&] {
        require(hook >= SH_DIRECTIVE && hook <= SH_LANGUAGE && name && *name && fn, "invalid hook");
        c->hooks[{hook, name}] = {fn, user, {}, {}};
    });
}
int sh_script_hook(sh_context *c, sh_hook hook, const char *name, const char *engine,
                   const char *script) {
    return configure(c, [&] {
        require(hook >= SH_DIRECTIVE && hook <= SH_SINK && name && *name && engine && script &&
                    (string_view(engine) == "lua" || string_view(engine) == "tcl"),
                "invalid script hook");
        c->hooks[{hook, name}] = {nullptr, nullptr, engine, script};
    });
}
int sh_add_pass(sh_context *c, sh_phase phase, sh_pass pass, void *user) {
    return configure(c, [&] {
        require(phase >= SH_ANALYZE && phase <= SH_ADAPT && pass, "invalid pass");
        c->passes[phase].emplace_back(pass, user);
    });
}
int sh_set_pipeline(sh_context *c, const char *s) {
    return configure(c, [&] { c->pipeline = s ? s : ""; });
}
int sh_set_language(sh_context *c, const char *s) {
    return configure(c, [&] {
        require(s && *s, "missing language");
        c->language = s;
    });
}
int sh_atx(sh_context *c, sh_slot slot, const char *label, const char *ebnf) {
    return configure(c, [&] { register_atx(*c, slot, label, ebnf); });
}
int sh_contract(sh_context *c, const char *kind, size_t min, size_t max) {
    return configure(c, [&] {
        require(kind && *kind && min <= max, "invalid node contract");
        c->contracts[kind] = {min, max};
    });
}
int sh_compile(sh_context *c, const void *data, size_t size, const char *file,
               const sh_options *options) {
    if (!c || c->running) return 0;
    c->running = true;
    int result = c->protect([&] {
        sh_options opt = options ? *options : sh_options{};
        bool validInput = (data || !size) && size <= limit;
        string inputBytes;
        if (validInput && size) inputBytes.assign(static_cast<const char *>(data), size);
        c->error.clear();
        c->output.clear();
        c->payload.clear();
        c->source.clear();
        c->trees[0] = Tree{};
        c->trees[1] = Tree{};
        c->ir.clear();
        c->edges.clear();
        c->pragmas.clear();
        c->origins.clear();
        c->filenames.clear();
        c->logicalFile.clear();
        require(validInput, "invalid input or exceeds 64 MiB");
        c->stage = sh_context::input;
        c->original = std::move(inputBytes);
        c->file = file ? file : "<input>";
        c->target = opt.target ? opt.target : "ast";
        c->format = opt.format ? opt.format : "json";
        c->sink = opt.sink ? opt.sink : "memory";
        c->path = opt.path ? opt.path : "";
        c->no_pp = opt.no_preprocess;
        c->imports = opt.allow_import;
        c->no_system = opt.no_system_includes;
        c->no_scripts = opt.no_scripts;
        require(c->original.find('\0') == string::npos, "NUL in source");
        c->run();
    });
    c->running = false;
    if (!result) {
        c->stage = sh_context::idle;
        c->output.clear();
    }
    return result;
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
    if (!c || !file || !line || offset > c->source.size()) return 0;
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
    if (!p || id >= sh_count(c, t)) return 0;
    *p = c->trees[t].nodes[id].view();
    return 1;
}
int sh_walk(const sh_context *c, sh_tree t, sh_visit fn, void *user) {
    if (!c || !valid(t) || !fn) return 0;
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
    try {
        auto xml = xml_tree(*c);
        return stream_xml(xml.data(), xml.size(), fn, user) == 1;
    } catch (...) {
        return 0;
    }
}
sh_id sh_add(sh_context *c, sh_tree t, const sh_node *n) {
    sh_id id = SH_NONE;
    if (c)
        c->protect([&] {
            auto node = copyNode(*c, t, n);
            id = c->trees[t].add(std::move(node));
        });
    return id;
}
int sh_set_root(sh_context *c, sh_tree t, sh_id id) {
    return c && c->protect([&] {
        require(id < sh_count(c, t), "invalid root");
        c->trees[t].root = id;
    });
}
int sh_replace(sh_context *c, sh_id id, const sh_node *n) {
    return c && c->protect([&] {
        require(id < sh_count(c, SH_AST), "invalid rewrite id");
        auto updated = copyNode(*c, SH_AST, n);
        c->trees[0].nodes[id] = std::move(updated);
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
    c->ir.clear();
    c->edges.clear();
    return 1;
}
sh_id sh_emit(sh_context *c, const sh_instruction *p) {
    sh_id id = SH_NONE;
    if (c)
        c->protect([&] {
            require(p && p->op && *p->op &&
                        (p->origin == SH_NONE || p->origin < sh_count(c, SH_AST)) &&
                        c->ir.size() < 2000000,
                    "invalid instruction");
            c->ir.push_back({p->op, p->text ? p->text : "", p->origin});
            id = c->ir.size() - 1;
        });
    return id;
}
int sh_connect(sh_context *c, const sh_edge *p) {
    return c && c->protect([&] {
        require(p && p->from < c->ir.size() && p->to < c->ir.size() && p->relation && *p->relation,
                "invalid IR edge");
        c->edges.push_back({p->from, p->to, p->relation});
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
    Buffer buf;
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
    Buffer b;
    sh_request req{name.c_str(), arg.c_str(), bytes.data(), bytes.size(), line, Buffer::write, &b};
    check(h.fn(this, &req, h.user) && b.ok, "extension failed: " + name);
    return std::move(b.data);
}
void sh_context::validate() {
    auto &a = trees[SH_AST];
    traverse(a, [&](sh_id, const Node &n, size_t) {
        require(n.begin <= n.end && n.end <= source.size(), "bad span: " + n.kind);
        if (auto it = contracts.find(n.kind); it != contracts.end()) {
            auto [min, max] = it->second;
            require(n.children.size() >= min && n.children.size() <= max,
                    "contract failed: " + n.kind);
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
    for (auto [fn, user] : passes[phase]) {
        check(fn(this, user), "pipeline pass failed");
        validate();
    }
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
