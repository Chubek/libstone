#include "libfront/ASTAdapter.hpp"
#include "libfront/ASTBuilder.hpp"
#include "libfront/ASTTagger.hpp"
#include "libfront/ListenerTemplate.hpp"
#include "libfront/VisitorTemplate.hpp"
#include <cassert>

using namespace firestone::front;

template <class Exception, class F> void rejects(F f) {
    try {
        f();
    } catch (const Exception &) {
        return;
    }
    throw std::runtime_error("expected exception");
}

// This range borrows from its source and yields each child by value.
struct Chain {
    Id remaining;
    struct Sentinel {};
    struct Iterator {
        const Id *remaining;
        Chain operator*() const { return {*remaining - 1}; }
        void operator++() { remaining = nullptr; }
        bool operator!=(Sentinel) const { return remaining && *remaining; }
    };
    struct Children {
        const Id *remaining;
        Iterator begin() const { return {remaining}; }
        Sentinel end() const { return {}; }
    };
};

int main() {
    Node tree = ASTBuilder::make("root", {}, {ASTBuilder::make("a", {}, {ASTBuilder::name("x")}),
                                               ASTBuilder::name("b")});
    std::string order;
    visit(tree, [&](const Node &n) {
        order += n.kind + " ";
        return n.kind != "a";
    });
    assert(order == "root a name ");
    struct Listener {
        std::string events;
        void enter(const Node &n) { events += "+" + n.kind + " "; }
        void leave(const Node &n) { events += "-" + n.kind + " "; }
    } listener;
    listen(tree, listener);
    assert(listener.events == "+root +a +name -name -a +name -name -root ");

    order.clear();
    Node transformed = transform(tree, [&](Node n) {
        order += n.kind + " ";
        n.tags["done"] = "yes";
        if (!n.children.empty())
            assert(n.children[0].tags.count("done"));
        return n;
    });
    assert(order == "name a name root ");
    assert(transformed.tags.count("done") && tree.tags.empty());
    rejects<std::length_error>([&] { transform(tree, [](Node n) { return n; }, {1, 10}); });
    rejects<std::length_error>([&] { tag(tree, [](const Node &) { return Tags{}; }, {10, 3}); });
    rejects<std::length_error>([&] { visit(tree, [](const Node &) { return true; }, {10, 3}); });
    rejects<std::length_error>([&] { listen(tree, listener, {0, 10}); });

    auto describe = [](const Node &n) { return Node{n.kind, n.text, {}, n.span, n.tags}; };
    auto children = [](const Node &n) { return n.children; };
    assert(adapt(tree, describe, children) == tree);
    rejects<std::invalid_argument>([&] { adapt(tree, [](const Node &n) { return n; }, children); });
    rejects<std::length_error>([&] { adapt(tree, describe, children, {10, 3}); });

    Node deep = ASTBuilder::name("leaf");
    for (int i = 0; i < 5000; ++i) {
        std::vector<Node> child;
        child.push_back(std::move(deep));
        deep = ASTBuilder::make("nested", {}, std::move(child));
    }
    Id count = 0;
    visit(deep, [&](const Node &) { ++count; return true; }, {5000, 5001});
    assert(count == 5001);
    auto copy = transform(deep, [](Node n) { return n; }, {5000, 5001});
    struct Counter {
        Id enters = 0, leaves = 0;
        void enter(const Node &) { ++enters; }
        void leave(const Node &) { ++leaves; }
    } counter;
    listen(copy, counter, {5000, 5001});
    assert(counter.enters == 5001 && counter.leaves == 5001);

    constexpr Id depth = 50000;
    auto chain_node = [](const Chain &c) { return Node{c.remaining ? "nested" : "leaf"}; };
    auto chain_children = [](const Chain &c) { return Chain::Children{&c.remaining}; };
    auto adapted = adapt(Chain{depth}, chain_node, chain_children, {depth, depth + 1});
    count = 0;
    visit(adapted, [&](const Node &) { ++count; return true; }, {depth, depth + 1});
    assert(count == depth + 1);
    rejects<std::length_error>([&] { adapt(Chain{depth}, chain_node, chain_children, {depth - 1, depth + 1}); });
    auto branched = ASTBuilder::block({});
    branched.children.push_back(std::move(adapted));
    branched.children.push_back(adapt(Chain{depth}, chain_node, chain_children, {depth, depth + 1}));
}
