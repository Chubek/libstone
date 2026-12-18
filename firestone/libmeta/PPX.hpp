#pragma once

#include "Common.hpp"

#include <cstddef>
#include <functional>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

namespace firestone::meta {

// A pass receives the whole tree and owns its traversal and quotation policy.
using PPXPass = std::function<Syntax(Syntax, ExpansionContext&)>;

class PPXPipeline {
public:
    PPXPipeline() = default;

    PPXPipeline(const PPXPipeline& other) {
        passes_.reserve(other.passes_.size());
        for (const auto& pass : other.passes_)
            passes_.push_back(std::make_shared<PPXPass>(*pass));
    }

    PPXPipeline& operator=(const PPXPipeline& other) {
        if (this != &other) {
            PPXPipeline copy(other);
            passes_.swap(copy.passes_);
        }
        return *this;
    }

    PPXPipeline(PPXPipeline&&) noexcept = default;
    PPXPipeline& operator=(PPXPipeline&&) noexcept = default;

    void add(PPXPass pass) {
        if (!pass) throw std::invalid_argument("empty PPX pass");
        passes_.push_back(std::make_shared<PPXPass>(std::move(pass)));
    }

    // Each registered pass runs once, in registration order. A pass starts at
    // the given stage, and its output is validated before the next pass can
    // see it. The pass list is snapshotted: changes made by a callback take
    // effect on subsequent runs, including reentrant runs.
    Syntax run(Syntax syntax, Stage stage = 0) const {
        validate_syntax(syntax);
        const auto passes = passes_;
        for (const auto& pass : passes) {
            ExpansionContext context{stage};
            syntax = (*pass)(std::move(syntax), context);
            validate_syntax(syntax);
        }
        return syntax;
    }

private:
    std::vector<std::shared_ptr<PPXPass>> passes_;
};

} // namespace firestone::meta
