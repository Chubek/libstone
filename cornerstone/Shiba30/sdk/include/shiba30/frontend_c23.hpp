#pragma once
#ifndef SHIBA30_SUPPRESS_LEGACY_C23_HEADER_WARNING
#warning "<shiba30/frontend_c23.hpp> is deprecated; use <shiba30/frontend_manifest.hpp> for standard_registry()"
#endif

#include <shiba30/detail/c23_native_services.hpp>

namespace shiba30::frontend {

// Legacy header-only profile for callers that do not link Shiba30::frontend.
inline void install_c23(registry& r) {
    detail::add_c23_native_services(r);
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
