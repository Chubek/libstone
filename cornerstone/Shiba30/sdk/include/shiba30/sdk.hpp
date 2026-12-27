#pragma once
#include <shiba30.h>
#include <shiba30_semantic.h>
#include <shiba30_shard.h>
#include <exception>
#include <fstream>
#include <functional>
#include <iterator>
#include <list>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace shiba30 {
static_assert(SH_ABI_VERSION == 1, "Unsupported Shiba30 ABI");
using std::string;
using std::string_view;
using std::size_t;
struct error : std::runtime_error { using std::runtime_error::runtime_error; };
struct node {
    string kind, text;
    size_t begin = 0, end = 0;
    std::vector<sh_id> children;
};
struct location { string file; size_t line; };
struct instruction { string op, text; sh_id origin = SH_NONE; };
struct edge { sh_id from, to; string relation; };
struct rule {
    sh_slot slot;
    string label, grammar;
    string keyword{};
    int priority = 0;
    size_t max_tokens = 0;
};
struct options {
    string target = "ast", format = "json", sink = "memory", path{};
    bool no_preprocess = false, allow_import = false;
    bool no_system_includes = false, no_scripts = false;
};

namespace detail {
inline void check(sh_context* ctx, int ok, const char* fallback = "Shiba30 operation failed") {
    if (ok) return;
    auto msg = sh_error(ctx);
    throw error(msg && *msg ? msg : fallback);
}
inline node copy(const sh_node& n) {
    node result{n.kind, n.text ? n.text : "", n.begin, n.end, {}};
    if (n.count) result.children.assign(n.children, n.children + n.count);
    return result;
}
inline sh_node borrow(const node& n) {
    return {n.kind.c_str(), n.text.c_str(), n.begin, n.end, n.children.data(), n.children.size()};
}
template<class F> int protect(sh_context* ctx, F&& f) noexcept {
    try { f(); return 1; }
    catch (const std::exception& e) { return sh_fail(ctx, e.what()); }
    catch (...) { return sh_fail(ctx, "unknown C++ callback exception"); }
}
} // namespace detail

// Non-owning access for passes, custom parsers and existing C embedders.
class translation {
    sh_context* c;
public:
    explicit translation(sh_context* value) : c(value) {
        if (!c) throw error("null Shiba30 context");
    }
    sh_context* native() const noexcept { return c; }
    string source() const {
        size_t n;
        auto p = sh_source(c, &n);
        return string(p, n);
    }
    string output() const {
        size_t n;
        auto p = static_cast<const char*>(sh_output(c, &n));
        return string(p, n);
    }
    location locate(size_t offset) const {
        const char* file;
        size_t line;
        if (!sh_location(c, offset, &file, &line)) throw error("invalid source offset");
        return {file, line};
    }
    size_t count(sh_tree tree = SH_AST) const { return sh_count(c, tree); }
    sh_id root(sh_tree tree = SH_AST) const { return sh_root(c, tree); }
    node get(sh_id id, sh_tree tree = SH_AST) const {
        sh_node n{};
        if (!sh_get(c, tree, id, &n)) throw error("invalid node ID");
        return detail::copy(n);
    }
    using visitor = std::function<void(sh_id, const node&, size_t)>;
    void walk(const visitor& visit, sh_tree tree = SH_AST) const {
        struct state { const visitor& fn; std::exception_ptr failure; } args{visit, {}};
        auto thunk = [](void* user, sh_id id, const sh_node* n, size_t depth) noexcept -> int {
            auto& s = *static_cast<state*>(user);
            try { s.fn(id, detail::copy(*n), depth); return 1; }
            catch (...) { s.failure = std::current_exception(); return 0; }
        };
        int ok = sh_walk(c, tree, thunk, &args);
        if (args.failure) std::rethrow_exception(args.failure);
        detail::check(c, ok, "tree walk failed");
    }
    std::vector<sh_id> find(string_view kind, sh_tree tree = SH_AST) const {
        std::vector<sh_id> ids;
        walk([&](sh_id id, const node& n, size_t) {
            if (n.kind == kind) ids.push_back(id);
        }, tree);
        return ids;
    }
    sh_id add(const node& n, sh_tree tree = SH_AST) {
        auto view = detail::borrow(n);
        auto id = sh_add(c, tree, &view);
        detail::check(c, id != SH_NONE);
        return id;
    }
    void set_root(sh_id id, sh_tree tree = SH_AST) { detail::check(c, sh_set_root(c, tree, id)); }
    void replace(sh_id id, const node& n) {
        auto view = detail::borrow(n);
        detail::check(c, sh_replace(c, id, &view));
    }
    void rewrite(sh_id id, const string& kind, const string& text) {
        detail::check(c, sh_rewrite(c, id, kind.c_str(), text.c_str()));
    }
    void clear_ir() { detail::check(c, sh_clear_ir(c)); }
    sh_id emit(const instruction& ins) {
        sh_instruction view{ins.op.c_str(), ins.text.c_str(), ins.origin};
        auto id = sh_emit(c, &view);
        detail::check(c, id != SH_NONE);
        return id;
    }
    void connect(sh_id from, sh_id to, const string& relation) {
        sh_edge e{from, to, relation.c_str()};
        detail::check(c, sh_connect(c, &e));
    }
    bool reachable(sh_id from, sh_id to) const { return sh_reachable(c, from, to); }
    std::vector<instruction> instructions() const {
        std::vector<instruction> out;
        for (size_t i = 0; i < sh_instruction_count(c); ++i) {
            sh_instruction v{};
            if (!sh_instruction_at(c, static_cast<sh_id>(i), &v)) throw error("invalid instruction");
            out.push_back({v.op, v.text, v.origin});
        }
        return out;
    }
    std::vector<edge> edges() const {
        std::vector<edge> out;
        for (size_t i = 0; i < sh_edge_count(c); ++i) {
            sh_edge v{};
            if (!sh_edge_at(c, i, &v)) throw error("invalid edge");
            out.push_back({v.from, v.to, v.relation});
        }
        return out;
    }
};

struct request {
    string_view name, argument, data;
    size_t line;
};
using resources = std::map<string, string, std::less<>>;
class session {
public:
    using handler = std::function<string(translation, request)>;
    using pass = std::function<void(translation)>;
    using semantic_provider = std::function<sh_semantic_state(translation)>;
private:
    // The ABI retains user pointers. List addresses survive later registrations.
    string standard_out, standard_err;
    static int append(void* target, const void* data, size_t size) noexcept {
        try {
            if (size) static_cast<string*>(target)->append(static_cast<const char*>(data), size);
            return 1;
        } catch (...) { return 0; }
    }
    std::list<handler> hooks;
    std::list<pass> passes;
    std::list<semantic_provider> semantic_providers;
    std::unique_ptr<sh_context, decltype(&sh_free)> ctx{sh_new(), sh_free};
    void check(int ok) const { detail::check(native(), ok); }
    static int invoke(sh_context* c, const sh_request* r, void* user) noexcept {
        return detail::protect(c, [&] {
            auto bytes = r->size ? string_view(static_cast<const char*>(r->data), r->size) : string_view{};
            string result = (*static_cast<handler*>(user))(translation(c),
                {r->name, r->argument ? r->argument : "", bytes, r->line});
            if (!result.empty() && (!r->write || !r->write(r->writer, result.data(), result.size())))
                throw error("hook output rejected");
        });
    }
    static sh_semantic_state run_semantic(sh_context* c, void* user) noexcept {
        try { return (*static_cast<semantic_provider*>(user))(translation(c)); }
        catch (const std::exception& e) { sh_fail(c,e.what()); }
        catch (...) { sh_fail(c,"unknown semantic callback exception"); }
        return SH_SEMANTIC_INVALID;
    }
    static int execute(sh_context* c, void* user) noexcept {
        return detail::protect(c, [&] { (*static_cast<pass*>(user))(translation(c)); });
    }
    static sh_resource_status resolve(sh_context*, const sh_resource_request* r,
                                      sh_resource* out, void* user) noexcept {
        const auto& files = *static_cast<const resources*>(user);
        auto it = files.find(string_view(r->name));
        if (it == files.end()) return SH_RESOURCE_MISSING;
        *out = {it->first.c_str(), it->second.data(), it->second.size()};
        return SH_RESOURCE_FOUND;
    }
public:
    session() { if (!ctx) throw std::bad_alloc(); }
    session(const session&) = delete;
    session& operator=(const session&) = delete;
    sh_context* native() const noexcept { return ctx.get(); }
    translation current() const { return translation(native()); }
    session& capture(bool enabled = true) {
        check(sh_set_streams(native(), enabled ? append : nullptr, &standard_out,
                             enabled ? append : nullptr, &standard_err));
        return *this;
    }
    string take_stdout() { return std::exchange(standard_out, {}); }
    string take_stderr() { return std::exchange(standard_err, {}); }
    session& define(const string& s) { check(sh_define(native(), s.c_str())); return *this; }
    session& include(const string& s) { check(sh_include(native(), s.c_str())); return *this; }
    session& language(const string& s) { check(sh_set_language(native(), s.c_str())); return *this; }
    session& pipeline(const string& s) { check(sh_set_pipeline(native(), s.c_str())); return *this; }
    session& semantics(bool on = true) { check(sh_set_semantic_analysis(native(), on)); return *this; }
    session& set_semantic_model(const string& name) { check(sh_semantic_select(native(),name.c_str())); return *this; }
    session& register_semantic_model(const string& name, semantic_provider fn) {
        if(!fn)throw error("empty semantic provider");
        semantic_providers.push_back(std::move(fn));
        if(!sh_semantic_register(native(),name.c_str(),run_semantic,&semantic_providers.back())) {
            semantic_providers.pop_back();check(0);
        }
        return *this;
    }
    session& register_semantic_rule(const string& name, semantic_provider fn) {
        if(!fn)throw error("empty semantic rule");
        semantic_providers.push_back(std::move(fn));
        if(!sh_semantic_add_rule(native(),name.c_str(),run_semantic,&semantic_providers.back())) {
            semantic_providers.pop_back();check(0);
        }
        return *this;
    }
    session& semantic_stage(sh_semantic_stage slot, semantic_provider fn={}) {
        if(!fn) { check(sh_semantic_set_stage(native(),slot,nullptr,nullptr)); return *this; }
        semantic_providers.push_back(std::move(fn));
        if(!sh_semantic_set_stage(native(),slot,run_semantic,&semantic_providers.back())) {
            semantic_providers.pop_back();check(0);
        }
        return *this;
    }
    session& remove_semantic_rule(const string& name) {
        check(sh_semantic_remove_rule(native(),name.c_str()));return *this;
    }
    session& semantic_target(const sh_semantic_target& profile) {
        check(sh_semantic_set_target(native(),&profile));return *this;
    }
    session& syntax(const rule& r) {
        sh_atx_spec spec{r.slot, r.label.c_str(), r.grammar.c_str(),
                         r.keyword.empty() ? nullptr : r.keyword.c_str(), r.priority, r.max_tokens};
        check(sh_atx_register(native(), &spec));
        return *this;
    }
    std::vector<rule> rules() const {
        std::vector<rule> out;
        for (size_t i = 0; i < sh_atx_count(native()); ++i) {
            sh_atx_spec r{};
            check(sh_atx_at(native(), i, &r));
            out.push_back({r.slot, r.label, r.ebnf, r.keyword ? r.keyword : "", r.priority, r.max_tokens});
        }
        return out;
    }
    session& remove_rule(size_t i) { check(sh_atx_remove(native(), i)); return *this; }
    session& contract(const string& kind, size_t min, size_t max) {
        check(sh_contract(native(), kind.c_str(), min, max));
        return *this;
    }
    session& child(const string& kind, size_t index, const char* type, const char* text = nullptr) {
        check(sh_contract_child(native(), kind.c_str(), index, type, text));
        return *this;
    }
    void validate() const { check(sh_validate(native())); }
    session& hook(sh_hook slot, const string& name, handler fn) {
        if (!fn) throw error("empty hook");
        hooks.push_back(std::move(fn));
        if (!sh_register(native(), slot, name.c_str(), invoke, &hooks.back())) {
            hooks.pop_back();
            check(0);
        }
        return *this;
    }
    // Lower extension nodes before built-in C23 semantic analysis.
    session& desugar(pass fn) { return on(SH_DESUGAR, std::move(fn)); }
    session& load_shard(const string& path) {
        if (path.find('\0') != string::npos) throw error("invalid shard library path");
        check(sh_load_shard(native(), path.c_str()));
        return *this;
    }
    session& on(sh_phase phase, pass fn) {
        if (!fn) throw error("empty pass");
        passes.push_back(std::move(fn));
        if (!sh_add_pass(native(), phase, execute, &passes.back())) {
            passes.pop_back();
            check(0);
        }
        return *this;
    }
    string preprocess(string_view code, const string& file = "<input>",
                      sh_preprocess_options opts = {}) {
        check(sh_preprocess(native(), code.data(), code.size(), file.c_str(), &opts));
        return current().source();
    }
    string preprocess_virtual(string_view code, const resources& files,
                              const string& file = "<input>") {
        sh_preprocess_options opts{};
        opts.no_filesystem = opts.no_scripts = opts.no_system_includes = 1;
        opts.resolve = resolve;
        opts.user = const_cast<resources*>(&files);
        return preprocess(code, file, opts);
    }
    translation parse(string_view code, const string& file = "<input>") {
        check(sh_parse_c(native(), code.data(), code.size(), file.c_str()));
        return current();
    }
    string compile(string_view code, const string& file = "<input>", const options& opts = {}) {
        sh_options raw{opts.target.c_str(), opts.format.c_str(), opts.sink.c_str(), opts.path.c_str(),
                       opts.no_preprocess, opts.allow_import, opts.no_system_includes, opts.no_scripts};
        check(sh_compile(native(), code.data(), code.size(), file.c_str(), &raw));
        return current().output();
    }
    string compile_file(const string& path, const options& opts = {}) {
        std::ifstream in(path, std::ios::binary);
        if (!in) throw error("cannot open " + path);
        string code{std::istreambuf_iterator<char>(in), {}};
        if (in.bad()) throw error("cannot read " + path);
        return compile(code, path, opts);
    }
};
} // namespace shiba30
