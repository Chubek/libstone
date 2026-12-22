#include <MLVM/dialect/sdk.hpp>

#include <cassert>
#include <stdexcept>

using namespace mlvm::dialect;
using firestone::meta::Syntax;

template<class F> void rejects(F f) {
    bool rejected = false;
    try { f(); } catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);
}

int main() {
    rejects([] { Dialect bad("bad.name"); });
    Dialect dialect("calc");
    Operation add{"calc.add", {"i32", "i32"}, {"i32"}, 0, 0, {"pure"}};
    dialect.add(add);
    rejects([&] { dialect.add(add); });
    rejects([&] { dialect.add({"other.op", {}, {}, 0, 0, {"pure"}}); });
    rejects([&] { dialect.add({"calc.no_effects", {}, {}, 0, 0, {}}); });
    rejects([&] { dialect.add({"calc.bad", {}, {}, 0, 0, {"pure", "io"}}); });
    rejects([&] { dialect.add({"calc.bad", {""}, {}, 0, 0, {"io"}}); });
    assert(dialect.operations().size() == 1);
    Instance instance{"calc.add", {"i32", "i32"}, {"i32"}, 0, 0};
    assert(dialect.verify(instance).empty());
    instance.operands[1] = "i64";
    assert(!dialect.verify(instance).empty());
    instance.operands[1] = "i32";
    instance.regions = 1;
    assert(!dialect.verify(instance).empty());
    instance.name = "calc.missing";
    assert(!dialect.verify(instance).empty());
    rejects([&] { dialect.reflect(instance.name); });
    auto metadata = dialect.reflect("calc.add");
    assert(*metadata.find(Syntax::identifier("name")) == Syntax::atom("calc.add"));
    assert(metadata.find(Syntax::identifier("effects"))->children[0] == Syntax::atom("pure"));
    assert(metadata.reflect().text == "meta-object");
}
