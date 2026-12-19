#include "libfront/Front.hpp"
#include <cassert>

using namespace firestone::front;
using B = ASTBuilder;

int main() {
    auto one = B::make("int", "1");
    auto x = B::name("x");
    auto let_x = B::make("let", "x", {one});
    auto borrow_x = B::make("borrow", "", {x});
    auto inner = B::make("fn", "inner", {B::block({
        B::make("print", "", {B::name("ref")}), one
    })});
    auto outer = B::make("fn", "outer", {B::block({
        let_x, B::make("let", "ref", {borrow_x}), inner, one
    })});
    auto p = bind(outer);
    assert(p.errors.empty());
    Id borrow = none, ref = none, nested = none;
    for (Id i = 0; i < p.nodes.size(); ++i) {
        if (p[i].kind == "borrow") borrow = i;
        if (p[i].kind == "let" && p[i].text == "ref") ref = i;
        if (p[i].kind == "fn" && p[i].text == "inner") nested = i;
    }
    assert(captures(p).at(nested).count(ref));
    assert(escaping(p).count(borrow));
    assert(lifetimes(p).at(ref).escapes);
    assert(!check_borrows(p).empty());

    // Hoisted function bodies are not evaluated at their textual position.
    auto move_x = B::make("move", "", {x});
    auto f = B::make("fn", "f", {B::block({x})});
    auto tree = B::block({let_x, move_x, f, B::make("assign", "x", {one}),
                          B::call("f", {})});
    p = bind(tree);
    assert(p.errors.empty());
    assert(check_moves(p).empty());
    tree = B::block({let_x, move_x, f, B::call("f", {})});
    p = bind(tree);
    assert(p.errors.empty());
    assert(check_moves(p).size() == 1);

    // Moves inside a function remain independently checked.
    auto bad = B::make("fn", "bad", {B::make("param", "x"),
                                     B::block({move_x, x})});
    p = bind(bad);
    assert(p.errors.empty());
    assert(check_moves(p).size() == 1);
}
