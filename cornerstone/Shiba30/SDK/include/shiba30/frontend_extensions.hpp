#pragma once

// Language-neutral AST expansion SDK. Integrates actual Shiba30 node IDs,
// validation and pass boundaries; used by derived language profiles.
#include <shiba30/sdk.hpp>
#include <shiba30_diag.h>
#include <shiba30/attribute.hpp>
#include <libmeta/PPX.hpp>
#include <librewrite/Rewrite.hpp>
#include <algorithm>
#include <charconv>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace shiba30::frontend {
namespace meta = firestone::meta;
namespace rewrite = firestone::rewrite;

struct extension_limits {
    std::size_t max_expansions = 4096;
    std::size_t max_passes = 64;
    std::size_t max_nodes = 200000;
    std::size_t max_depth = 256;
    std::size_t max_walk_work = 2000000;
};

// A builder is local to one invocation. Captured original AST node IDs can
// be referenced in the replacement; clone() makes a distinct tree when the
// same captured expression must occur twice. The Shiba30 verifier rejects
// circular or shared reachable children after each replacement.
class ast_builder {
public:
    ast_builder(shiba30::translation t, sh_id anchor, extension_limits limits = {})
        : tree_(t), anchor_(tree_.get(anchor)), limits_(limits) {
        if (limits_.max_nodes < tree_.count()) throw error("PPX initial tree exceeds node limit");
    }
    const shiba30::node& anchor() const noexcept { return anchor_; }
    shiba30::translation tree() const noexcept { return tree_; }
    shiba30::node capture(sh_id id, std::string_view kind = {}) const {
        auto n = tree_.get(id);
        if (!kind.empty() && n.kind != kind)
            throw error("PPX capture expected " + std::string(kind) + ", got " + n.kind);
        return n;
    }
    shiba30::node make(std::string kind, std::string text = {},
              std::vector<sh_id> children = {}) const {
        return {std::move(kind), std::move(text), anchor_.begin, anchor_.end,
                std::move(children)};
    }
    sh_id add(const shiba30::node& value) {
        ensure_room();
        auto id = tree_.add(value);
        if (names_loaded_) used_.insert(value.text);
        return id;
    }
    sh_id add(std::string kind, std::string text = {}, std::vector<sh_id> children = {}) {
        return add(make(std::move(kind), std::move(text), std::move(children)));
    }
    sh_id clone(sh_id id) { return clone_impl(id, 0); }

    // A conservative hygienic introducer: every introduced scope is fresh,
    // lowered to a unique valid C-neutral spelling, and checked against both
    // the prepared source and current AST names. The same scope/name pair
    // always denotes the same introduced identity within this invocation.
    std::string fresh(std::string_view hint = "temp") {
        return scoped_name(hygiene_.fresh_scope(), std::string(hint));
    }
    std::string scoped_name(std::size_t scope, const std::string& hint) {
        if (!scope) return hint;
        auto key = std::make_pair(scope, hint);
        if (auto i = introduced_.find(key); i != introduced_.end()) return i->second;
        auto valid = [](unsigned char ch) {
            return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
                   (ch >= '0' && ch <= '9') || ch == '_';
        };
        std::string cleaned;
        for (auto ch : hint)
            cleaned += valid(static_cast<unsigned char>(ch)) ? ch : '_';
        if (cleaned.empty()) cleaned = "temp";
        if (!names_loaded_) {
            source_ = tree_.source();
            for (std::size_t i = 0; i < tree_.count(); ++i)
                used_.insert(tree_.get(static_cast<sh_id>(i)).text);
            names_loaded_ = true;
        }
        auto base = "shiba_generated_" + std::to_string(scope) + "_" + cleaned;
        auto name = base;
        for (std::size_t i = 1; source_.find(name) != std::string::npos || used_.contains(name); ++i) {
            if (i > limits_.max_nodes) throw error("PPX fresh name search limit");
            name = base + "_" + std::to_string(i);
        }
        used_.insert(name);
        introduced_.emplace(std::move(key), name);
        return name;
    }

    // Lossless quotation into Firestone libmeta. Each form's first child is
    // its textual value and the optional second child records its span.
    // Remaining children are quoted syntax nodes. Newly created forms may
    // omit @span; lowering uses the invoking node's prepared source range.
    meta::Syntax quote(sh_id id) const { return quote_impl(id, 0); }
    shiba30::node lower(const meta::Syntax& syntax) {
        meta::validate_syntax(syntax);
        return lower_impl(syntax, 0);
    }
    static meta::Syntax form(std::string kind, std::string text = {},
                             meta::SyntaxList children = {}) {
        children.insert(children.begin(), meta::Syntax::atom(std::move(text)));
        return meta::Syntax::form(std::move(kind), std::move(children));
    }
    static meta::Syntax introduced_identifier(std::string kind, meta::Syntax name) {
        if (name.kind != meta::SyntaxKind::identifier) throw error("PPX expected meta identifier");
        return meta::Syntax::form(std::move(kind), {std::move(name)});
    }

    // Structural term rewriting uses the real LibRewrite strategy engine.
    // The operator encodes node kind and exact text; no string reparsing.
    // A rewrite is synthetic, so all recreated spans point at the anchor.
    static std::string term_key(std::string_view kind, std::string_view text = {}) {
        if (kind.empty() || kind.find('|') != std::string_view::npos)
            throw error("PPX term key requires a nonempty kind without '|'");
        return std::string(kind) + "|" + std::string(text);
    }
    rewrite::Term term(sh_id id) const { return term_impl(id, 0); }
    shiba30::node lower_term(const rewrite::Term& term) { return lower_term_impl(term, 0); }

private:
    shiba30::translation tree_;
    shiba30::node anchor_;
    extension_limits limits_;
    meta::ExpansionContext hygiene_;
    std::map<std::pair<std::size_t, std::string>, std::string> introduced_;
    std::set<std::string> used_;
    bool names_loaded_ = false;
    std::string source_;

    void ensure_room() const {
        if (tree_.count() >= limits_.max_nodes) throw error("PPX AST node limit exceeded");
    }
    void check_depth(std::size_t depth) const {
        if (depth >= limits_.max_depth) throw error("PPX tree depth limit exceeded");
    }
    sh_id clone_impl(sh_id id, std::size_t depth) {
        check_depth(depth);
        auto n = tree_.get(id);
        for (auto& child : n.children) child = clone_impl(child, depth + 1);
        return add(n);
    }
    meta::Syntax quote_impl(sh_id id, std::size_t depth) const {
        check_depth(depth);
        const auto n = tree_.get(id);
        meta::Syntax text = (n.kind == "identifier" || n.kind == "name") && !n.text.empty()
            ? meta::Syntax::identifier(n.text) : meta::Syntax::atom(n.text);
        meta::SyntaxList children{std::move(text), meta::Syntax::form("@span", {
            meta::Syntax::atom(std::to_string(n.begin)), meta::Syntax::atom(std::to_string(n.end))})};
        for (auto child : n.children) children.push_back(quote_impl(child, depth + 1));
        return meta::Syntax::form(n.kind, std::move(children));
    }
    static std::size_t offset(const meta::Syntax& s) {
        std::size_t result{};
        if (s.kind != meta::SyntaxKind::atom) throw error("PPX span is not an integer atom");
        auto [p, ec] = std::from_chars(s.text.data(), s.text.data() + s.text.size(), result);
        if (ec != std::errc{} || p != s.text.data() + s.text.size())
            throw error("PPX invalid span offset");
        return result;
    }
    shiba30::node lower_impl(const meta::Syntax& syntax, std::size_t depth) {
        check_depth(depth);
        if (syntax.kind != meta::SyntaxKind::form || syntax.scope || syntax.children.empty())
            throw error("PPX lowered syntax must be an unmarked node form with text");
        const auto& text = syntax.children.front();
        if (text.kind != meta::SyntaxKind::atom && text.kind != meta::SyntaxKind::identifier)
            throw error("PPX node text must be an atom or scoped identifier");
        auto result = make(syntax.text, scoped_name(text.scope, text.text));
        std::size_t first = 1;
        if (syntax.children.size() > 1 && syntax.children[1].kind == meta::SyntaxKind::form &&
            syntax.children[1].text == "@span") {
            const auto& span = syntax.children[1];
            if (span.children.size() != 2 || span.scope) throw error("PPX invalid @span");
            result.begin = offset(span.children[0]);
            result.end = offset(span.children[1]);
            std::size_t source_size = 0;
            sh_source(tree_.native(), &source_size);
            if (result.begin > result.end || result.end > source_size)
                throw error("PPX span outside prepared source");
            ++first;
        }
        for (std::size_t i = first; i < syntax.children.size(); ++i)
            result.children.push_back(add(lower_impl(syntax.children[i], depth+1)));
        return result;
    }
    rewrite::Term term_impl(sh_id id, std::size_t depth) const {
        check_depth(depth);
        const auto n = tree_.get(id);
        std::vector<rewrite::Term> children;
        for (auto child : n.children) children.push_back(term_impl(child, depth+1));
        return {term_key(n.kind, n.text), std::move(children)};
    }
    shiba30::node lower_term_impl(const rewrite::Term& term, std::size_t depth) {
        check_depth(depth);
        auto bar = term.op.find('|');
        if (bar == std::string::npos || !bar) throw error("PPX invalid structural term");
        auto result = make(term.op.substr(0, bar), term.op.substr(bar+1));
        for (const auto& child : term.children)
            result.children.push_back(add(lower_term_impl(child,depth+1)));
        return result;
    }
};

inline constexpr const char ppx_node_kind[] = "shiba.ppx.extension";

// Register the generic envelope [%name()] or [%name(expression)], including
// namespaced [%scope::name(expression)]. The embedded expression is a real
// C23 subtree, not a string or reparsed foreign buffer. No reserved token:
// normal C attribute or bracket syntax stays available on fallback.
inline void register_ppx_envelope(sh_context* ctx, int priority = 100) {
    constexpr char grammar[] =
        "PPX = '[' '%' '@id' [ '::' '@id' ] '(' [ '@expression' ] ')' ']';";
    sh_atx_spec rule{SH_PRIMARY, ppx_node_kind, grammar, nullptr, priority, 512};
    shiba30::detail::check(ctx, sh_atx_register(ctx, &rule), "cannot register PPX envelope");
}

struct ppx_invocation {
    std::string name;
    std::optional<sh_id> payload;
};
inline ppx_invocation inspect_ppx(shiba30::translation t, const shiba30::node& value) {
    if (value.kind != ppx_node_kind) throw error("not a PPX envelope");
    const auto& ch = value.children;
    auto token = [&](std::size_t i, std::string_view text) {
        if (i >= ch.size() || t.get(ch[i]).text != text) throw error("malformed PPX envelope");
    };
    if (ch.size() < 6) throw error("malformed PPX envelope");
    token(0, "["); token(1, "%");
    auto name = t.get(ch[2]);
    if (name.kind != "identifier") throw error("PPX name must be an identifier");
    std::size_t i = 3;
    if (i < ch.size() && t.get(ch[i]).text == "::") {
        if (i+1 >= ch.size()) throw error("malformed PPX namespace");
        auto part = t.get(ch[i+1]);
        if (part.kind != "identifier") throw error("PPX name must be an identifier");
        name.text += "::" + part.text;
        i += 2;
    }
    token(i++, "(");
    ppx_invocation result{name.text, {}};
    if (i + 2 < ch.size()) result.payload = ch[i++];
    token(i++, ")"); token(i++, "]");
    if (i != ch.size()) throw error("malformed PPX envelope");
    return result;
}

class ppx_registry {
public:
    using node_handler = std::function<shiba30::node(ast_builder&, sh_id, const shiba30::node&)>;
    using extension_handler =
        std::function<shiba30::node(ast_builder&, const ppx_invocation&)>;
    using attribute_handler =
        std::function<shiba30::node(ast_builder&, const attributes::attribute&, const shiba30::node&)>;
    explicit ppx_registry(extension_limits limits = {}) : limits_(limits) {
        if (!limits.max_passes || !limits.max_expansions || !limits.max_nodes || !limits.max_depth || !limits.max_walk_work)
            throw error("invalid PPX limits");
    }
    ppx_registry(const ppx_registry&) = delete;
    ppx_registry& operator=(const ppx_registry&) = delete;
    ppx_registry(ppx_registry&&) = delete;
    ppx_registry& operator=(ppx_registry&&) = delete;

    ppx_registry& on_node(std::string kind, node_handler handler) {
        editable();
        define(nodes_, std::move(kind), std::move(handler));
        return *this;
    }
    ppx_registry& on_extension(std::string name, extension_handler handler) {
        editable();
        define(extensions_, std::move(name), std::move(handler));
        return *this;
    }
    ppx_registry& on_attribute(attributes::syntax style, std::string name, attribute_handler handler) {
        editable();
        if (name.empty() || !handler || !attrs_.emplace(std::make_pair(style,std::move(name)),
                                                     std::move(handler)).second)
            throw error("duplicate or invalid PPX attribute handler");
        return *this;
    }
    // Firestone PPX passes receive the quoted payload form, preserving source
    // spans. With no payload the form has an explicit ppx.empty kind.
    ppx_registry& on_meta(std::string name, meta::PPXPass pass) {
        auto pipeline = std::make_shared<meta::PPXPipeline>();
        pipeline->add(std::move(pass));
        return on_extension(std::move(name), [pipeline](ast_builder& b, const ppx_invocation& call) {
            auto input = call.payload ? b.quote(*call.payload) : ast_builder::form("ppx.empty");
            return b.lower(pipeline->run(std::move(input)));
        });
    }
    ppx_registry& on_rewrite(std::string kind, rewrite::Rewriter rewriter,
                             std::size_t iterations = 100, std::size_t applications = 10000) {
        return on_node(std::move(kind), [r=std::move(rewriter),iterations,applications]
                       (ast_builder& b, sh_id id, const shiba30::node& original) {
            auto term = b.term(id);
            auto result = r.run(term, iterations, applications);
            if (result.stop != rewrite::RewriteStop::NormalForm)
                throw error("PPX structural rewrite exhausted its budget");
            if (result.term == term) return original;
            return b.lower_term(result.term);
        });
    }

    // The registry must outlive the context. A derived profile can retain it
    // with its context lifetime owner. Registrations become immutable once
    // installed. For syntax-only clients install at SH_TRANSFORM instead.
    void install(sh_context* ctx, sh_phase phase = SH_DESUGAR) {
        if (!ctx || (phase != SH_DESUGAR && phase != SH_TRANSFORM))
            throw error("PPX must execute during desugar or transform");
        if (installed_) throw error("PPX registry is already installed");
        sh_diag_descriptor existing{};
        if (!sh_diag_catalog_find(ctx, "SHIBA.PPX.EXPANSION", &existing)) {
            const sh_diag_descriptor d{"SHIBA.PPX.EXPANSION", "AST extension expansion failed",
                                       "ppx", "", SH_DIAG_ERROR};
            shiba30::detail::check(ctx, sh_diag_register(ctx, &d), "cannot register PPX diagnostic");
        }
        shiba30::detail::check(ctx, sh_add_pass(ctx, phase, thunk, this), "cannot install PPX pass");
        installed_ = true;
    }

    void run(shiba30::translation t) const {
        auto same = [](const shiba30::node& a,const shiba30::node& b) {
            return a.kind==b.kind && a.text==b.text && a.begin==b.begin && a.end==b.end &&
                   a.children==b.children;
        };
        std::size_t applied = 0, walk_work = 0;
        std::set<sh_id> reachable;
        auto inspect_tree = [&](std::vector<sh_id>* order = nullptr) {
            reachable.clear();
            t.walk([&](sh_id id,const shiba30::node&,std::size_t depth) {
                if (++walk_work > limits_.max_walk_work) throw error("PPX traversal work limit exceeded");
                if (depth >= limits_.max_depth) throw error("PPX traversal depth limit exceeded");
                reachable.insert(id);
                if (order) order->push_back(id);
            });
        };
        // Attributes execute once per occurrence (begin/end + owner ID).
        // New occurrences introduced by a transformer may run subsequently.
        std::set<std::tuple<sh_id,std::size_t,std::size_t,std::string>> seen_attributes;
        for (std::size_t round = 0; round < limits_.max_passes; ++round) {
            bool changed = false;
            if (t.count() > limits_.max_nodes) throw error("PPX AST node limit exceeded");
            std::vector<sh_id> order;
            inspect_tree(&order);
            std::reverse(order.begin(), order.end()); // children before parents
            auto charge = [&] {
                if (++applied > limits_.max_expansions) throw error("PPX expansion limit exceeded");
            };
            auto replace = [&](sh_id id,const shiba30::node& before,shiba30::node after) {
                if (same(before, after)) return;
                charge();
                t.replace(id, after);
                // sh_validate is a configuration API locked during a pass.
                // sh_walk checks reachable cycles/sharing now; the normal
                // pipeline validates AST contracts immediately after the pass.
                inspect_tree();
                changed = true;
            };
            // Postorder makes child replacements visible to their parents.
            for (auto id : order) {
                if (!reachable.contains(id)) continue;
                auto before = t.get(id);
                try {
                    if (before.kind == ppx_node_kind) {
                        auto call = inspect_ppx(t,before);
                        auto handler = extensions_.find(call.name);
                        if (handler == extensions_.end()) throw error("unknown PPX extension " + call.name);
                        ast_builder b(t,id,limits_);
                        auto after = handler->second(b,call);
                        if (same(before,after)) throw error("PPX extension did not expand: " + call.name);
                        replace(id,before,std::move(after));
                    } else if (auto handler = nodes_.find(before.kind); handler != nodes_.end()) {
                        ast_builder b(t,id,limits_);
                        replace(id,before,handler->second(b,id,before));
                    }
                } catch (const std::exception& e) { report(t,before.begin,e.what()); throw; }
            }
            if (!attrs_.empty()) {
                for (const auto& attr : attributes::collect(t.native())) {
                    if (attr.owner==SH_NONE || !reachable.contains(attr.owner)) continue;
                    auto name = attr.qualified_name();
                    auto handler = attrs_.find({attr.style,name});
                    if (handler == attrs_.end()) continue;
                    auto key = std::make_tuple(attr.owner,attr.begin,attr.end,name);
                    if (!seen_attributes.insert(key).second) continue;
                    auto before = t.get(attr.owner);
                    if (std::find(before.children.begin(), before.children.end(), attr.node) ==
                        before.children.end()) continue; // replaced earlier in this pass
                    try {
                        ast_builder b(t,attr.owner,limits_);
                        auto after = handler->second(b,attr,before);
                        replace(attr.owner,before,std::move(after));
                    } catch (const std::exception& e) { report(t,attr.begin,e.what()); throw; }
                }
            }
            if (!changed) return;
        }
        throw error("PPX fixed-point pass limit exceeded");
    }
private:
    static void report(shiba30::translation t, std::size_t offset, const char* message) noexcept {
        const char* file = nullptr;
        std::size_t line = 0;
        // Prepared AST spans are not necessarily original physical bytes.
        // Publish the logical location, never fabricate a physical span.
        sh_location(t.native(), offset, &file, &line);
        (void)sh_diag_report(t.native(), "SHIBA.PPX.EXPANSION", message,
                             0, 0, 0, file, line);
    }
    extension_limits limits_;
    bool installed_ = false;
    std::map<std::string,node_handler> nodes_;
    std::map<std::string,extension_handler> extensions_;
    std::map<std::pair<attributes::syntax,std::string>,attribute_handler> attrs_;
    void editable() const {
        if (installed_) throw error("installed PPX registrations are immutable");
    }
    template<class Map,class Fn>
    static void define(Map& map,std::string key,Fn fn) {
        if (key.empty() || !fn || !map.emplace(std::move(key),std::move(fn)).second)
            throw error("duplicate or invalid PPX handler");
    }
    static int thunk(sh_context* ctx, void* opaque) noexcept {
        return shiba30::detail::protect(ctx, [&] {
            static_cast<const ppx_registry*>(opaque)->run(shiba30::translation(ctx));
        });
    }
};

} // namespace shiba30::frontend
