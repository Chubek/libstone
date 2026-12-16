#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace cephyr {

// The C translation environment selects the __STDC_HOSTED__ value, the default
// standard-library policy, whether the packaged startup and library are
// injected, and which default headers are visible. It is deliberately one
// typed setting instead of unrelated driver booleans.
enum class EnvironmentMode { hosted, freestanding };

enum class EnvironmentInclude {
    default_headers,      // stdlib include tree, or the configured sysroot
    freestanding_headers, // the minimal C11 freestanding header set
    none,                 // no default headers; only -I and -isystem paths
};

const char *environment_name(EnvironmentMode value);
std::optional<EnvironmentMode> parse_environment_mode(std::string_view value);
const char *environment_include_name(EnvironmentInclude value);
std::optional<EnvironmentInclude> parse_environment_include(std::string_view value);

// One precedence layer. Every field is optional: an unset field inherits the
// value from the next lower-precedence layer.
struct EnvironmentLayer {
    std::optional<EnvironmentMode> mode;
    std::optional<std::string> stdlib;
    std::optional<bool> startup;
    std::optional<bool> libraries;
    std::optional<EnvironmentInclude> include;
};

// The fully resolved environment. hosted_macro is always derived from mode so
// a layer cannot produce a freestanding translation that still claims hosted
// semantics (or the reverse).
struct Environment {
    EnvironmentMode mode = EnvironmentMode::hosted;
    bool hosted_macro = true;
    std::string stdlib = "cephyr";
    bool startup = true;
    bool libraries = true;
    EnvironmentInclude include = EnvironmentInclude::default_headers;

    [[nodiscard]] const char *name() const { return environment_name(mode); }
    [[nodiscard]] bool hosted() const { return mode == EnvironmentMode::hosted; }
};

// Resolves the environment from lowest to highest precedence:
//
//   E. built-in hosted default
//   D. the selected triple Lua script
//   C. the global Cephyr.toml environment selection
//   B. explicit command-line environment selection
//   A. the Cephyr.toml [triples."<resolved-triple>"] entry
//
// The triple-specific entry therefore wins even when the command line names a
// different environment. Fields that no layer sets are derived from the final
// mode and stdlib choice: freestanding defaults to stdlib=none, no packaged
// startup or libraries, and the minimal header set.
Environment resolve_environment(const EnvironmentLayer &triple_lua,
                                const EnvironmentLayer &toml_global,
                                const EnvironmentLayer &command_line,
                                const EnvironmentLayer &toml_triple);

} // namespace cephyr
