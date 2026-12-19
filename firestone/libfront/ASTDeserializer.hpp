#pragma once
#include "Common.hpp"

namespace firestone::front {
inline Node deserialize(const std::string &input, Limits limits = {}) {
    auto bad = []() { return std::invalid_argument("malformed LF1 AST"); };
    if (input.compare(0, 4, "LF1:"))
        throw bad();
    auto p = input.data() + 4, end = input.data() + input.size();
    auto number = [&]() -> Id {
        Id value;
        auto r = std::from_chars(p, end, value);
        if (r.ec != std::errc{} || r.ptr == end || *r.ptr != ':')
            throw bad();
        p = r.ptr + 1;
        return value;
    };
    auto field = [&]() {
        Id size = number();
        if (size > static_cast<Id>(end - p))
            throw bad();
        std::string s(p, size);
        p += size;
        return s;
    };
    detail::Budget b{limits};
    auto read = [&](Node &n, Id depth) -> Id {
        b.visit(depth);
        n.kind = field();
        n.text = field();
        n.span = {field(), number(), number()};
        if (n.kind.empty() || n.span.end < n.span.begin)
            throw bad();
        for (Id i = number(); i; --i) {
            auto key = field();
            if (!n.tags.emplace(key, field()).second)
                throw bad();
        }
        Id count = number();
        if (count > b.limits.nodes)
            throw std::length_error("AST limit exceeded");
        return count;
    };
    struct Frame {
        Node *node;
        Id remaining;
    };
    Node result;
    std::vector<Frame> stack;
    Id count = read(result, 0);
    if (count)
        stack.push_back({&result, count});
    while (!stack.empty()) {
        auto &frame = stack.back();
        if (!frame.remaining) {
            stack.pop_back();
            continue;
        }
        --frame.remaining;
        frame.node->children.emplace_back();
        Node *child = &frame.node->children.back();
        count = read(*child, stack.size());
        if (count)
            stack.push_back({child, count});
    }
    if (p != end)
        throw bad();
    return result;
}
} // namespace firestone::front
