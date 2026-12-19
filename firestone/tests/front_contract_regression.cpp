#include "libfront/ASTVerifier.hpp"
#include <cassert>

using namespace firestone::front;

template <class F> void exceeds_limit(F f) {
    try {
        f();
    } catch (const std::length_error &) {
        return;
    }
    assert(false && "expected a limit error");
}

int main() {
    auto contract = core_contract();
    assert(contract.at("fn").check(Node{"fn", "f", {}}) == "function needs a block body");
    contract["fn"].min = 0;
    assert(verify_ast(Node{"fn", "f", {}}, contract).at(0).message == "function needs a block body");

    Node tree{"block", "", {Node{"int", "bad", {}}, Node{"unknown", "", {}}}};
    tree.children[0].span = {"test", 4, 3};
    auto errors = verify_ast(tree);
    assert(errors.size() == 3);
    assert(errors[0].message == "reversed span" && errors[0].span == tree.children[0].span);
    assert(errors[1].message == "invalid integer");
    assert(errors[2].message == "unknown node: unknown");
    assert(verify_ast(tree, contract, {1, 3}).size() == 3);
    exceeds_limit([&] { verify_ast(tree, contract, {0, 3}); });
    exceeds_limit([&] { verify_ast(tree, contract, {1, 2}); });
    exceeds_limit([&] { verify_ast(tree, contract, {1, 0}); });

    Node deep{"block", "", {}};
    Node *tail = &deep;
    constexpr Id depth = 50000;
    for (Id i = 0; i < depth; ++i) {
        tail->children.emplace_back();
        tail = &tail->children.back();
        tail->kind = "block";
    }
    assert(verify_ast(deep, contract, {depth, depth + 1}).empty());
    exceeds_limit([&] { verify_ast(deep, contract, {depth - 1, depth + 1}); });
}
