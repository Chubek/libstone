#include "libmeta/ExpansionManager.hpp"
#include "libmeta/FunctionalMacro.hpp"
#include "libmeta/HyiegenicMacro.hpp"
#include "libmeta/LexicalMacro.hpp"
#include "libmeta/ObjectMacro.hpp"
#include "libmeta/ParametricMacros.hpp"
#include "libmeta/VariadicMacros.hpp"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <optional>
#include <stdexcept>

using namespace firestone::meta;

template<class Exception, class F>
void expect_throw(F f) {
    bool caught = false;
    try { f(); } catch (const Exception&) { caught = true; }
    assert(caught);
}

int main() {
    ExpansionContext context;
    const auto value = Syntax::atom("value");
    const auto malformed_id = Syntax(SyntaxKind::identifier, "x", {value});
    const auto malformed_form = Syntax(SyntaxKind::form, "", {});
    ObjectMacro object(value);
    FunctionalMacro functional([](const SyntaxList& args) -> std::optional<Syntax> {
        return args.empty() ? std::nullopt : std::optional<Syntax>(args.front());
    });
    expect_throw<std::invalid_argument>([&] { (void)object(malformed_id, context); });
    expect_throw<std::invalid_argument>([&] { (void)functional(malformed_form, context); });
    FunctionalMacro invalid_result([&](const SyntaxList&) -> std::optional<Syntax> {
        return malformed_id;
    });
    expect_throw<std::invalid_argument>([&] { (void)invalid_result(Syntax::form("f"), context); });
    assert(!functional(Syntax::form("f"), context));
    assert(!object(Syntax::form("x"), context));

    LexicalMacro lexical({"a", "a"}, {"b"});
    assert((lexical({"a", "a", "a"}) == LexicalMacro::Tokens{"b", "a"}));
    expect_throw<std::invalid_argument>([] { LexicalMacro bad({}, {}); });
    HideSet original;
    auto extended = original.with("a").with("b").with("a");
    assert(!original.contains("a") && extended.contains("a") && extended.contains("b"));

    ExpansionManager manager;
    manager.define("x", object);
    manager.define("f", functional);
    assert(manager.expand(Syntax::form("f", {Syntax::identifier("x")})) == value);
    manager.define("x", ObjectMacro(Syntax::atom("stage")), 1);
    assert(manager.expand(Syntax::identifier("x"), 1) == Syntax::atom("stage"));

    // Definitions modified by callbacks become visible only to the next expansion.
    manager.define("change", [&](const Syntax&, ExpansionContext&) -> std::optional<Syntax> {
        manager.define("x", ObjectMacro(Syntax::atom("new")));
        return Syntax::identifier("x");
    });
    assert(manager.expand(Syntax::identifier("change")) == value);
    assert(manager.expand(Syntax::identifier("x")) == Syntax::atom("new"));

    manager.define("reenter", [&](const Syntax&, ExpansionContext&) -> std::optional<Syntax> {
        return manager.expand(value);
    });
    expect_throw<std::logic_error>([&] { manager.expand(Syntax::identifier("reenter")); });
    assert(manager.expand(value) == value);

    ExpansionLimits limits;
    limits.max_depth = 0;
    expect_throw<std::length_error>([&] { manager.expand(Syntax::form("f", {value}), 0, limits); });
    assert(manager.expand(value, 0, limits) == value);
    limits.max_depth = 1;
    limits.max_nodes = 1;
    expect_throw<std::length_error>([&] { manager.expand(Syntax::form("f", {value}), 0, limits); });
    limits.max_nodes = 10;
    limits.max_expansions = 0;
    expect_throw<std::length_error>([&] { manager.expand(Syntax::form("f"), 0, limits); });

    const Syntax unquote(SyntaxKind::unquote, "", {Syntax::identifier("x")});
    expect_throw<std::invalid_argument>([&] { manager.expand(unquote); });
    const Syntax quoted(SyntaxKind::quote, "", {unquote});
    assert(manager.expand(quoted) == quoted);

    const SyntaxTemplate scalar(unquote);
    ParametricMacro identity({"x"}, scalar);
    assert(identity(Syntax::form("id", {value}), context) == value);
    assert(!identity(Syntax::form("id"), context));
    const Syntax splice(SyntaxKind::splice, "", {Syntax::identifier("rest")});
    VariadicMacro list({}, "rest", SyntaxTemplate(Syntax::form("list", {splice})));
    assert(list(Syntax::form("v", {value, value}), context)
           == Syntax::form("list", {value, value}));
    expect_throw<std::invalid_argument>([&] { VariadicMacro bad({"rest"}, "rest", scalar); });

    HygienicMacro hygienic([](const Syntax&, ExpansionContext&, HygienicMacro::Introducer& intro) {
        return Syntax::form("pair", {intro.identifier("local"), intro.identifier("local")});
    });
    auto first = *hygienic(Syntax::form("h"), context);
    auto second = *hygienic(Syntax::form("h"), context);
    assert(first.children[0] == first.children[1]);
    assert(first.children[0].scope != second.children[0].scope);
}
