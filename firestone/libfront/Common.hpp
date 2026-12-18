#pragma once

#include <algorithm>
#include <charconv>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>
namespace firestone::front {
using Id = std::size_t;
inline constexpr Id none = std::numeric_limits<Id>::max();
struct Span {
    std::string file;
    Id begin = 0, end = 0;
    auto key() const { return std::tie(file, begin, end); }
    bool operator==(const Span &s) const { return key() == s.key(); }
    bool operator<(const Span &s) const { return key() < s.key(); }
};
using Tags = std::map<std::string, std::string>;
struct Node {
    std::string kind, text;
    std::vector<Node> children;
    Span span{};
    Tags tags{};
    bool operator==(const Node &n) const {
        return std::tie(kind, text, children, span, tags) ==
               std::tie(n.kind, n.text, n.children, n.span, n.tags);
    }
};
struct Diagnostic {
    Span span;
    std::string message;
};
using Diagnostics = std::vector<Diagnostic>;
struct Limits {
    Id depth = 256, nodes = 100000;
};
namespace detail {
struct Budget {
    Limits limits;
    void visit(Id depth) {
        if (depth > limits.depth || !limits.nodes)
            throw std::length_error("AST limit exceeded");
        --limits.nodes;
    }
};
} // namespace detail
using Graph = std::map<Id, std::set<Id>>;
using Rewrite = std::function<Node(Node)>;
} // namespace firestone::front
