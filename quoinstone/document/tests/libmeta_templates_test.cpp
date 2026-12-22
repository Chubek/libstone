#include <quoinstone/libmeta_templates.hpp>
#include <libmeta/Unquote.hpp>

#include <iostream>
#include <stdexcept>

namespace m = firestone::meta;
using m::Syntax;

static void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

template<class Exception, class F>
static void rejects(F operation) {
    try { operation(); }
    catch (const Exception&) { return; }
    throw std::runtime_error("expected exception");
}

static Syntax hole(const char* name) {
    return m::unquote(Syntax::identifier(name));
}

int main() {
    try {
        quoinstone::document::Compiler compiler;
        quoinstone::libmeta::define_template(compiler, "twice", {"x"},
            Syntax::form("group", {hole("x"), Syntax::atom("/"), hole("x")}));
        quoinstone::libmeta::define_template(compiler, "emphasize", {"x"},
            Syntax::form("em", {hole("x")}));
        quoinstone::libmeta::define_template(compiler, "literal", {},
            Syntax::atom("constant"));

        auto document = compiler.parse(
            R"(\def\word#1{<#1>}\twice{\emphasize{\word{ok}}} \literal)");
        auto text = quoinstone::document::plain_text(document.root);
        check(text.find("<ok>/<ok> constant") != std::string::npos,
              "template arguments or TeX substitution lost");
        auto nested = compiler.parse(R"(\twice{\twice{x}})");
        check(quoinstone::document::plain_text(nested.root).find("x/x/x/x") != std::string::npos,
              "nested same-name arguments must retain provenance");

        rejects<std::invalid_argument>([&] {
            quoinstone::libmeta::define_template(compiler, "bad", {"x", "x"}, hole("x"));
        });
        rejects<std::invalid_argument>([&] {
            quoinstone::libmeta::define_template(compiler, "bad", {"x"}, hole("missing"));
        });
        rejects<std::invalid_argument>([&] {
            std::vector<std::string> parameters;
            for (int i = 0; i < 33; ++i) parameters.push_back("p" + std::to_string(i));
            quoinstone::libmeta::define_template(compiler, "bad", std::move(parameters),
                                                Syntax::atom("unused"));
        });

        // The adapter uses ParametricMacro directly, so the manager sees the
        // original copied subtrees and enforces its explicit budgets.
        m::ExpansionManager manager;
        manager.define("id", m::ParametricMacro({"x"}, m::SyntaxTemplate(hole("x"))));
        auto input = Syntax::form("id", {Syntax::form("id", {Syntax::atom("ok")})});
        check(manager.expand(input) == Syntax::atom("ok"), "forwarded nested call");
        m::ExpansionLimits limits;
        limits.max_expansions = 1;
        rejects<std::length_error>([&] { (void)manager.expand(input, 0, limits); });
        limits.max_expansions = 10;
        limits.max_nodes = 1;
        rejects<std::length_error>([&] { (void)manager.expand(input, 0, limits); });
        limits.max_nodes = 100;
        limits.max_depth = 1;
        rejects<std::length_error>([&] { (void)manager.expand(input, 0, limits); });
        std::cout << "LibMeta template integration tests passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
