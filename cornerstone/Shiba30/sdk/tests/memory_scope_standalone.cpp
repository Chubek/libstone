#include <shiba30/memory.hpp>
#include <shiba30/scope.hpp>
#include <cassert>
#include <limits>

int main() {
    shiba30::scope_tree<int> scopes;
    auto outer = scopes.add(scopes.root());
    auto inner = scopes.add(outer);
    auto sibling = scopes.add(scopes.root());
    assert(scopes.declare(scopes.root(), "x", 1));
    assert(scopes.declare(outer, "x", 2));
    assert(!scopes.declare(outer, "x", 3));
    assert(scopes.lookup(inner, "x")->scope == outer);
    assert(*scopes.lookup(inner, "x")->value == 2);
    assert(*scopes.lookup(sibling, "x")->value == 1);
    assert(!scopes.lookup(inner, "missing"));
    try { scopes.add(99); assert(false); } catch (const shiba30::error&) {}

    shiba30::memory_objects memory;
    auto a = memory.add("a", 16);
    auto b = memory.add("b");
    using overlap = shiba30::memory_objects::overlap;
    using region = shiba30::memory_objects::region;
    assert(memory.compare({a, 0, 8}, {a, 7, 2}) == overlap::yes);
    assert(memory.compare({a, 0, 8}, {a, 8, 8}) == overlap::no);
    assert(memory.compare({a, 0, 8}, {a, 8, {}}) == overlap::no);
    assert(memory.compare({a, 8, {}}, {a, 0, 8}) == overlap::no);
    assert(memory.compare({a, 7, {}}, {a, 0, 8}) == overlap::unknown);
    assert(memory.compare({a, 0, 8}, {b, 0, 8}) == overlap::no);
    assert(memory.compare({a, {}, 8}, {a, 0, 8}) == overlap::unknown);
    assert(memory.compare({{}, {}, {}}, {a, 0, 8}) == overlap::unknown);
    assert(memory.compare({{}, {}, 0}, {a, 0, 8}) == overlap::no);
    auto max = std::numeric_limits<size_t>::max();
    assert(memory.compare({b, max - 1, 4}, {b, max, 1}) == overlap::yes);
    memory.validate({a, 16, 0});
    memory.validate({a, {}, 16});
    try { memory.validate({a, 15, 2}); assert(false); } catch (const shiba30::error&) {}
    try { memory.validate({a, {}, 17}); assert(false); } catch (const shiba30::error&) {}
    try { memory.compare(region{99, 0, 1}, {a, 0, 1}); assert(false); }
    catch (const shiba30::error&) {}
}
