#pragma once
#include <shiba30/frontend_core.hpp>

namespace shiba30::frontend {

// Reference language profile: use the shipped native parser, preprocessor,
// semantic services and all existing ABI operations rather than copying C23
// semantics into a second implementation. The combined native bind/types slot
// is intentionally presented as a single service; replacing it is explicit.
inline void install_c23(registry& r) {
    if (!sh_has_capability("language.c23"))
        throw profile_error("C23 frontend unavailable in this build");
    r.add_service({"c23.preprocessor", role::preprocessor, {},
        [](sh_context* c) { return sh_set_preparer(c, "c23"); }});
    r.add_service({"c23.parser", role::parser, {},
        [](sh_context* c) { return sh_set_language(c, "c23"); }});
    r.add_service({"c23.semantic", role::semantic, {"c23.parser"},
        [](sh_context* c) { return sh_semantic_select(c, "c23"); }});
    r.add_service({"c23.binding-types", role::binder, {"c23.semantic"},
        [](sh_context* c) { return sh_semantic_set_stage(c, SH_SEMANTIC_BIND_TYPES, nullptr, nullptr); }});
    r.add_service({"c23.control", role::control, {"c23.semantic"},
        [](sh_context* c) { return sh_semantic_set_stage(c, SH_SEMANTIC_CONTROL, nullptr, nullptr); }});
    r.add_service({"c23.constants", role::constants, {"c23.semantic"},
        [](sh_context* c) { return sh_semantic_set_stage(c, SH_SEMANTIC_CONSTANTS, nullptr, nullptr); }});
    r.add_service({"c23.flow", role::flow, {"c23.semantic"},
        [](sh_context* c) { return sh_semantic_set_stage(c, SH_SEMANTIC_FLOW, nullptr, nullptr); }});
    profile p;
    p.name = "c23"; p.base = "ShibaCore";
    p.preprocess = preprocessing::c23;
    p.semantic_default = false; // legacy default
    p.services = {{role::preprocessor, "c23.preprocessor"},
                  {role::parser, "c23.parser"}, {role::semantic, "c23.semantic"},
                  {role::binder, "c23.binding-types"}, {role::control, "c23.control"},
                  {role::constants, "c23.constants"}, {role::flow, "c23.flow"}};
    r.add_profile(std::move(p));
}

} // namespace shiba30::frontend
