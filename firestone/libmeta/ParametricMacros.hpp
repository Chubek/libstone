#pragma once

#include "Templates.hpp"

namespace firestone::meta {

namespace template_detail {

inline bool is_template_invocation(const Syntax& invocation) {
    return invocation.kind == SyntaxKind::identifier || invocation.kind == SyntaxKind::form;
}

inline TemplateBindings bind_scalar_parameters(const std::vector<std::string>& parameters,
                                               const SyntaxList& arguments) {
    TemplateBindings bindings;
    for (std::size_t index = 0; index < parameters.size(); ++index)
        bindings.scalars.emplace(parameters[index], arguments[index]);
    return bindings;
}

} // namespace template_detail

// Register under the desired name with the expansion manager. Identifiers are
// zero-argument calls; forms supply their children as positional arguments.
class ParametricMacro {
public:
    ParametricMacro(std::vector<std::string> parameters, SyntaxTemplate body)
        : parameters_(std::move(parameters)), body_(std::move(body)) {
        body_.validate_parameters(parameters_);
    }

    std::optional<Syntax> operator()(const Syntax& invocation, ExpansionContext&) const {
        if (!template_detail::is_template_invocation(invocation)) return std::nullopt;
        validate_syntax(invocation);
        if (invocation.children.size() != parameters_.size()) return std::nullopt;

        return body_.instantiate(template_detail::bind_scalar_parameters(parameters_, invocation.children));
    }

private:
    std::vector<std::string> parameters_;
    SyntaxTemplate body_;
};

} // namespace firestone::meta
