#pragma once

#include "Common.hpp"

#include <cstddef>
#include <deque>
#include <functional>
#include <stdexcept>
#include <utility>

namespace firestone::meta {

// A pass receives the whole tree and owns its traversal and quotation policy.
using PPXPass = std::function<Syntax(Syntax, ExpansionContext&)>;

class PPXPipeline {
public:
    void add(PPXPass pass) {
        if (!pass) throw std::invalid_argument("empty PPX pass");
        passes_.push_back(std::move(pass));
    }

    // Each registered pass runs once, in registration order. A pass starts at
    // the given stage, and its output is validated before the next pass can
    // see it. Passes added by a callback take effect on subsequent runs.
    Syntax run(Syntax syntax, Stage stage = 0) const {
        validate_syntax(syntax);
        const auto count = passes_.size();
        for (std::size_t index = 0; index < count; ++index) {
            ExpansionContext context{stage};
            syntax = passes_[index](std::move(syntax), context);
            validate_syntax(syntax);
        }
        return syntax;
    }

private:
    std::deque<PPXPass> passes_;
};

} // namespace firestone::meta
