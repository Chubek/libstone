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
    auto read = [&](auto &self, Id depth) -> Node {
        b.visit(depth);
        Node n;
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
        for (Id i = 0; i < count; ++i)
            n.children.push_back(self(self, depth + 1));
        return n;
    };
    auto result = read(read, 0);
    if (p != end)
        throw bad();
    return result;
}
} // namespace firestone::front
