#pragma once

#include <extens1bl.hpp>

namespace mlvm::scripting {

struct Language {
    std::string_view name;
    ex1_language id;
};

inline constexpr Language languages[] = {
    {"ccamr", EX1_CCAMR}, {"lazuli", EX1_LAZULI}, {"xtl", EX1_XTL},
};

inline ex1_language language(std::string_view name)
{
    for (const auto& entry : languages)
        if (entry.name == name)
            return entry.id;
    throw std::invalid_argument("unknown Extens1bl language: " + std::string(name));
}

inline ex1_value evaluate(extens1bl::Session& session, std::string_view source)
{
    ex1_value result{};
    const auto status = ex1_eval(session.get(), source.empty() ? "" : source.data(),
                                 source.size(), &result);
    if (status != EX1_OK)
        throw extens1bl::Error(status, ex1_error(session.get()));
    return result;
}

} // namespace mlvm::scripting
