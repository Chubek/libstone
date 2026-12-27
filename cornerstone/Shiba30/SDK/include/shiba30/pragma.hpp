#pragma once

#include <shiba30/externality.hpp>

#include <utility>

namespace shiba30 {

namespace detail {
inline void check_pragma_name(const string& name) {
    if (name.empty() || name.find('\0') != string::npos ||
        name.find_first_of(" \t\r\n\f\v") != string::npos)
        throw error("invalid pragma name");
    if (name == "once") throw error("pragma once is built in");
}
} // namespace detail

// Both #pragma and macro-expanded _Pragma invoke the same named hook.
// The request contains the argument spelling and logical line. Native output
// is inserted as prepared source. Use pragmas(t) to inspect active occurrences.
inline session& register_pragma(session& s, const string& name, session::handler fn) {
    detail::check_pragma_name(name);
    return s.hook(SH_PRAGMA, name, std::move(fn));
}

// The C callback and its user data are borrowed for the registration's lifetime.
inline session& register_pragma(session& s, const string& name, sh_handler fn, void* user) {
    detail::check_pragma_name(name);
    detail::check(s.native(), sh_register(s.native(), SH_PRAGMA, name.c_str(), fn, user));
    return s;
}

enum class pragma_script_language { ccamr, xtl };

// CCAMR uses the Lua preprocessing bindings (including lshiba30pp), and its
// output is preprocessed in the current macro environment. Xtl uses the Tcl
// bindings and inserts its output as prepared source. Both honor no_scripts.
inline session& register_pragma_script(session& s, const string& name,
                                       pragma_script_language language, const string& source) {
    detail::check_pragma_name(name);
    if (source.find('\0') != string::npos) throw error("invalid pragma script source");
    const char* engine;
    switch (language) {
    case pragma_script_language::ccamr: engine = "lua"; break;
    case pragma_script_language::xtl: engine = "tcl"; break;
    default: throw error("invalid pragma script language");
    }
    detail::check(s.native(), sh_script_hook(s.native(), SH_PRAGMA, name.c_str(), engine,
                                            source.c_str()));
    return s;
}

// A trusted library must export shiba30_pragma_v1 with C linkage and the
// sh_handler signature. The user argument is null. Shiba30 opens it through
// Tourchstone and retains it while the hook is registered.
inline session& load_pragma_library(session& s, const string& name, const string& path) {
    detail::check_pragma_name(name);
    if (path.empty() || path.find('\0') != string::npos)
        throw error("invalid pragma library path");
    detail::check(s.native(), sh_load_pragma(s.native(), name.c_str(), path.c_str()));
    return s;
}

} // namespace shiba30
