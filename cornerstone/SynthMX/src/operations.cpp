#include "model.hpp"

#include <array>

namespace smx
{
namespace
{
template<auto Function, class... Args>
Value invoke(std::span<const Value> args)
{
    return [&]<std::size_t... I>(std::index_sequence<I...>) -> Value
    {
        return Function(std::get<Args>(args[I])...);
    }(std::index_sequence_for<Args...>{});
}

template<auto Function, class... Args>
auto evaluator()
{
    return [](const Input&, std::span<const Value> args)
    {
        return invoke<Function, Args...>(args);
    };
}
}

const Operation* operation(std::string_view name)
{
    using enum Type;
    static const std::array<Operation, 12> operations{{
        {"stdin", bytes, {}, [](const Input& in, auto) { return in.bytes; }, "in.bytes"},
        {"entries", names, {}, [](const Input& in, auto) { return in.names; }, "in.names"},
        {"all", flag, {}, [](const Input& in, auto) { return in.all; }, "in.all"},
        {"size", count, {bytes}, evaluator<size, Bytes>(), "smx::size"},
        {"lines", count, {bytes}, evaluator<lines, Bytes>(), "smx::lines"},
        {"words", count, {bytes}, evaluator<words, Bytes>(), "smx::words"},
        {"visible", names, {names, flag}, evaluator<visible, Names, bool>(), "smx::visible"},
        {"sort", names, {names}, evaluator<sort, Names>(), "smx::sort"},
        {"reverse", names, {names}, evaluator<reverse, Names>(), "smx::reverse"},
        {"decimal", bytes, {count}, evaluator<decimal, Count>(), "smx::decimal"},
        {"newline", bytes, {bytes}, evaluator<newline, Bytes>(), "smx::newline"},
        {"listing", bytes, {names}, evaluator<listing, Names>(), "smx::listing"}
    }};
    for (const auto& op : operations)
        if (op.name == name)
            return &op;
    return nullptr;
}
}
