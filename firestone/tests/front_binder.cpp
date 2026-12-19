#include "libfront/ASTBuilder.hpp"
#include "libfront/Resolver.hpp"
#include <cassert>

using namespace firestone::front;
using B = ASTBuilder;

static Node function(const char *name, Node body) {
    return B::make("fn", name, {B::block({std::move(body)})});
}

int main() {
    auto one = B::make("int", "1");
    auto seq = [](std::vector<Node> children) { return B::make("seq", "", std::move(children)); };

    // Hoisting crosses arbitrarily nested sequences, in both directions.
    auto tree = B::block({B::call("f", {}),
                          seq({function("f", B::call("g", {})),
                               seq({function("g", B::call("f", {}))})})});
    auto p = bind(tree);
    assert(p.errors.empty());
    assert(p[1].target == 3);
    assert(p[5].target == 7);
    assert(p[9].target == 3);
    auto refs = references(p);
    assert(refs.at(3) == std::vector<Id>({1, 9}));
    assert(refs.at(7) == std::vector<Id>({5}));

    // Hoisting stops at a block, but duplicates across sequences share a scope.
    p = bind(B::block({B::call("f", {}), B::block({function("f", one)})}));
    assert(!p.errors.empty() && p[1].target == none);
    p = bind(seq({function("f", one), seq({function("f", one)})}));
    assert(p.errors.size() == 1);

    // Let initializers resolve before the new binding becomes visible.
    p = bind(B::block({B::make("let", "x", {one}),
                       B::block({B::make("let", "x", {B::name("x")}), B::name("x")})}));
    assert(p.errors.empty() && p[5].target == 1 && p[6].target == 4);

    p = bind(B::make("move", "", {one}));
    assert(p.errors.size() == 1);
    p = bind(B::block({B::make("let", "x", {one}), B::make("move", "", {B::name("x")})}));
    assert(p.errors.empty());

    VariableEnv env;
    assert(env.declare("x", 1));
    assert(!env.declare("x", 2));
    env.push();
    assert(env.declare("x", 3) && env.lookup("x") == 3);
    env.pop();
    assert(env.lookup("x") == 1 && env.lookup("missing") == none);
    try {
        env.pop();
        assert(false);
    } catch (const std::logic_error &) {
    }
}
