#include <asdl/rewrite.hpp>
#include <iostream>
#include <initializer_list>
#include <stdexcept>

namespace rw = asdl::rewrite;
namespace {
std::size_t checks = 0;
void check(bool value) {
    ++checks;
    if (!value) throw std::runtime_error("ASDL e-graph check " + std::to_string(checks) + " failed");
}
void rejects(auto fn) {
    ++checks;
    try { fn(); }
    catch (const std::exception&) { return; }
    throw std::runtime_error("ASDL e-graph failure expected at check " + std::to_string(checks));
}
rw::Term atom(std::string value) { return {std::move(value), {}, false}; }
rw::Term list(std::initializer_list<rw::Term> children) { return {{}, children, true}; }
rw::Term call(std::string name, std::initializer_list<rw::Term> children) {
    auto t = list({atom(std::move(name))});
    t.children.insert(t.children.end(), children.begin(), children.end());
    return t;
}
}
int main() try {
    const auto x = atom("x"), y = atom("y"), z = atom("0");
    const auto vx = atom("?x"), vy = atom("?y");
    std::vector<rw::Rule> add_rules{
        {call("Add", {vx, vy}), call("Add", {vy, vx})},
        {call("Add", {z, vx}), vx}
    };
    // Commutativity is not itself a reduction, but enables the second rule.
    check(rw::egraph(call("Add", {x, z}), add_rules) == x);
    check(rw::egraph(call("Add", {call("Add", {z, x}), z}), add_rules) == x);
    check(rw::egraph(call("Add", {x, y}), add_rules) == call("Add", {x, y}));
    // Repeated variables must compare e-classes, not syntactic terms.
    const auto fx = call("f", {x}), gx = call("g", {x});
    const std::vector<rw::Rule> congruence{
        {call("f", {vx}), call("g", {vx})},
        {call("Pair", {vx, vx}), call("Same", {vx})}
    };
    const auto result = rw::egraph(call("Pair", {fx, gx}), congruence);
    check(result == call("Same", {fx}) || result == call("Same", {gx}));
    for (int i = 0; i < 50; ++i) check(rw::egraph(call("Pair", {fx, gx}), congruence) == result);
    check(rw::egraph(call("Pair", {fx, call("g", {y})}), congruence).children.front() == atom("Pair"));
    const std::vector<rw::Rule> subtract{{call("Sub", {vx, vx}), z}};
    check(rw::egraph(call("Sub", {x, y}), subtract) == call("Sub", {x, y}));
    check(rw::egraph(call("Sub", {x, x}), subtract) == z);
    // Distinct empty lists, literal atoms, nullary operators and ?-prefixed
    // input atoms. The latter are concrete literals only in the input tree.
    const std::vector<rw::Rule> no_match{{atom("missing"), atom("unused")}};
    check(rw::egraph(list({}), no_match) == list({}));
    check(rw::egraph(call("", {}), no_match) == call("", {}));
    check(rw::egraph(atom(""), no_match) == atom(""));
    check(rw::egraph(atom("empty-list"), no_match) == atom("empty-list"));
    check(rw::egraph(atom("head:f"), no_match) == atom("head:f"));
    check(rw::egraph(atom("?x"), no_match) == atom("?x"));
    check(rw::egraph(atom(std::string("a\0b", 3)), no_match) == atom(std::string("a\0b", 3)));
    // A positive extraction cost must break cycles rather than expand them.
    check(rw::egraph(call("f", {x}), {{call("f", {vx}), vx}}) == x);
    check(rw::egraph(x, {{vx, call("f", {vx})}}) == x);
    // A reverse-listed rewrite chain needs multiple rounds. Round exhaustion
    // returns the best finite representative found so far, not an arbitrary
    // textual fallback.
    const std::vector<rw::Rule> chain{
        {call("g", {vx}), vx}, {call("f", {vx}), call("g", {vx})}
    };
    check(rw::egraph(fx, chain) == x);
    auto limits = rw::Limits{};
    limits.rounds = 0;
    check(rw::egraph(fx, chain, limits) == fx);
    limits.rounds = 1;
    check(rw::egraph(fx, chain, limits) != x);
    // Adversarial shape/variable validation is upfront, even for no matches.
    rejects([&] { (void)rw::egraph(x, {{atom("absent"), vx}}); });
    rejects([&] { (void)rw::egraph(x, {{atom("?"), x}}); });
    rejects([&] { (void)rw::egraph(x, {{list({vx,x}), x}}); });
    rejects([&] { (void)rw::egraph(x, {{vx, list({vx,x})}}); });
    rejects([&] { (void)rw::egraph(list({list({}),x}), no_match); });
    rejects([&] { (void)rw::egraph(rw::Term{"bad", {}, true}, no_match); });
    rejects([&] { (void)rw::egraph(rw::Term{"bad", {x}, false}, no_match); });
    limits = {};
    limits.nodes = 2;
    rejects([&] { (void)rw::egraph(fx, no_match, limits); });
    rejects([&] { (void)rw::egraph(x, add_rules, limits); });
    limits = {};
    limits.depth = 1;
    rejects([&] { (void)rw::egraph(fx, no_match, limits); });
    limits = {};
    limits.steps = 1;
    rejects([&] { (void)rw::egraph(fx, chain, limits); });
    // Input trees satisfying the syntactic budget may still saturate beyond
    // the enode budget. Check that the provider fails rather than falling back.
    limits = {};
    limits.nodes = 12;
    rejects([&] {
        (void)rw::egraph(call("f", {x}), {{call("f", {vx}), call("f", {call("g", {vx})})}}, limits);
    });
    for (int i = 0; i < 100; ++i) {
        const auto leaf = atom(std::to_string(i));
        const auto tree = call("Add", {call("Add", {z, leaf}), z});
        check(rw::egraph(tree, add_rules) == leaf);
    }
    std::cout << checks << " EquinoxNG ASDL rewrite checks passed\n";
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
