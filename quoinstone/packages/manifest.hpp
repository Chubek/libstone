#pragma once

#include <compare>
#include <filesystem>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace quoinstone::packages {

struct Id {
    std::string name;
    std::string version;
    auto operator<=>(const Id&) const = default;
};

struct Manifest {
    Id id;
    std::vector<Id> dependencies;
};

// Throws std::runtime_error for malformed or oversized input.
Manifest parse_manifest(std::string_view text);
// Reads only the explicitly named local file, with the same byte limit as parsing.
Manifest read_manifest(const std::filesystem::path& path);

// Every selected identity must be explicitly approved by the host. This
// approves metadata identities, not code or contents.
// Returns dependencies before dependents, deterministically; throws on error.
std::vector<Id> resolve(const std::vector<Manifest>& catalog,
                        const std::vector<Id>& roots,
                        const std::set<Id>& approved);

} // namespace quoinstone::packages
