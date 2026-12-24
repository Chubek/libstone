#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace quoinstone::document {

// Host interface shared by the embedded script languages. Its scope is one
// invocation in one document job.
class ScriptContext {
public:
    using Arguments = std::vector<std::string>;
    using Dispatch = std::function<std::string(std::string_view, const Arguments&)>;

    explicit ScriptContext(Dispatch dispatch) : dispatch_(std::move(dispatch)) {}

    std::string call(std::string_view operation, const Arguments& arguments) {
        return dispatch_(operation, arguments);
    }

private:
    Dispatch dispatch_;
};

using DocumentScript = std::function<std::string(std::string_view, ScriptContext&)>;

}
