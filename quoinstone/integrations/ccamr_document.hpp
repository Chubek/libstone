#pragma once

#include <quoinstone/script_context.hpp>
#include <ccamr/ccamr.hpp>

#include <charconv>
#include <cstdint>
#include <exception>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace quoinstone::integrations {
namespace ccamr_document_detail {

inline constexpr char context_key[] = "quoinstone.document.context";

inline constexpr char emit[] = "tex.emit";
inline constexpr char get_count[] = "tex.get_count";
inline constexpr char set_count[] = "tex.set_count";
inline constexpr char expand[] = "tex.expand";
inline constexpr char define[] = "tex.define";
inline constexpr char set_typography[] = "tex.set_typography";
inline constexpr char define_package[] = "tex.define_package";
inline constexpr char define_class[] = "tex.define_class";
inline constexpr char use_package[] = "tex.use_package";
inline constexpr char use_class[] = "tex.use_class";
inline constexpr char input[] = "tex.input";

template <const char* Name>
ccamr::Value invoke(ccamr::State& state, std::span<const ccamr::Value> args,
                    ccamr::Span where) {
    const auto* entry = state.find_value(context_key);
    const auto* handle = entry ? entry->as_light_userdata() : nullptr;
    if (!handle)
        ccamr::raise(ccamr::ErrorKind::runtime, where, "tex: missing document context");
    auto& context = *reinterpret_cast<document::ScriptContext*>(
        static_cast<std::uintptr_t>(*handle));

    std::vector<std::string> arguments;
    arguments.reserve(args.size());
    for (const auto& arg : args) {
        std::string text;
        if (arg.is_nil() || !ccamr::value_tostring(arg, text))
            ccamr::raise(ccamr::ErrorKind::invalid_argument, where,
                         std::string(Name) + ": argument " +
                             std::to_string(arguments.size() + 1) +
                             " must be a string, number, or boolean");
        arguments.push_back(std::move(text));
    }

    std::string response;
    try {
        response = context.call(std::string_view(Name).substr(4), arguments);
    } catch (const std::exception& error) {
        ccamr::raise(ccamr::ErrorKind::runtime, where, std::string(Name) + ": " + error.what());
    }

    if constexpr (Name == get_count) {
        std::int64_t count = 0;
        const char* end = response.data() + response.size();
        const auto parsed = std::from_chars(response.data(), end, count);
        if (parsed.ec != std::errc{} || parsed.ptr != end)
            ccamr::raise(ccamr::ErrorKind::runtime, where,
                         "tex.get_count: document context returned an invalid integer");
        return ccamr::Value(count);
    }
    if constexpr (Name == input || Name == expand) return ccamr::Value(std::move(response));
    return response.empty() ? ccamr::Value{} : ccamr::Value(std::move(response));
}

inline void install_tex(ccamr::State& state, document::ScriptContext& tex) {
    const auto context = static_cast<ccamr::LightUserdata>(reinterpret_cast<std::uintptr_t>(&tex));
    if (!state.register_value(context_key, ccamr::Value(context)))
        throw std::runtime_error("CCAMR: cannot register the document context");

    // CCAMR publishes dotted native names as members of a Lua table.
    constexpr std::pair<const char*, ccamr::NativeFn> functions[] = {
        {emit, invoke<emit>},
        {"tex.print", invoke<emit>},
        {"tex.sprint", invoke<emit>},
        {get_count, invoke<get_count>},
        {set_count, invoke<set_count>},
        {expand, invoke<expand>},
        {define, invoke<define>},
        {set_typography, invoke<set_typography>},
        {define_package, invoke<define_package>},
        {define_class, invoke<define_class>},
        {use_package, invoke<use_package>},
        {use_class, invoke<use_class>},
        {input, invoke<input>},
    };
    for (const auto& [name, callback] : functions) {
        if (!state.register_function(name, callback))
            throw std::runtime_error(std::string("CCAMR: cannot register ") + name);
    }
}

} // namespace ccamr_document_detail

// Each chunk has its own Lua globals. TeX state is owned by the document context.
inline std::string evaluate_ccamr_document(std::string_view code, document::ScriptContext& tex) {
    ccamr::State state;
    ccamr_document_detail::install_tex(state, tex);
    const auto result = ccamr::eval_with(state, code, [&state](const ccamr::Program& program) {
        // Keep the result's type intact until validated: a non-retained
        // execution turns tables and functions into nil.
        const auto retained = ccamr::state_execute_retained(state, program);
        const auto& value = retained.value();
        if (!value.is_nil() && !value.is_string() && !value.is_integer() && !value.is_boolean())
            throw std::runtime_error("document script must return a string, integer, boolean or nil");
        return value;
    });
    if (!result) throw std::runtime_error("CCAMR: " + result.message);

    std::string text;
    if (!result.value.is_nil()) ccamr::value_tostring(result.value, text);
    return text;
}

} // namespace quoinstone::integrations
