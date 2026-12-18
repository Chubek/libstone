#pragma once
#include "Common.hpp"

namespace firestone::front {
struct ASTBuilder {
    static Node make(std::string kind, std::string text = {}, std::vector<Node> children = {}, Span span = {},
                     Tags tags = {}) {
        if (kind.empty() || span.end < span.begin)
            throw std::invalid_argument("invalid AST node");
        return {std::move(kind), std::move(text), std::move(children), std::move(span), std::move(tags)};
    }
    static Node call(std::string name, std::vector<Node> args) {
        return make("call", std::move(name), std::move(args));
    }
    static Node name(std::string name) { return make("name", std::move(name)); }
    static Node block(std::vector<Node> body) { return make("block", {}, std::move(body)); }
};
} // namespace firestone::front
