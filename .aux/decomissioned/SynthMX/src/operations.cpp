#include "model.hpp"

#include <utility>

namespace smx
{
namespace
{
template<auto Function, class... Args, class... Context>
Value invoke(std::span<const Value> args, const Context&... context)
{
    return [&]<std::size_t... I>(std::index_sequence<I...>) -> Value
    {
        return Function(context..., std::get<Args>(args[I])...);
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

template<auto Function, class... Args>
auto input_evaluator()
{
    return [](const Input& in, std::span<const Value> args)
    {
        return invoke<Function, Args...>(args, in);
    };
}
}

const Operation* operation(std::string_view name)
{
    using enum Type;
    using enum Effect;
    using enum CppOperation::Form;
    static const Operation operations[]{
        {"stdin", bytes, {}, [](const Input& in, auto) { return in.bytes; },
         {"in.bytes", input_member}, stdin_read},
        {"entries", names, {}, [](const Input& in, auto) { return in.names; },
         {"in.names", input_member}, directory_read},
        {"all", flag, {}, [](const Input& in, auto) { return in.all; },
         {"in.all", input_member}, option_read},
        {"walk", names, {}, input_evaluator<walk>(), {"smx::walk", input_call}, traversal},
        {"file_kind", bytes, {bytes}, input_evaluator<file_kind, Bytes>(),
         {"smx::file_kind", input_call}, metadata},
        {"file_size", count, {bytes}, input_evaluator<file_size, Bytes>(),
         {"smx::file_size", input_call}, metadata},
        {"size", count, {bytes}, evaluator<size, Bytes>(), {"smx::size"}, pure},
        {"lines", count, {bytes}, evaluator<lines, Bytes>(), {"smx::lines"}, pure},
        {"words", count, {bytes}, evaluator<words, Bytes>(), {"smx::words"}, pure},
        {"visible", names, {names, flag}, evaluator<visible, Names, bool>(), {"smx::visible"}, pure},
        {"sort", names, {names}, evaluator<sort, Names>(), {"smx::sort"}, pure},
        {"reverse", names, {names}, evaluator<reverse, Names>(), {"smx::reverse"}, pure},
        {"decimal", bytes, {count}, evaluator<decimal, Count>(), {"smx::decimal"}, pure},
        {"newline", bytes, {bytes}, evaluator<newline, Bytes>(), {"smx::newline"}, pure},
        {"listing", bytes, {names}, evaluator<listing, Names>(), {"smx::listing"}, pure}
    };
    for (const auto& op : operations)
        if (op.name == name)
            return &op;
    return nullptr;
}
}
