#pragma once

#include "lua_check.hpp"
#include "script_dialect.hpp"

#include <extens1bl.hpp>

namespace mlvm::interop {

// Expose the same compile-time validation to each Extens1bl interpreter.
inline void register_ccamr_check(extens1bl::Registry& registry)
{
    constexpr ex1_type parameters[] = {EX1_STRING};
    auto callback = [](ex1_call *call, void *, const ex1_value *args, size_t) noexcept {
        try {
            check_lua({args[0].as.string.data, args[0].as.string.size});
            ex1_value result{EX1_BOOL, {}};
            result.as.boolean = true;
            ex1_return(call, &result);
        } catch (const std::exception& error) {
            ex1_fail(call, error.what());
        }
    };
    registry.add(ex1_function{"mlvm.check_ccamr", parameters, 1, EX1_BOOL, callback, nullptr});
}

// A trusted script declares a schema through two typed native calls:
// mlvm.dialect_name(string) and mlvm.dialect_operation(name, operand types,
// result types, region count, successor count, effects). The caller can add
// the returned definition to a dialect::Registry.
inline dialect::DialectSchema load_script_dialect(ex1_language language, std::string_view source)
{
    struct Definition {
        dialect::DialectSchema schema;
        bool named = false;
    } definition;
    extens1bl::Registry registry;
    constexpr ex1_type parameters[] = {EX1_STRING};
    auto name = [](ex1_call *call, void *user, const ex1_value *args, size_t) noexcept {
        try {
            auto& current = *static_cast<Definition *>(user);
            if (current.named)
                throw std::invalid_argument("dialect name was already declared");
            current.schema.namespace_name = script_detail::checked_text(
                {args[0].as.string.data, args[0].as.string.size}, "dialect namespace");
            current.named = true;
            const ex1_value nil{};
            ex1_return(call, &nil);
        } catch (const std::exception& error) {
            ex1_fail(call, error.what());
        }
    };
    auto operation = [](ex1_call *call, void *user, const ex1_tree *args, size_t) noexcept {
        try {
            auto& current = *static_cast<Definition *>(user);
            auto text = [](const ex1_value& value, std::string_view path) {
                return script_detail::checked_text({value.as.string.data, value.as.string.size}, path);
            };
            auto strings = [&](const ex1_tree& list, std::string_view path) {
                std::vector<std::string> values;
                values.reserve(list.count);
                for (std::size_t i = 0; i < list.count; ++i)
                    values.push_back(text(list.items[i].value, script_detail::element(path, i)));
                return values;
            };
            current.schema.operations.push_back({
                text(args[0].value, "operation name"),
                strings(args[1], "operand types"),
                strings(args[2], "result types"),
                script_detail::checked_count(args[3].value.as.i64, "region count"),
                script_detail::checked_count(args[4].value.as.i64, "successor count"),
                strings(args[5], "effects"),
            });
            const ex1_tree nil{};
            ex1_return_tree(call, &nil);
        } catch (const std::exception& error) {
            ex1_fail(call, error.what());
        }
    };
    registry.add(ex1_function{"mlvm.dialect_name", parameters, 1, EX1_NIL, name, &definition});
    registry.add(ex1_tree_function{"mlvm.dialect_operation",
        "(string,list<string>,list<string>,i64,i64,list<string>)->nil", operation, &definition});
    extens1bl::Session session(registry, language);
    ex1_value result{};
    const auto status = ex1_eval(session.get(), source.empty() ? "" : source.data(), source.size(), &result);
    if (status != EX1_OK)
        throw extens1bl::Error(status, ex1_error(session.get()));
    if (!definition.named)
        throw std::invalid_argument("script must declare the dialect namespace");
    return std::move(definition.schema);
}

} // namespace mlvm::interop
