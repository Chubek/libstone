#pragma once

#include <cstdint>
#include <iosfwd>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace yass::extensions {

enum class Provider { sdk, xbind, dynidl, dynload, dyninvoke, extens1bl };

struct Version {
    std::uint32_t major, minor, patch;
};

struct Requirement {
    Provider provider;
    std::string name;
    Version version;
};

class Declarations {
public:
    // Consumes extension rows; reports false for rows owned by the domain.
    bool consume(std::span<const std::string> row);
    std::span<const Requirement> requirements() const noexcept { return requirements_; }
    void write_requirements(std::ostream& out) const;
    void require_frozen() const;

    // Generation only: resolve an opted-in expansion before typed plan
    // construction and replace the pending directive with its concrete seed.
    std::string expand_seed(std::string_view domain, std::string_view seed,
                            std::optional<std::string_view> script_path = {});

private:
    std::vector<Requirement> requirements_;
    bool pending_ccamr_ = false;
};

} // namespace yass::extensions
