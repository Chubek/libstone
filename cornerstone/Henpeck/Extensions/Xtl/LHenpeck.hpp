#pragma once
#include "../../SDK/Plugin.hpp"
#include <xtl.h>
#include <tcl.h>
#include <climits>
#include <array>

namespace Henpeck::sdk::xtl_adapter {
struct Options {
    std::size_t max_source_bytes = 1024 * 1024;
    std::size_t max_tactic_calls = 8;
};
namespace detail {
struct Context { const Request& request; std::size_t remaining; bool exhausted = false; };
inline int result(Xtl_Interp* interp, std::string_view bytes, int status = XTL_OK) noexcept {
    if (bytes.size() > static_cast<std::size_t>(INT_MAX)) return XTL_ERROR;
    Xtl_Obj* obj = Xtl_NewStringObj(bytes.empty() ? "" : bytes.data(), static_cast<int>(bytes.size()));
    if (!obj) return XTL_ERROR;
    Xtl_SetObjResult(interp, obj);
    Xtl_DecrRefCount(obj);
    return status;
}
inline void no_args(int objc) { fp::require(objc == 1, "henpeck query takes no arguments"); }
struct Binding { Context& context; const char* name; };
inline int query(void* data, Xtl_Interp* interp, int objc, Xtl_Obj* const* objv) noexcept {
    auto& binding = *static_cast<Binding*>(data);
    auto& c = binding.context;
    try {
        int len = 0;
        std::string_view name(binding.name);
        const Request& r = c.request;
        if (name == "henpeck_prove") {
            fp::require(objc == 2, "henpeck_prove expects tactic name");
            fp::bounded(c.remaining > 0, "henpeck tactic-call limit");
            --c.remaining;
            const char* raw = Xtl_GetStringFromObj(objv[1], &len);
            fp::require(raw && len >= 0, "invalid tactic name");
            auto candidate = tactic_candidate(r, std::string_view(raw, static_cast<std::size_t>(len)));
            return result(interp, candidate ? std::string_view(*candidate) : std::string_view{});
        }
        no_args(objc);
        if (name == "henpeck_goal") return result(interp, r.display);
        if (name == "henpeck_claim") return result(interp, r.goal_bytes);
        if (name == "henpeck_theory") return result(interp, r.theory_bytes);
        if (name == "henpeck_presentation") return result(interp, r.presentation);
        if (name == "henpeck_dependencies") return result(interp, r.dependencies);
        if (name == "henpeck_axiom_policy") return result(interp, r.axiom_policy);
        if (name == "henpeck_allow_classical") return result(interp, r.policy.allow_classical ? "1" : "0");
        if (name == "henpeck_role") return result(interp, r.role == Role::Prover ? "prover" : "filter");
        throw fp::Error("unknown henpeck command");
    } catch (const fp::Error& e) {
        if (e.status() == fp::Status::ResourceLimit) c.exhausted = true;
        return result(interp, e.what(), XTL_ERROR);
    } catch (const std::bad_alloc&) {
        c.exhausted = true; return result(interp, "henpeck allocation failure", XTL_ERROR);
    } catch (...) { return result(interp, "henpeck callback failure", XTL_ERROR); }
}
}
// Xtl has unrestricted host commands by default and no proof-budget-aware VM
// timeout. This API is explicitly for trusted scripts. Run untrusted scripts
// in a supervised, OS-isolated process; this adapter is not such isolation.
inline Handler trusted_script(std::string source, Options options = {}) {
    return [source = std::move(source), options](const Request& r) -> std::optional<std::string> {
        fp::bounded(source.size() <= options.max_source_bytes && source.size() <= r.limits.bytes &&
                    source.size() <= static_cast<std::size_t>(INT_MAX), "Xtl script input limit");
        fp::require(source.find('\0') == std::string::npos, "NUL in Xtl source");
        detail::Context context{r, options.max_tactic_calls};
        std::array<detail::Binding, 9> bindings{{
            {context, "henpeck_goal"}, {context, "henpeck_claim"}, {context, "henpeck_theory"},
            {context, "henpeck_presentation"}, {context, "henpeck_dependencies"}, {context, "henpeck_axiom_policy"},
            {context, "henpeck_allow_classical"}, {context, "henpeck_role"}, {context, "henpeck_prove"}}};
        std::unique_ptr<Xtl_Interp, decltype(&Xtl_DeleteInterp)> interp(Xtl_CreateInterp(), Xtl_DeleteInterp);
        fp::require(bool(interp), "Xtl interpreter construction failed");
        for (auto& binding : bindings)
            fp::require(Xtl_CreateObjCommand(interp.get(), binding.name, detail::query, &binding, nullptr) == XTL_OK, "cannot bind Xtl henpeck command");
        // The compatibility entry point resolves top-level return options.
        // Raw XTL_RETURN would also cover e.g. `return -code error`.
        int status = Tcl_EvalEx(interp.get(), source.data(), static_cast<Tcl_Size>(source.size()), 0);
        fp::bounded(!context.exhausted, "Xtl tactic or allocation resource limit");
        int len = 0;
        const char* raw = Xtl_GetStringFromObj(Xtl_GetObjResult(interp.get()), &len);
        fp::require(raw && len >= 0, "invalid Xtl script result");
        fp::bounded(static_cast<std::size_t>(len) <= r.limits.bytes, "Xtl extension output limit");
        if (status != TCL_OK) throw fp::Error(std::string(raw, static_cast<std::size_t>(len)));
        if (r.role == Role::Prover && len == 0) return {};
        return std::string(raw, static_cast<std::size_t>(len));
    };
}
inline void add_trusted_script(Registry& registry, std::string name, std::uint32_t roles, std::string source, Options options = {}) {
    registry.add(std::move(name), roles, trusted_script(std::move(source), options));
}
}
