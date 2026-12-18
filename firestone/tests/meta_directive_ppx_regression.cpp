#include "../libmeta/Directives.hpp"
#include "../libmeta/PPX.hpp"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <stdexcept>
#include <string>
#include <vector>

using namespace firestone::meta;

int main() {
    PPXPipeline pipeline;
    std::vector<std::string> calls;
    pipeline.add([&](Syntax syntax, ExpansionContext& context) {
        assert(context.stage == 3);
        calls.push_back("first");
        pipeline = PPXPipeline{};
        pipeline.add([&](Syntax value, ExpansionContext&) {
            calls.push_back("new");
            return value;
        });
        return syntax;
    });
    pipeline.add([&](Syntax syntax, ExpansionContext&) {
        calls.push_back("second");
        return syntax;
    });
    pipeline.run(Syntax::atom("x"), 3);
    assert((calls == std::vector<std::string>{"first", "second"}));
    pipeline.run(Syntax::atom("x"));
    assert((calls == std::vector<std::string>{"first", "second", "new"}));

    PPXPipeline reentrant;
    std::vector<int> order;
    bool nested = false;
    reentrant.add([&](Syntax syntax, ExpansionContext&) {
        order.push_back(1);
        if (!nested) {
            nested = true;
            reentrant.add([&](Syntax value, ExpansionContext&) {
                order.push_back(2);
                return value;
            });
            reentrant.run(Syntax::atom("nested"));
        }
        return syntax;
    });
    reentrant.run(Syntax::atom("outer"));
    assert((order == std::vector<int>{1, 1, 2}));

    PPXPipeline stateful;
    stateful.add([count = 0](Syntax, ExpansionContext&) mutable {
        return Syntax::atom(std::to_string(++count));
    });
    auto copy = stateful;
    assert(stateful.run(Syntax::atom("")).text == "1");
    assert(stateful.run(Syntax::atom("")).text == "2");
    assert(copy.run(Syntax::atom("")).text == "1");

    PPXPipeline invalid;
    bool later_ran = false;
    invalid.add([](Syntax, ExpansionContext&) { return Syntax{}; });
    invalid.add([](Syntax, ExpansionContext&) {
        return Syntax{SyntaxKind::identifier, "", {}};
    });
    invalid.add([&](Syntax syntax, ExpansionContext&) {
        later_ran = true;
        return syntax;
    });
    try {
        invalid.run(Syntax::atom(""));
        assert(false);
    } catch (const std::invalid_argument&) {}
    assert(!later_ran);

    ExpansionManager current, root;
    current.define("input", [](const Syntax&, ExpansionContext&) {
        return Syntax::atom("current");
    }, 2);
    root.define("input", [](const Syntax&, ExpansionContext&) {
        return Syntax::atom("root");
    }, 2);
    XDef{"saved", Syntax::identifier("input"), 2}.apply(current, root);
    current.undefine("input", 2);
    assert(root.expand(Syntax::identifier("saved"), 2) == Syntax::atom("current"));
    assert(!current.contains("saved", 2));
    assert(root.expand(Syntax::identifier("saved")) == Syntax::identifier("saved"));

    root.define("broken", [](const Syntax&, ExpansionContext&) -> std::optional<Syntax> {
        throw std::runtime_error("expansion failed");
    });
    root.define("saved", [](const Syntax&, ExpansionContext&) {
        return Syntax::atom("old");
    });
    try {
        EDef{"saved", Syntax::identifier("broken")}.apply(root);
        assert(false);
    } catch (const std::runtime_error&) {}
    assert(root.expand(Syntax::identifier("saved")) == Syntax::atom("old"));

    const std::vector<DirectiveItem> items{
        Directive{Define{"value", [](const Syntax&, ExpansionContext&) {
            return Syntax::atom("defined");
        }}},
        Syntax::identifier("value"),
        Directive{Undefine{"value"}},
        Syntax::identifier("value")
    };
    assert((expand_directives(items, root) ==
            SyntaxList{Syntax::atom("defined"), Syntax::identifier("value")}));
}
