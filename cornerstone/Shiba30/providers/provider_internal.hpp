#ifndef SHIBA30_PROVIDER_INTERNAL_HPP
#define SHIBA30_PROVIDER_INTERNAL_HPP
#include <shiba30/frontend_providers.hpp>
#include <shiba30_diag.h>
#include <shiba30_policy.h>
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <utility>
#include <memory>

namespace shiba30::frontend::detail {

struct node {
    std::string kind, text;
    std::size_t begin{}, end{};
    std::vector<std::size_t> children;
};
using tree = std::vector<node>;
struct parsed_trees { tree ast, cst; };
// Internal transport also used by the typed ASDL runtime adapter.
std::string run_provider_process(const std::vector<std::string>& argv,std::string_view input,
                                 const provider_limits&);
parsed_trees decode_provider_tree(std::string_view bytes,const provider_limits&);
struct parse_error : std::runtime_error {
    std::size_t offset;
    bool exact_position;
    parse_error(std::string message, std::size_t position, bool exact = false)
        : std::runtime_error(std::move(message)), offset(position), exact_position(exact) {}
};

inline void require(bool test, const std::string &message) {
    if (!test) throw std::invalid_argument(message);
}
inline bool ascii_letter(unsigned char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
inline bool ascii_digit(unsigned char c) { return c >= '0' && c <= '9'; }
inline bool kind_name(std::string_view s) {
    if (s.empty() || !(ascii_letter(s.front()) || s.front() == '_') || s.size() > 256)
        return false;
    return std::all_of(s.begin(), s.end(), [](unsigned char c) {
        return ascii_letter(c) || ascii_digit(c) || c == '_' || c == '-' || c == '.' || c == ':';
    });
}
inline bool has_nul(std::string_view s) { return s.find('\0') != s.npos; }
inline bool valid_utf8(std::string_view s) {
    for (std::size_t i = 0; i < s.size();) {
        auto c = static_cast<unsigned char>(s[i++]);
        if (c < 0x80) continue;
        unsigned n; std::uint32_t code, minimum;
        if (c >= 0xc2 && c <= 0xdf) { n=1; code=c&0x1f; minimum=0x80; }
        else if (c >= 0xe0 && c <= 0xef) { n=2; code=c&0x0f; minimum=0x800; }
        else if (c >= 0xf0 && c <= 0xf4) { n=3; code=c&0x07; minimum=0x10000; }
        else return false;
        if (n > s.size()-i) return false;
        while (n--) {
            auto d = static_cast<unsigned char>(s[i++]);
            if ((d&0xc0) != 0x80) return false;
            code=(code<<6)|(d&0x3f);
        }
        if (code<minimum || code>0x10ffff || (code>=0xd800 && code<=0xdfff)) return false;
    }
    return true;
}
inline void check_limits(const provider_limits &l) {
    require(l.input_bytes && l.input_bytes <= (64u<<20) &&
            l.output_bytes && l.output_bytes <= (64u<<20) &&
            l.nodes && l.nodes <= 1000000 && l.depth && l.depth <= 1024 &&
            l.timeout.count() > 0 && l.timeout <= std::chrono::minutes(10),
            "invalid parser provider limits");
}
inline void check_name(const std::string &name) {
    require(kind_name(name) && name != "c23", "invalid or reserved language provider name");
}
inline void validate_tree(const tree &t, std::size_t source_size, const provider_limits &l) {
    require(!t.empty() && t.size() <= l.nodes, "empty tree or tree node limit exceeded");
    std::vector<unsigned char> parents(t.size(), 0);
    std::vector<std::size_t> depths(t.size(), 1);
    std::size_t text_total=0;
    for (std::size_t id=0; id<t.size(); ++id) {
        auto &n=t[id];
        require(kind_name(n.kind), "invalid node kind");
        require(!has_nul(n.text) && valid_utf8(n.text), "node text must be NUL-free UTF-8");
        require(n.begin <= n.end && n.end <= source_size, "node outside source");
        require(n.text.size() <= l.output_bytes-text_total, "tree text size limit exceeded");
        text_total += n.text.size();
        for (auto child : n.children) {
            require(child < id, "child must precede parent");
            require(!parents[child]++, "node has multiple parents");
            const auto &c=t[child];
            require(n.begin <= c.begin && c.end <= n.end, "child outside parent span");
            depths[id]=std::max(depths[id],depths[child]+1);
        }
        require(depths[id] <= l.depth, "tree depth limit exceeded");
    }
    require(parents.back() == 0 &&
            std::all_of(parents.begin(),parents.end()-1,[](auto x){ return x==1; }),
            "unreachable or duplicated tree nodes");
}
inline bool publish_tree(sh_context *ctx, sh_tree which, const tree &t) {
    std::vector<sh_id> ids(t.size(),SH_NONE);
    for (std::size_t i=0;i<t.size();++i) {
        const auto &n=t[i];
        std::vector<sh_id> children;
        children.reserve(n.children.size());
        for (auto child : n.children) children.push_back(ids[child]);
        sh_node v{n.kind.c_str(),n.text.c_str(),n.begin,n.end,children.data(),children.size()};
        ids[i]=sh_add(ctx,which,&v);
        if (ids[i]==SH_NONE) return false;
    }
    return sh_set_root(ctx,which,ids.back()) != 0;
}
inline int diagnostic_at(sh_context *ctx, const char *code, const char *message,
                         std::size_t offset, bool exact_position = true) {
    const char *file=nullptr;
    std::size_t line=0;
    sh_location(ctx,offset,&file,&line);
    std::size_t begin=0,end=0;
    const int mapped=exact_position && sh_source_span(ctx,offset,offset,&begin,&end);
    return sh_diag_report(ctx,code,message,mapped,begin,end,file,line);
}
inline int report(sh_context *ctx, const char *code, const std::string &message,
                  std::size_t offset, bool exact_position = false) {
    (void)diagnostic_at(ctx,code,message.c_str(),offset,exact_position);
    return sh_fail(ctx,message.c_str());
}
struct language_provider {
    std::string name;
    provider_limits limits;
    std::function<parsed_trees(std::string_view,const provider_limits&)> parse;
    uint32_t permissions = 0;
    static int invoke(sh_context *ctx,const sh_request *request,void *user) noexcept {
        auto &self=*static_cast<language_provider*>(user);
        try {
            require(sh_policy_allows(ctx,self.permissions), "parser provider denied by trust policy");
            require(request && (request->data || !request->size),"invalid parser input");
            auto limits = self.limits;
            sh_policy policy{};
            require(sh_get_policy(ctx, &policy), "parser context policy unavailable");
            limits.input_bytes = std::min(limits.input_bytes, policy.input_bytes);
            limits.output_bytes = std::min(limits.output_bytes, policy.output_bytes);
            limits.nodes = std::min(limits.nodes, policy.tree_nodes);
            require(request->size <= limits.input_bytes,"parser input limit exceeded");
            std::string_view input(request->data ? static_cast<const char*>(request->data) : "",
                                   request->size);
            require(!has_nul(input),"NUL byte in parser input");
            auto trees=self.parse(input,limits);
            validate_tree(trees.ast,input.size(),limits);
            if (!trees.cst.empty()) validate_tree(trees.cst,input.size(),limits);
            // Validate both snapshots before changing the Shiba context.
            if (!publish_tree(ctx,SH_AST,trees.ast) ||
                !publish_tree(ctx,SH_CST,trees.cst.empty()?trees.ast:trees.cst))
                return sh_fail(ctx,"could not publish parser tree");
            return 1;
        } catch (const parse_error &e) {
            try { return report(ctx,"shiba.provider.parse",e.what(),e.offset,e.exact_position); }
            catch (...) { return sh_fail(ctx,"parser diagnostic failure"); }
        } catch (const std::exception &e) {
            try { return report(ctx,"shiba.provider.invalid",e.what(),0); }
            catch (...) { return sh_fail(ctx,"parser diagnostic failure"); }
        } catch (...) {
            return sh_fail(ctx,"parser provider failed");
        }
    }
};
inline provider_install installer(std::string name,provider_limits limits,
                         std::function<parsed_trees(std::string_view,const provider_limits&)> parse,
                         uint32_t permissions = 0) {
    check_name(name);check_limits(limits);
    auto self=std::make_shared<language_provider>(language_provider{
        std::move(name),limits,std::move(parse),permissions});
    return [self](sh_context *ctx) -> int {
        if (!sh_policy_allows(ctx,self->permissions))
            return sh_fail(ctx,"parser provider denied by trust policy");
        const sh_diag_descriptor bad{"shiba.provider.invalid","Invalid provider output","parser",nullptr,SH_DIAG_ERROR};
        const sh_diag_descriptor err{"shiba.provider.parse","Parser rejected input","parser",nullptr,SH_DIAG_ERROR};
        sh_diag_descriptor found{};
        if ((!sh_diag_catalog_find(ctx,bad.code,&found) && !sh_diag_register(ctx,&bad)) ||
            (!sh_diag_catalog_find(ctx,err.code,&found) && !sh_diag_register(ctx,&err))) return 0;
        return sh_register(ctx,SH_LANGUAGE,self->name.c_str(),language_provider::invoke,self.get()) &&
               sh_set_language(ctx,self->name.c_str());
    };
}
// Source-compatible adapter for in-process parsers whose own grammar
// budgets were fixed at registration. Publication still observes the
// context's tighter limits. External transports receive the actual limits.
inline provider_install installer(std::string name,provider_limits limits,
                         std::function<parsed_trees(std::string_view)> parse,
                         uint32_t permissions = 0) {
    return installer(std::move(name),limits,
        [parse=std::move(parse)](std::string_view source,const provider_limits&) {
            return parse(source);
        }, permissions);
}
} // namespace shiba30::frontend::detail
#endif
