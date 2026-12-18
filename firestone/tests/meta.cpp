#include "Test.hpp"

using namespace firestone::meta;

int main() {
    return test_main([] {
        ExpansionManager manager;
        const auto name = Syntax::identifier("name");
        const auto value = lift(7);
        const SyntaxTemplate identity(unquote(Syntax::identifier("x")));
        manager.define("name", ObjectMacro(value));
        manager.define("id", ParametricMacro({"x"}, identity));
        const auto inner = Syntax::form("id", {name});
        CHECK(manager.expand(Syntax::form("id", {inner})) == value);
        CHECK(manager.expand(quote(inner)) == quote(inner));

        manager.define("first", FunctionalMacro([](const SyntaxList& args) -> std::optional<Syntax> {
            if (args.size() == 2) return args.front();
            return std::nullopt;
        }));
        manager.define("discarded", ProceduralMacro([](const Syntax&, ExpansionContext&) -> Syntax {
            throw std::logic_error("discarded argument must not be expanded");
        }));
        CHECK(manager.expand(Syntax::form("first", {inner, Syntax::identifier("discarded")})) == value);

        // A newly constructed call equal to an argument still inherits the
        // hide set. A genuinely forwarded argument can expand (the id case).
        int repeat_calls = 0;
        manager.define("repeat", [&](const Syntax&, ExpansionContext&) {
            ++repeat_calls;
            return Syntax::form("repeat", {value});
        });
        const auto repeated = Syntax::form("repeat", {value});
        CHECK(manager.expand(Syntax::form("repeat", {repeated})) == repeated);
        CHECK(repeat_calls == 1);
        manager.define("a", ObjectMacro(Syntax::identifier("b")));
        manager.define("b", ObjectMacro(Syntax::identifier("a")));
        CHECK(manager.expand(Syntax::identifier("a")) == Syntax::identifier("a"));

        const SyntaxTemplate list(Syntax::form("result", {splice(Syntax::identifier("items"))}));
        manager.define("list", VariadicMacro({}, "items", list));
        CHECK(manager.expand(Syntax::form("list", {inner, name})) ==
              Syntax::form("result", {value, value}));
        CHECK(manager.expand(Syntax::form("list")) == Syntax::form("result"));

        manager.define("bind", HygienicMacro(
            [](const Syntax& call, ExpansionContext&, HygienicMacro::Introducer& introducer) {
                return Syntax::form("let", {introducer.identifier("name"),
                                            call.children.at(0), introducer.identifier("name")});
            }));
        const auto binding = Syntax::form("bind", {name});
        const auto let = manager.expand(binding);
        CHECK(let.children[0].scope != 0);
        CHECK(let.children[0] == let.children[2]);
        CHECK(let.children[1] == value);
        CHECK(manager.expand(binding).children[0] != let.children[0]);

        manager.define("name", ObjectMacro(lift(8)), 1);
        CHECK(manager.expand(name, 1) == lift(8));
        CHECK(manager.expand(name) == value);

        ExpansionManager root;
        const auto saved = Syntax::identifier("saved");
        apply_directive(XDef{"saved", name}, manager, root);
        CHECK(root.expand(saved) == value);
        CHECK(!manager.contains("saved"));
        apply_directive(EDef{"saved", name, 1}, manager);
        manager.undefine("name", 1);
        CHECK(manager.expand(saved, 1) == lift(8));

        ExpansionLimits limits;
        limits.max_expansions = 1;
        throws<std::length_error>([&] { manager.expand(inner, 0, limits); });
        CHECK(manager.expand(inner) == value);
    });
}
