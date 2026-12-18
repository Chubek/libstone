#include "../libmeta/ASTExtension.hpp"
#include "../libmeta/Lift.hpp"
#include "../libmeta/Protocol.hpp"
#include "../libmeta/Quote.hpp"
#include "../libmeta/Splice.hpp"
#include "../libmeta/Unquote.hpp"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <stdexcept>

using namespace firestone::meta;

template <typename F>
void expect_invalid(F&& f) {
    bool caught = false;
    try { f(); } catch (const std::invalid_argument&) { caught = true; }
    assert(caught);
}

int main() {
    const auto x = Syntax::identifier("x");
    const auto y = Syntax::identifier("y", 7);
    const auto value = lift(42);
    assert(lift(true) == Syntax::atom("true"));
    expect_invalid([] { lift(static_cast<const char*>(nullptr)); });

    assert(quasiquote(x, {}) == x);
    expect_invalid([&] { quasiquote(unquote(x), {}); });
    expect_invalid([&] { quasiquote(Syntax::form("f", {splice(x)}), {}); });
    expect_invalid([&] { quasiquote(splice(x), {}); });

    int evaluations = 0;
    QuoteEvaluator evaluator = [&](const Syntax& expression) -> QuoteValue {
        ++evaluations;
        if (expression == x) return value;
        return SyntaxList{y, value};
    };
    auto body = Syntax::form("f", {unquote(x), splice(y), quote(unquote(x))});
    assert(quasiquote(body, evaluator) ==
           Syntax::form("f", {value, y, value, quote(unquote(x))}));
    assert(evaluations == 2);
    expect_invalid([&] { quasiquote(unquote(y), evaluator); });
    expect_invalid([&] { quasiquote(Syntax::form("f", {splice(x)}), evaluator); });

    // A quasiquoted forwarded argument retains its own hide set, so its
    // head can expand even when it has the same name as the outer call.
    ExpansionManager manager;
    manager.define("pass", [](const Syntax& call, ExpansionContext&) -> std::optional<Syntax> {
        if (call.children.empty()) return lift(9);
        return quasiquote(call.children.front(), {});
    });
    assert(manager.expand(Syntax::form("pass", {Syntax::form("pass")})) == lift(9));

    ASTExtensions extensions;
    extensions.define("test", [](const Syntax& call, ExpansionContext& context)
        -> std::optional<Syntax> {
        assert(context.stage == 3);
        return call.children.at(0);
    }, 3);
    assert(extensions.contains("test", 3));
    assert(extensions.expand(make_ast_extension("test", {value}), 3) == value);
    assert(extensions.undefine("test", 3));
    expect_invalid([&] { extensions.contains(""); });

    MetaClass schema(Syntax::identifier("Record"), {{x, std::nullopt}, {y, value}});
    MetaObject object(schema, {{x, lift(1)}});
    assert(*object.find(x) == lift(1));
    assert(*object.find(y) == value);
    assert(object.find(Syntax::identifier("y")) == nullptr);
    expect_invalid([&] { MetaObject missing(schema); });
    expect_invalid([&] { MetaObject duplicate(schema, {{x, value}, {x, value}}); });
    expect_invalid([&] { MetaClass duplicate(x, {{x, {}}, {x, {}}}); });

    Protocol protocol(Syntax::identifier("P"), {y},
        [](const Syntax& reflected, ExpansionContext& context) -> std::optional<Syntax> {
            assert(context.stage == 2);
            return reflected;
        });
    ExpansionContext context{2};
    assert(protocol.matches(schema));
    assert(protocol.expand(object, context) == object.reflect());
    assert(!Protocol(x, {Syntax::identifier("missing")}).matches(schema));
    expect_invalid([&] { Protocol duplicate(x, {x, x}); });
}
