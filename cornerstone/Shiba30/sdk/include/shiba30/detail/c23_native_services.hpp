#pragma once
#include <shiba30/frontend_core.hpp>

namespace shiba30::frontend::detail {

// Shared by the native provider and the legacy header-only registry.
// Binding and types share a native stage.
inline void add_c23_native_services(registry& r) {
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
}

}
