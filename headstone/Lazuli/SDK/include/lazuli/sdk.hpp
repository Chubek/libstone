#ifndef LAZULI_SDK_HPP_INCLUDED
#define LAZULI_SDK_HPP_INCLUDED

#include "lazuli/lazuli.hpp"
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace lazuli::sdk {

struct SourceDirective {
    std::string name;
    DirectiveHandler handler;
};

struct Extension {
    Registry::Feature install;
    std::vector<SourceDirective> directives;
};

// Each interpreter starts with the standard runtime and its own registrations.
inline std::unique_ptr<Interpreter> make_interpreter(Options options,
                                                    std::span<const Extension> extensions) {
    for (const auto& extension : extensions) {
        for (const auto& directive : extension.directives) {
            options.directives.add(directive.name, directive.handler);
        }
    }

    auto registry = make_registry();
    for (const auto& extension : extensions) {
        if (extension.install) {
            extension.install(registry);
        }
    }
    return std::make_unique<Interpreter>(std::move(registry), std::move(options));
}

}

#endif
