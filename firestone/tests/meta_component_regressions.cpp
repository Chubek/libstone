#include "../libmeta/ExpansionManager.hpp"
#include "../libmeta/PatternMacros.hpp"
#include "../libmeta/ProceduralMacro.hpp"
#include "../libmeta/Rewrite.hpp"
#include "../libmeta/StageBased.hpp"
#include "../libmeta/Templates.hpp"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>

using namespace firestone::meta;

int main() {
    // Constructing a template from a forwarded argument must not turn its
    // form head into newly generated syntax subject to the caller's hide set.
    ExpansionManager manager;
    int calls = 0;
    manager.define("forward", [&](const Syntax& call, ExpansionContext&) -> Syntax {
        ++calls;
        if (call.children.empty()) return Syntax::atom("done");
        return SyntaxTemplate(call.children.front()).instantiate({});
    });
    assert(manager.expand(Syntax::form("forward", {Syntax::form("forward")})) ==
           Syntax::atom("done"));
    assert(calls == 2);

    auto pair = SyntaxPattern::form("pair", {SyntaxPattern::capture("x"),
                                               SyntaxPattern::capture("x")});
    assert(match(pair, Syntax::form("pair", {Syntax::atom("a"), Syntax::atom("a")})));
    assert(!match(pair, Syntax::form("pair", {Syntax::atom("a"), Syntax::atom("b")})));

    SyntaxRewriter rewriter;
    rewriter.add_rule({"unwrap", SyntaxPattern::form("wrap", {SyntaxPattern::capture("x")}),
                       SyntaxPattern::capture("x")});
    auto result = rewriter.run(Syntax::form("wrap", {Syntax::atom("a")}));
    assert(result.syntax == Syntax::atom("a") && result.applications == 1);
    result = rewriter.run(Syntax::form("wrap", {Syntax::atom("a")}), 10, 0);
    assert(result.stop == firestone::rewrite::RewriteStop::ApplicationLimit);
    bool threw = false;
    try {
        rewriter.run(Syntax::atom("a"), 1, 1, static_cast<firestone::rewrite::RewriteOrder>(42));
    } catch (const std::invalid_argument&) { threw = true; }
    assert(threw);

    ExpansionContext context;
    ProceduralMacro invalid([](const Syntax&, ExpansionContext&) {
        return Syntax(SyntaxKind::identifier, "", {});
    });
    threw = false;
    try { (void)invalid(Syntax::atom("a"), context); }
    catch (const std::invalid_argument&) { threw = true; }
    assert(threw);

    manager.define("stage", [](const Syntax&, ExpansionContext& ctx) {
        return Syntax::atom(std::to_string(ctx.stage));
    }, 2);
    assert(expand_stages(manager, Syntax::identifier("stage"), {1, 2}) == Syntax::atom("2"));
}
