#include "libfront/Front.hpp"
#include <cassert>

using namespace firestone::front;
using B = ASTBuilder;

int main() {
    auto one = B::make("int", "1");
    auto yes = B::make("bool", "true");
    auto returning = B::block({B::make("return", "", {one})});
    auto function = [](Node value) {
        return B::make("fn", "f", {B::block({value})});
    };

    // Exiting operands must neither supply a value nor cause fallthrough.
    for (auto value : {B::make("add", "", {returning, one}),
                       B::make("not", "", {returning}),
                       B::make("load", "", {returning}),
                       B::make("if", "", {returning, yes, one}),
                       B::make("let", "x", {returning})}) {
        auto report = verify(function(value));
        assert(report.ok());
        assert(report.types[0].str() == "Int");
    }

    // A nested function's return does not exit the enclosing function.
    auto nested = B::make("fn", "g", {B::block({B::make("return", "", {one})})});
    auto outer = B::make("fn", "f", {B::block({nested, yes})});
    auto report = verify(outer);
    assert(report.ok());
    assert(report.types[0].str() == "Bool");

    // Non-exiting operands still have their ordinary type checked.
    assert(!verify(function(B::make("add", "", {yes, one}))).ok());

    // A type variable cannot also be a constructor, even when both sides
    // compare equal or it is nested inside an otherwise valid constructor.
    Type bad{"?a", {{"Int"}}};
    assert(!solve({{bad, bad}}).errors.empty());
    assert(!solve({{{"Box", {bad}}, {"?b"}}}).errors.empty());
}
