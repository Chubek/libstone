#pragma once
#include "Core.hpp"

namespace Firestone::proof {
enum class Sort { Bool, Int, Nat, BitVector, Named, Arrow };
class Type {
    struct Node;
    std::shared_ptr<const Node> n_;
    explicit Type(std::shared_ptr<const Node> n) : n_(std::move(n)) {}
    static Type make(Sort, std::string, std::size_t, std::vector<Type>);
public:
    Type() = delete;
    Type(const Type&) = default;
    Type& operator=(const Type&) = default;
    static Type boolean() { return make(Sort::Bool, {}, 0, {}); }
    static Type integer() { return make(Sort::Int, {}, 0, {}); }
    static Type natural() { return make(Sort::Nat, {}, 0, {}); }
    static Type bits(std::size_t width) {
        require(width != 0 && width <= 4096, "invalid bitvector width");
        return make(Sort::BitVector, {}, width, {});
    }
    static Type named(std::string name) {
        check_name(name); return make(Sort::Named, std::move(name), 0, {});
    }
    static Type arrow(Type a, Type b) { return make(Sort::Arrow, {}, 0, {std::move(a), std::move(b)}); }
    Sort kind() const;
    const std::string& name() const;
    std::size_t width() const;
    const std::vector<Type>& children() const;
    const std::string& key() const;
    std::size_t depth() const;
    friend bool operator==(const Type& a, const Type& b) { return a.key() == b.key(); }
    friend bool operator!=(const Type& a, const Type& b) { return !(a == b); }
    friend bool operator<(const Type& a, const Type& b) { return a.key() < b.key(); }
};
struct Type::Node {
    Sort kind; std::string name; std::size_t width; std::vector<Type> children;
    std::string key; std::size_t depth;
};
inline Type Type::make(Sort kind, std::string name, std::size_t width, std::vector<Type> children) {
    std::string key = std::to_string(static_cast<unsigned>(kind)) + ";";
    field(key, name); field(key, std::to_string(width));
    std::size_t depth = 1;
    for (const auto& child : children) {
        depth = std::max(depth, child.depth() + 1);
        bounded(key.size() + child.key().size() <= structural_limit, "type size limit");
        field(key, child.key());
    }
    bounded(depth <= structural_depth && key.size() <= structural_limit, "type structural limit");
    return Type(std::make_shared<Node>(Node{kind, std::move(name), width, std::move(children), std::move(key), depth}));
}
inline Sort Type::kind() const { return n_->kind; }
inline const std::string& Type::name() const { return n_->name; }
inline std::size_t Type::width() const { return n_->width; }
inline const std::vector<Type>& Type::children() const { return n_->children; }
inline const std::string& Type::key() const { return n_->key; }
inline std::size_t Type::depth() const { return n_->depth; }
struct Symbol {
    std::string name;
    Type type;
};
}
