#pragma once
#include "VisitorTemplate.hpp"

namespace firestone::front {
inline std::string serialize(const Node &root, Limits limits = {}) {
    std::string out = "LF1:";
    auto number = [&](Id v) { out += std::to_string(v) + ":"; };
    auto field = [&](const std::string &value) {
        number(value.size());
        out += value;
    };
    visit(
        root,
        [&](const Node &n) {
            if (n.kind.empty() || n.span.end < n.span.begin)
                throw std::invalid_argument("invalid AST");
            field(n.kind);
            field(n.text);
            field(n.span.file);
            number(n.span.begin);
            number(n.span.end);
            number(n.tags.size());
            for (auto &t : n.tags) {
                field(t.first);
                field(t.second);
            }
            number(n.children.size());
            return true;
        },
        limits);
    return out;
}
} // namespace firestone::front
