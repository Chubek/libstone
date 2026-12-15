#include <postscript/interpreter.hpp>
#include <cassert>

int main() {
    using quoinstone::postscript::evaluate;
    auto underflow = evaluate("42 if");
    assert(underflow.error == "stackunderflow" && underflow.stack == "42");
    auto badtype = evaluate("42 1 {} if");
    assert(badtype.error == "typecheck");
    assert(badtype.stack.substr(0, 4) == "42 1");
    auto overflow = evaluate("1 2", 1);
    assert(overflow.error == "stackoverflow" && overflow.stack == "1");
    auto loopoverflow = evaluate("0 1 4 {} for", 4);
    assert(loopoverflow.error == "stackoverflow" && loopoverflow.stack == "0 1 2 3");
    auto caught = evaluate("{ 9 pop pop } stopped");
    assert(caught.error.empty() && caught.stack == "true");
}
