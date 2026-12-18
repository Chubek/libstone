#pragma once

#include "Common.hpp"

#include <cstddef>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

namespace firestone::meta {

class HygienicMacro {
public:
    // Use this for names introduced by the transformer. All such names in one
    // invocation share a fresh scope. Children are inserted verbatim: use the
    // original syntax for input holes and Syntax::identifier/form for globals.
    class Introducer {
    public:
        Introducer(const Introducer&) = delete;
        Introducer& operator=(const Introducer&) = delete;

        Syntax identifier(std::string name) {
            return Syntax::identifier(std::move(name), scope());
        }

        Syntax form(std::string head, SyntaxList children = {}) {
            return Syntax::form(std::move(head), std::move(children), scope());
        }

    private:
        friend class HygienicMacro;

        explicit Introducer(ExpansionContext& context) : context_(context) {}

        std::size_t scope() {
            if (scope_ == 0) scope_ = context_.fresh_scope();
            return scope_;
        }

        ExpansionContext& context_;
        std::size_t scope_ = 0;
    };

    using Transformer = std::function<std::optional<Syntax>(
        const Syntax&, ExpansionContext&, Introducer&)>;

    explicit HygienicMacro(Transformer transformer)
        : transformer_(std::move(transformer)) {
        if (!transformer_) throw std::invalid_argument("empty hygienic macro transformer");
    }

    // Matches Macro's signature so the wrapper can be registered directly.
    std::optional<Syntax> operator()(const Syntax& invocation, ExpansionContext& context) const {
        Introducer introduce(context);
        auto result = transformer_(invocation, context, introduce);
        if (result) validate_syntax(*result);
        return result;
    }

private:
    Transformer transformer_;
};

} // namespace firestone::meta
