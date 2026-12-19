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
    // Half-open byte offsets. Empty spans never overlap.
    bool contains(Id offset) const { return begin <= offset && offset < end; }
    bool overlaps(const Span &other) const {
        return file == other.file && begin < end && other.begin < other.end &&
               begin < other.end && other.begin < end;
    }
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

    Node() = default;
    Node(std::string kind, std::string text = {}, std::vector<Node> children = {}, Span span = {}, Tags tags = {})
        : kind(std::move(kind)), text(std::move(text)), children(std::move(children)), span(std::move(span)),
          tags(std::move(tags)) {}
    Node(const Node &other) : Node(other.kind, other.text, {}, other.span, other.tags) {
        std::vector<std::pair<const Node *, Node *>> pending;
        if (!other.children.empty())
            pending.emplace_back(&other, this);
        while (!pending.empty()) {
            auto [source, destination] = pending.back();
            pending.pop_back();
            destination->children.reserve(source->children.size());
            for (const Node &child : source->children) {
                Node &copy = destination->children.emplace_back(child.kind, child.text, std::vector<Node>{},
                                                                child.span, child.tags);
                if (!child.children.empty())
                    pending.emplace_back(&child, &copy);
            }
        }
    }
    Node(Node &&) noexcept = default;
    Node &operator=(const Node &other) {
        if (this != &other) {
            Node copy(other);
            *this = std::move(copy);
        }
        return *this;
    }
    Node &operator=(Node &&) noexcept = default;

    ~Node() {
        Node *node = this;
        for (;;) {
            if (!node->children.empty()) {
                Node &child = node->children.back();
                child.teardown_parent = node;
                node = &child;
            } else if (node != this) {
                node = node->teardown_parent;
                node->children.pop_back();
            } else {
                break;
            }
        }
    }

    bool operator==(const Node &n) const {
        auto same_node = [](const Node &a, const Node &b) {
            return a.children.size() == b.children.size() &&
                   std::tie(a.kind, a.text, a.span, a.tags) == std::tie(b.kind, b.text, b.span, b.tags);
        };
        if (this == &n)
            return true;
        if (!same_node(*this, n))
            return false;

        struct Frame {
            const Node &left, &right;
            Id next = 0;
        };
        std::vector<Frame> stack;
        if (!children.empty())
            stack.push_back({*this, n});
        while (!stack.empty()) {
            Frame &frame = stack.back();
            if (frame.next == frame.left.children.size()) {
                stack.pop_back();
                continue;
            }
            const Node &left = frame.left.children[frame.next];
            const Node &right = frame.right.children[frame.next++];
            if (!same_node(left, right))
                return false;
            if (!left.children.empty())
                stack.push_back({left, right});
        }
        return true;
    }

private:
    // Set only during teardown. Pop each node after its children are gone so
    // that destruction uses neither a recursive stack nor a heap worklist.
    Node *teardown_parent = nullptr;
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
