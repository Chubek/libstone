#pragma once
#include <charconv>
#include <shiba30/types.hpp>
namespace shiba30 {
class syntax_snapshot {
    std::vector<node> nodes;
    sh_id top;

  public:
    explicit syntax_snapshot(translation t) : top(t.root()) {
        nodes.reserve(t.count());
        for (size_t i = 0; i < t.count(); ++i)
            nodes.push_back(t.get(i));
        if (top >= nodes.size())
            throw error("no AST");
    }
    const node &get(sh_id id) const { return nodes.at(id); }
    sh_id root() const { return top; }
    sh_id child(sh_id id, string_view kind) const {
        for (auto c : get(id).children)
            if (get(c).kind == kind)
                return c;
        return SH_NONE;
    }
    std::vector<sh_id> functions() const {
        std::vector<sh_id> ids;
        for (auto id : get(top).children)
            if (get(id).kind == "function")
                ids.push_back(id);
        return ids;
    }
    c_type declared_type(sh_id owner, sh_id binding) const {
        auto spec = child(owner, "specifiers");
        if (spec == SH_NONE)
            return {};
        std::vector<string> words;
        for (auto s : get(spec).children) {
            if (get(s).kind != "specifier")
                return {};
            words.push_back(get(s).text);
        }
        auto t = builtin_type(words);
        auto decl = child(binding, "declarator");
        if (decl == SH_NONE)
            return t;
        for (auto c : get(decl).children) {
            auto &n = get(c);
            if (n.kind == "pointer")
                ++t.pointers;
            else if (n.kind == "declarator" ||
                     (n.kind == "parameters" && get(binding).kind != "function"))
                return {};
            else if (n.kind == "array") {
                if (t.extent || n.children.size() != 1)
                    return {};
                auto &v = get(n.children[0]).text;
                size_t size = 0;
                auto end = v.data() + v.size();
                auto r = std::from_chars(v.data(), end, size);
                if (r.ec != std::errc{} || r.ptr != end || !size || v[0] == '0')
                    return {};
                t.extent = size;
            }
        }
        return t;
    }
};
} // namespace shiba30
