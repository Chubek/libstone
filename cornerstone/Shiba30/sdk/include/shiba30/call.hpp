#pragma once
#include <shiba30/sdk.hpp>

namespace shiba30 {

// A syntactic call occurrence, not a resolved call-graph edge. A callee name
// may denote a function pointer or a shadowed declaration. If the callee is
// not a plain identifier after stripping parentheses, callee is empty.
struct call_site {
    sh_id id = SH_NONE;
    sh_id function = SH_NONE;
    sh_id expression = SH_NONE;
    string caller;
    string callee;
    std::vector<sh_id> arguments;
};

namespace detail {
// The built-in CST stores the spelling on concrete leaves and uses empty
// text on syntax nodes, even for syntax leaves such as "identifier".
inline std::vector<sh_id> call_cst_children(translation t, const node& n) {
    std::vector<sh_id> children;
    for (auto child : n.children)
        if (t.get(child, SH_CST).text.empty()) children.push_back(child);
    return children;
}

inline string call_cst_function_name(translation t, const node& function) {
    auto n = function;
    for (;;) {
        sh_id declarator = SH_NONE;
        for (auto child : n.children) {
            auto part = t.get(child, SH_CST);
            if (part.kind == "name" && part.children.size() == 1)
                return t.get(part.children.front(), SH_CST).text;
            if (part.kind == "declarator") {
                declarator = child;
                break;
            }
        }
        if (declarator == SH_NONE) return {};
        n = t.get(declarator, SH_CST);
    }
}
} // namespace detail

// For the built-in AST or CST. All returned IDs belong to the selected tree.
inline std::vector<call_site> call_sites(translation t, sh_tree tree = SH_AST) {
    std::vector<call_site> result;
    struct owner { size_t depth; sh_id id; string name; };
    std::vector<owner> ancestors;
    t.walk([&](sh_id id, const node& n, size_t depth) {
        while (!ancestors.empty() && ancestors.back().depth >= depth) ancestors.pop_back();
        if (n.kind == "function")
            ancestors.push_back({depth, id, tree == SH_CST ? detail::call_cst_function_name(t, n)
                                                        : n.text});
        if (n.kind != "call") return;
        call_site site;
        site.id = id;
        if (!ancestors.empty()) {
            site.function = ancestors.back().id;
            site.caller = ancestors.back().name;
        }
        auto concrete = tree == SH_CST ? detail::call_cst_children(t, n) : std::vector<sh_id>{};
        const auto& children = tree == SH_CST ? concrete : n.children;
        if (!children.empty()) {
            site.expression = children.front();
            site.arguments.assign(children.begin() + 1, children.end());
            auto expr = t.get(site.expression, tree);
            // Bound traversal to the tree size to tolerate malformed cycles.
            for (size_t remaining = t.count(tree); expr.kind == "group" && remaining; --remaining) {
                auto concrete_group = tree == SH_CST ? detail::call_cst_children(t, expr)
                                                     : std::vector<sh_id>{};
                const auto& operands = tree == SH_CST ? concrete_group : expr.children;
                if (operands.size() != 1) break;
                expr = t.get(operands.front(), tree);
            }
            if (expr.kind == "identifier") {
                if (tree == SH_CST && expr.children.size() == 1)
                    site.callee = t.get(expr.children.front(), tree).text;
                else
                    site.callee = expr.text;
            }
        }
        result.push_back(std::move(site));
    }, tree);
    return result;
}

} // namespace shiba30
