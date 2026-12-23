#include <shiba30/dominance.hpp>
#include <shiba30/environ.hpp>
#include <cassert>
#include <memory>

int main() {
    using namespace shiba30;
    std::vector<edge> edges{{0,1,"cfg"}, {0,2,"cfg"}, {1,3,"cfg"},
                            {2,3,"cfg"}, {3,4,"cfg"}, {4,3,"cfg"},
                            {9,3,"cfg"}, {0,4,"data"}};
    dominance d(0, edges, "cfg");
    assert(d.dominates(0, 4) && d.dominates(3, 4));
    assert(!d.dominates(1, 3) && !d.reachable(9));
    assert(d.immediate_dominator(3) == 0);
    assert(d.immediate_dominator(4) == 3);
    assert(!d.immediate_dominator(0) && !d.immediate_dominator(9));
    dominance single(7, {}, "cfg");
    assert(single.dominates(7, 7));

    environment<std::unique_ptr<int>> env;
    assert(env.define("x", std::make_unique<int>(1)));
    assert(!env.define("x", std::make_unique<int>(2)));
    env.push_scope();
    assert(env.define("x", std::make_unique<int>(3)));
    assert(**env.find("x") == 3);
    assert(env.erase("x"));
    assert(**env.find("x") == 1);
    env.pop_scope();
    assert(!env.find("missing"));
    try { env.pop_scope(); assert(false); }
    catch (const std::logic_error&) {}
}
