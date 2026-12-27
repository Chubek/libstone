#pragma once
// Convenience facade: language-neutral core plus shipped C23 reference profile.
#include <shiba30/frontend_core.hpp>
#define SHIBA30_SUPPRESS_LEGACY_C23_HEADER_WARNING
#include <shiba30/frontend_c23.hpp>
#undef SHIBA30_SUPPRESS_LEGACY_C23_HEADER_WARNING

namespace shiba30::frontend {

inline registry core_registry() {
    auto r = language_neutral_registry();
    if (sh_has_capability("language.c23")) install_c23(r);
    return r;
}

} // namespace shiba30::frontend
