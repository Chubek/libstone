#include <shiba30/closure.hpp>
#include <shiba30/dependence.hpp>
#include <cassert>
#include <stdexcept>

int main() {
    shiba30::closure::captures captures;
    captures.add({"x", shiba30::closure::capture_kind::reference});
    assert(captures.find("x")->kind == shiba30::closure::capture_kind::reference);
    try { captures.add({"x"}); assert(false); }
    catch (const std::invalid_argument&) {}
    try { captures.add({""}); assert(false); }
    catch (const std::invalid_argument&) {}
    assert(captures.remove("x"));
    assert(!captures.find("x") && !captures.remove("x"));

    shiba30::dependence::graph graph(4);
    graph.add({0, 1, shiba30::dependence::kind::flow});
    graph.add({1, 2, shiba30::dependence::kind::control});
    graph.add({2, 1});
    assert(graph.reachable(0, 2) && graph.reachable(2, 2));
    assert(!graph.reachable(2, 0) && !graph.reachable(0, 3));
    try { graph.add({0, 4}); assert(false); }
    catch (const std::out_of_range&) {}
    assert(graph.edges().size() == 3);
    try { graph.reachable(4, 0); assert(false); }
    catch (const std::out_of_range&) {}
}
