#pragma once

#include "xtl.hpp"
#include <quoinstone/script_context.hpp>
#include <tcl.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <exception>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace quoinstone::integrations {
namespace xtl_document_detail {

struct Operation {
    std::string_view name;
    std::string_view host_name = name;
};

inline constexpr auto operations = std::to_array<Operation>({
    {"emit"},
    {"print", "emit"},
    {"sprint", "emit"},
    {"get_count"},
    {"set_count"},
    {"expand"},
    {"define"},
    {"set_typography"},
    {"define_package"},
    {"define_class"},
    {"use_package"},
    {"use_class"},
    {"input"},
});

struct Binding {
    document::ScriptContext* context;
    const Operation* operation;
};

inline std::string_view object_text(Xtl_Obj* value) {
    int length = 0;
    const auto* text = Xtl_GetStringFromObj(value, &length);
    return text ? std::string_view(text, static_cast<std::size_t>(length)) : std::string_view("");
}

inline int set_result(Xtl_Interp* interp, std::string_view text, int status) noexcept {
    if (text.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        text = "document result exceeds Xtl's maximum size";
        status = XTL_ERROR;
    }
    Xtl_Obj* value = Xtl_NewStringObj(text.empty() ? "" : text.data(),
                                    static_cast<int>(text.size()));
    if (!value) {
        Xtl_ResetResult(interp);
        return XTL_ERROR;
    }
    Xtl_SetObjResult(interp, value);
    Xtl_DecrRefCount(value);
    return status;
}

inline int invoke(void* client_data, Xtl_Interp* interp, int objc,
                  Xtl_Obj* const* objv) noexcept {
    const auto& binding = *static_cast<const Binding*>(client_data);
    const auto* operation = binding.operation;
    int first_argument = 1;
    try {
        if (!operation) {
            if (objc < 2)
                return set_result(interp, "wrong # args: should be \"tex operation ?arg ...?\"",
                                  XTL_ERROR);
            const auto name = object_text(objv[1]);
            const auto found = std::find_if(operations.begin(), operations.end(),
                                            [name](const Operation& op) { return op.name == name; });
            if (found == operations.end())
                return set_result(interp, "unknown tex operation \"" + std::string(name) + "\"",
                                  XTL_ERROR);
            operation = &*found;
            ++first_argument;
        }

        std::vector<std::string> arguments;
        arguments.reserve(static_cast<std::size_t>(objc - first_argument));
        for (int i = first_argument; i < objc; ++i)
            arguments.emplace_back(object_text(objv[i]));
        return set_result(interp, binding.context->call(operation->host_name, arguments), XTL_OK);
    } catch (const std::exception& error) {
        return set_result(interp, error.what(), XTL_ERROR);
    } catch (...) {
        return set_result(interp, "unknown document context error", XTL_ERROR);
    }
}

} // namespace xtl_document_detail

// Each trusted chunk gets fresh Xtl globals; the caller owns the TeX state.
// The final Xtl value is returned as generated TeX, including an explicit return.
inline std::string evaluate_xtl_document(std::string_view code, document::ScriptContext& tex) {
    using namespace xtl_document_detail;
    if (code.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        throw std::length_error("Xtl script too large");

    // Keep callback data alive until after the interpreter releases its commands.
    std::array<Binding, operations.size()> bindings{};
    Binding dispatcher{&tex, nullptr};
    domtex::integrations::Xtl xtl;
    auto* interp = xtl.native_handle();
    for (std::size_t i = 0; i < operations.size(); ++i) {
        bindings[i] = {&tex, &operations[i]};
        const auto name = "::tex::" + std::string(operations[i].name);
        if (Xtl_CreateObjCommand(interp, name.c_str(), invoke, &bindings[i], nullptr) != XTL_OK)
            throw std::runtime_error("Xtl: could not register " + name);
    }
    if (Xtl_CreateObjCommand(interp, "::tex", invoke, &dispatcher, nullptr) != XTL_OK ||
        Tcl_PkgProvide(interp, "tex", "1.0") != TCL_OK)
        throw std::runtime_error("Xtl: could not register the tex library");

    // Xtl's Tcl-compatible entry point resolves top-level return codes.
    const int status = Tcl_EvalEx(interp, code.empty() ? "" : code.data(),
                                  static_cast<Tcl_Size>(code.size()), 0);
    const auto text = object_text(Xtl_GetObjResult(interp));
    if (status != TCL_OK) {
        std::string message = "Xtl";
        const int line = Xtl_GetErrorLine(interp);
        if (line > 0)
            message += " line " + std::to_string(line);
        message += ": ";
        message += text.empty() ? "script failed with completion code " + std::to_string(status)
                                : std::string(text);
        throw std::runtime_error(message);
    }
    return std::string(text);
}

} // namespace quoinstone::integrations
