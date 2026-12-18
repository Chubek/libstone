#pragma once

#include "ParametricMacros.hpp"

namespace firestone::meta {

// The leading parameters bind scalars; the rest parameter binds all remaining
// arguments in order, including an empty sequence when none remain.
class VariadicMacro {
public:
    VariadicMacro(std::vector<std::string> parameters, std::string rest_parameter,
                  SyntaxTemplate body)
        : parameters_(std::move(parameters)), rest_parameter_(std::move(rest_parameter)),
          body_(std::move(body)) {
        body_.validate_parameters(parameters_, &rest_parameter_);
    }

    std::optional<Syntax> operator()(const Syntax& invocation, ExpansionContext&) const {
        if (!template_detail::is_template_invocation(invocation)) return std::nullopt;
        validate_syntax(invocation);
        const auto& arguments = invocation.children;
        if (arguments.size() < parameters_.size()) return std::nullopt;

        auto bindings = template_detail::bind_scalar_parameters(parameters_, arguments);
        const auto first_rest = arguments.begin()
            + static_cast<SyntaxList::difference_type>(parameters_.size());
        bindings.sequences.emplace(rest_parameter_, SyntaxList(first_rest, arguments.end()));
        return body_.instantiate(bindings);
    }

private:
    std::vector<std::string> parameters_;
    std::string rest_parameter_;
    SyntaxTemplate body_;
};

} // namespace firestone::meta
