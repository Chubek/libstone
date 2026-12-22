#ifndef QUOINTEX_SDK_H
#define QUOINTEX_SDK_H

#include "../core/expander.h"
#include "../core/script_syntax.h"

#include <functional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace quointex {

// A deliberately small source-level SDK. It does not own the engine.
class SDK {
public:
    using Transform = std::function<std::string(const std::string&)>;
    using Compiler = std::function<bool(const std::string&)>;

    void define(const std::string& name, const std::string& replacement,
                const std::vector<std::string>& parameters = {}) {
        if (name.empty()) throw std::invalid_argument("empty command name");
        expander_.define(name, replacement, parameters);
    }

    bool is_defined(const std::string& name) const {
        return expander_.is_defined(name);
    }

    void add_transform(Transform transform) {
        if (!transform) throw std::invalid_argument("empty transform");
        transforms_.push_back(std::move(transform));
    }

    std::string prepare(const std::string& source) {
        quotex::check_script_syntax(source, !transforms_.empty());
        std::string result = source;
        for (const auto& transform : transforms_) result = transform(result);
        quotex::check_script_syntax(result);
        auto expanded = expander_.expand(result);
        quotex::check_script_syntax(expanded);
        return expanded;
    }

    bool compile(const std::string& source, const Compiler& compiler) {
        if (!compiler) throw std::invalid_argument("empty compiler");
        return compiler(prepare(source));
    }

private:
    quotex::Expander expander_;
    std::vector<Transform> transforms_;
};

} // namespace quointex

#endif
