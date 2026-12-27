#pragma once
#include <shiba30/sdk.hpp>
#include <optional>

namespace shiba30 {

// The IDs refer to the current AST; a subsequent parse invalidates them.
// The for test is a for-test wrapper. The initializer may be a for-init
// wrapper, a declaration, or a declaration extension. Missing for increments
// are represented by SH_NONE.
struct loop_syntax {
    sh_id id = SH_NONE;
    string kind;
    sh_id init = SH_NONE, test = SH_NONE, increment = SH_NONE, body = SH_NONE;
};

namespace detail {
inline std::optional<loop_syntax> inspect_loop_node(translation t, sh_id id, const node& n) {
    loop_syntax result;
    if (n.kind == "while" && n.children.size() == 2) {
        result.test = n.children[0];
        result.body = n.children[1];
    } else if (n.kind == "do" && n.children.size() == 2) {
        result.body = n.children[0];
        result.test = n.children[1];
    } else if (n.kind == "for" && (n.children.size() == 3 || n.children.size() == 4)) {
        const auto init = t.get(n.children[0]);
        const auto test = t.get(n.children[1]);
        if ((init.kind == "for-init" && init.children.size() > 1) ||
            test.kind != "for-test" || test.children.size() > 1)
            return std::nullopt;
        result.init = n.children[0];
        result.test = n.children[1];
        if (n.children.size() == 4) result.increment = n.children[2];
        result.body = n.children.back();
    } else {
        return std::nullopt;
    }
    result.id = id;
    result.kind = n.kind;
    return result;
}
} // namespace detail

// Invalid IDs throw as in translation::get. Unrecognized loop shapes return
// std::nullopt.
inline std::optional<loop_syntax> inspect_loop(translation t, sh_id id) {
    return detail::inspect_loop_node(t, id, t.get(id));
}

inline std::vector<loop_syntax> find_loops(translation t) {
    std::vector<loop_syntax> result;
    t.walk([&](sh_id id, const node& n, size_t) {
        if (auto loop = detail::inspect_loop_node(t, id, n)) result.push_back(std::move(*loop));
    });
    return result;
}

} // namespace shiba30
