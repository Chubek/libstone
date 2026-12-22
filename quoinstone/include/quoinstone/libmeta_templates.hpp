#pragma once

#include <quoinstone/document.hpp>
#include <libmeta/ParametricMacros.hpp>

namespace quoinstone::libmeta {

// Register a structural TeX command whose positional arguments are substituted
// into a LibMeta syntax template. Use unquote(identifier(parameter)) for a
// scalar hole. Arguments are syntax subtrees, not strings: copying them through
// LibMeta retains expansion provenance and lexical scopes.
//
// This does not define a TeX token macro or change token-level substitution.
// The compiler's existing structural expansion limits still apply. Arity is
// limited by Compiler::define; malformed templates fail at registration.
inline void define_template(document::Compiler& compiler, std::string name,
                            std::vector<std::string> parameters,
                            firestone::meta::Syntax body) {
    const auto arity = parameters.size();
    firestone::meta::ParametricMacro macro(
        std::move(parameters), firestone::meta::SyntaxTemplate(std::move(body)));
    compiler.define(std::move(name), arity, std::move(macro));
}

} // namespace quoinstone::libmeta
