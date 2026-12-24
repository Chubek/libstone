#include <cephyr/environment.hpp>

namespace cephyr {
namespace {

void apply(EnvironmentLayer &destination, const EnvironmentLayer &source) {
    if (source.mode)
        destination.mode = source.mode;
    if (source.stdlib)
        destination.stdlib = source.stdlib;
    if (source.startup)
        destination.startup = source.startup;
    if (source.libraries)
        destination.libraries = source.libraries;
    if (source.include)
        destination.include = source.include;
}

} // namespace

const char *environment_name(EnvironmentMode value) {
    return value == EnvironmentMode::hosted ? "hosted" : "freestanding";
}

std::optional<EnvironmentMode> parse_environment_mode(std::string_view value) {
    if (value == "hosted")
        return EnvironmentMode::hosted;
    if (value == "freestanding")
        return EnvironmentMode::freestanding;
    return std::nullopt;
}

const char *environment_include_name(EnvironmentInclude value) {
    switch (value) {
    case EnvironmentInclude::default_headers: return "default";
    case EnvironmentInclude::freestanding_headers: return "freestanding";
    case EnvironmentInclude::none: return "none";
    }
    return "default";
}

std::optional<EnvironmentInclude> parse_environment_include(std::string_view value) {
    if (value == "default")
        return EnvironmentInclude::default_headers;
    if (value == "freestanding")
        return EnvironmentInclude::freestanding_headers;
    if (value == "none")
        return EnvironmentInclude::none;
    return std::nullopt;
}

Environment resolve_environment(const EnvironmentLayer &triple_lua,
                                const EnvironmentLayer &toml_global,
                                const EnvironmentLayer &command_line,
                                const EnvironmentLayer &toml_triple) {
    // Highest precedence is applied last. Keeping the merge per-field lets a
    // triple-specific TOML entry override only the settings it names while
    // inheriting the rest from the command line or global configuration.
    EnvironmentLayer fields;
    apply(fields, triple_lua);
    apply(fields, toml_global);
    apply(fields, command_line);
    apply(fields, toml_triple);

    Environment result;
    result.mode = fields.mode.value_or(EnvironmentMode::hosted);
    result.hosted_macro = result.mode == EnvironmentMode::hosted;
    result.stdlib = fields.stdlib.value_or(
        result.mode == EnvironmentMode::freestanding ? "none" : "cephyr");
    result.include = fields.include.value_or(
        result.mode == EnvironmentMode::freestanding
            ? EnvironmentInclude::freestanding_headers
            : EnvironmentInclude::default_headers);

    // A freestanding environment behaves like -nostdlib unless a layer such as
    // Cephyr.toml explicitly asks for startup or libraries. stdlib=none has no
    // runtime to inject, so it also disables the derived defaults.
    const bool runtime_default =
        result.mode == EnvironmentMode::hosted && result.stdlib != "none";
    result.startup = fields.startup.value_or(runtime_default);
    result.libraries = fields.libraries.value_or(runtime_default);
    return result;
}

} // namespace cephyr
