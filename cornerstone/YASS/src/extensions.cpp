#include "extensions.hpp"

#include <algorithm>
#include <charconv>
#include <ostream>
#include <stdexcept>
#include <tuple>
#include <utility>

#if defined(YASS_WITH_CCAMR) && YASS_WITH_CCAMR
#include "yass/sdk.hpp"
#include <ccamr/embed.hpp>
#include <ccamr/vm.hpp>
#include <filesystem>
#endif

namespace yass::extensions {
namespace {

constexpr std::string_view provider_names[] = {
    "sdk", "xbind", "dynidl", "dynload", "dyninvoke", "extens1bl"
};
constexpr std::size_t max_requirements = 32;

bool letter(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}

bool digit(char c) {
    return c >= '0' && c <= '9';
}

bool valid_name(std::string_view name) {
    if (name.empty() || name.size() > 128) return false;
    bool first = true;
    for (char c : name) {
        if (first ? !letter(c) : !(letter(c) || digit(c) || c == '-' || c == '.'))
            return false;
        first = c == '.';
    }
    return !first;
}

std::uint32_t version_component(std::string_view text) {
    std::uint32_t value{};
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (text.empty() || (text.size() > 1 && text.front() == '0') ||
        result.ec != std::errc{} || result.ptr != text.data() + text.size())
        throw std::runtime_error("expected exact MAJOR.MINOR.PATCH requirement version");
    return value;
}

Version parse_version(std::string_view text) {
    const auto first = text.find('.');
    const auto second = first == text.npos ? text.npos : text.find('.', first + 1);
    if (first == text.npos || second == text.npos)
        throw std::runtime_error("expected exact MAJOR.MINOR.PATCH requirement version");
    return {version_component(text.substr(0, first)),
            version_component(text.substr(first + 1, second - first - 1)),
            version_component(text.substr(second + 1))};
}

Provider parse_tourchstone(std::string_view name) {
    for (auto component : {Provider::xbind, Provider::dynidl, Provider::dynload,
                           Provider::dyninvoke, Provider::extens1bl}) {
        if (name == provider_names[static_cast<std::size_t>(component)]) return component;
    }
    throw std::runtime_error("unknown Tourchstone component: " + std::string(name));
}

#if defined(YASS_WITH_CCAMR) && YASS_WITH_CCAMR
constexpr std::size_t max_script_bytes = 16 * 1024;
constexpr std::size_t max_seed_bytes = 64 * 1024;
// Includes the "sygus " prefix on each line. Leave room for profile metadata.
constexpr std::size_t max_expanded_profile_body = 48 * 1024;

std::string normalize_expanded_seed(std::string_view text) {
    if (text.size() > max_expanded_profile_body)
        throw std::runtime_error("CCAMR SyGuS output exceeds size limit");
    std::string normalized, line;
    std::size_t body_size = 0;
    const auto finish_line = [&] {
        if (line.empty()) return;
        body_size += line.size() + sizeof("sygus ");
        if (body_size > max_expanded_profile_body)
            throw std::runtime_error("CCAMR SyGuS output exceeds size limit");
        normalized += line;
        normalized += '\n';
        line.clear();
    };

    // Match profile token normalization without changing SyGuS comment lines.
    bool space = false;
    for (const unsigned char c : text) {
        if (c == '\n') {
            finish_line();
            space = false;
        } else if (c == ' ' || c == '\t' || c == '\r') {
            space = !line.empty();
        } else {
            if (c < 33 || c > 126)
                throw std::runtime_error("invalid byte in CCAMR SyGuS output");
            if (space) line += ' ';
            line += static_cast<char>(c);
            space = false;
        }
    }
    finish_line();
    if (normalized.empty()) throw std::runtime_error("CCAMR returned empty SyGuS");
    return normalized;
}

std::string run_ccamr(std::string_view seed, std::string_view script_path) {
    if (seed.size() > max_seed_bytes)
        throw std::runtime_error("CCAMR SyGuS seed exceeds size limit");
    const std::string path(script_path);
    if (path.find('\0') != path.npos || !std::filesystem::is_regular_file(path))
        throw std::runtime_error("CCAMR profile script must be a regular file");
    const auto source = read_text(path, max_script_bytes);
    if (source.find('\0') != source.npos)
        throw std::runtime_error("invalid byte in CCAMR profile script");

    // Fresh interpreter, no user-installed host calls and no host capabilities.
    // CCAMR is an embedded interpreter for trusted input, not a sandbox.
    ccamr::StateOptions options;
    options.check_types = true;
    options.heap_budget = 4 * 1024 * 1024;
    options.limits.source_bytes = max_script_bytes;
    options.limits.string_bytes = max_seed_bytes;
    options.limits.tokens = 8192;
    options.limits.nesting = 64;
    options.limits.instructions = 100000;
    options.limits.stack = 512;
    options.limits.locals = 512;
    ccamr::State state(std::move(options));
    if (!state.set_global("yass_seed", ccamr::Value(seed)))
        throw std::runtime_error("cannot set CCAMR SyGuS seed");

    auto result = ccamr::eval(state, source);
    if (!result)
        throw std::runtime_error("CCAMR profile expansion (" + std::string(result.status_text()) +
                                 "): " + result.message);
    const auto* expanded = result.value.as_string();
    if (!expanded) throw std::runtime_error("CCAMR profile expansion must return a string");
    return normalize_expanded_seed(*expanded);
}
#endif

} // namespace

bool Declarations::consume(std::span<const std::string> row) {
    if (row.empty()) return false;
    if (row[0] == "expand") {
        if (row.size() != 2 || row[1] != "ccamr")
            throw std::runtime_error("expected expand ccamr");
        if (pending_ccamr_) throw std::runtime_error("duplicate expand ccamr");
        pending_ccamr_ = true;
        return true;
    }
    if (row[0] != "requires") return false;
    Provider provider;
    if (row.size() == 4 && row[1] == "sdk") {
        provider = Provider::sdk;
    } else if (row.size() == 5 && row[1] == "tourchstone") {
        provider = parse_tourchstone(row[2]);
    } else {
        throw std::runtime_error("expected requires sdk NAME VERSION or "
                                 "requires tourchstone COMPONENT NAME VERSION");
    }

    const auto& name = row[row.size() - 2];
    if (!valid_name(name)) throw std::runtime_error("invalid requirement name: " + name);
    Requirement requirement{provider, name, parse_version(row.back())};
    const auto key = [](const Requirement& item) { return std::tie(item.provider, item.name); };
    const auto at = std::lower_bound(requirements_.begin(), requirements_.end(), requirement,
                                     [&](const auto& a, const auto& b) { return key(a) < key(b); });
    if (at != requirements_.end() && key(*at) == key(requirement))
        throw std::runtime_error("duplicate requirement: " + name);
    if (requirements_.size() == max_requirements)
        throw std::runtime_error("too many profile requirements");
    requirements_.insert(at, std::move(requirement));
    return true;
}

void Declarations::write_requirements(std::ostream& out) const {
    require_frozen();
    for (const auto& [provider, name, version] : requirements_) {
        out << "requires ";
        if (provider != Provider::sdk) out << "tourchstone ";
        out << provider_names[static_cast<std::size_t>(provider)] << ' ' << name << ' '
            << std::to_string(version.major) << '.' << std::to_string(version.minor)
            << '.' << std::to_string(version.patch) << '\n';
    }
}

void Declarations::require_frozen() const {
    if (pending_ccamr_)
        throw std::runtime_error("frozen profile cannot contain expand ccamr");
}

std::string Declarations::expand_seed(std::string_view domain, std::string_view seed,
                                      std::optional<std::string_view> script_path) {
    if (!pending_ccamr_) {
        if (script_path) throw std::runtime_error("--ccamr-profile requires expand ccamr");
        return std::string(seed);
    }
    if (domain != "joint_sygus")
        throw std::runtime_error("expand ccamr requires the joint_sygus domain");
    if (!script_path || script_path->empty())
        throw std::runtime_error("expand ccamr requires --ccamr-profile FILE (trusted script)");
#if defined(YASS_WITH_CCAMR) && YASS_WITH_CCAMR
    auto expanded = run_ccamr(seed, *script_path);
    pending_ccamr_ = false;
    return expanded;
#else
    throw std::runtime_error("CCAMR profile expansion is unavailable in this YASS build");
#endif
}

} // namespace yass::extensions
