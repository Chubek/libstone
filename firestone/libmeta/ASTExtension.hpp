#pragma once

#include "Common.hpp"
#include "ExpansionManager.hpp"

#include <stdexcept>
#include <string>
#include <utility>

namespace firestone::meta {

namespace detail {

inline std::string ast_extension_head(const std::string& name) {
    if (name.empty()) throw std::invalid_argument("empty AST extension name");
    return '%' + name;
}

} // namespace detail

// An unmarked `%name` form is an extension invocation. An unmarked `%name`
// identifier also invokes the extension, with no payload children.
inline Syntax make_ast_extension(const std::string& name, SyntaxList children = {}) {
    return Syntax::form(detail::ast_extension_head(name), std::move(children));
}

class ASTExtensions {
public:
    // The callback receives the invocation as written, including its `%name`
    // text and any payload children. Returning nullopt declines the invocation.
    void define(std::string name, Macro extension, Stage stage = 0) {
        manager_.define(detail::ast_extension_head(name), std::move(extension), stage);
    }

    bool undefine(const std::string& name, Stage stage = 0) {
        return manager_.undefine(detail::ast_extension_head(name), stage);
    }

    bool contains(const std::string& name, Stage stage = 0) const {
        return manager_.contains(detail::ast_extension_head(name), stage);
    }

    // Uses the manager's traversal, quotation rules and expansion limits.
    Syntax expand(const Syntax& syntax, Stage stage = 0, ExpansionLimits limits = {}) const {
        return manager_.expand(syntax, stage, limits);
    }

private:
    ExpansionManager manager_;
};

} // namespace firestone::meta
