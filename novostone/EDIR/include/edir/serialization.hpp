#ifndef NOVOSTONE_EDIR_SERIALIZATION_HPP
#define NOVOSTONE_EDIR_SERIALIZATION_HPP
#include <edir/model.hpp>
#include <filesystem>
#include <stdexcept>

namespace edir {
// These bounds are imposed before schema conversion. Callers may lower or
// raise them within the implementation's hard ceilings.
struct SerializationLimits {
    std::size_t max_bytes=8u<<20;
    std::size_t max_depth=64;
    std::size_t max_nodes=500000;
};
class SerializationError : public std::invalid_argument {
public:
    using std::invalid_argument::invalid_argument;
};

// Both serializers and readers validate the complete profile. The JSON
// serialization is deterministic, uses exact decimal strings for uint64_t
// fields, and emits hex strings for wire bytes. A pretty serialization is
// presentation only; the EDIR/1 binary always contains compact canonical JSON.
std::string to_json(const Profile&, bool pretty=false);
Profile from_json(std::string_view, SerializationLimits={});
Bytes to_binary(const Profile&);
Profile from_binary(std::span<const std::uint8_t>, SerializationLimits={});
// Detects the binary container by magic, otherwise parses as JSON. No script
// execution, extension loading, or implicit path resolution takes place.
Profile load_profile(const std::filesystem::path&, SerializationLimits={});
// Validates and produces all output before opening the destination. An
// operating-system write failure itself is not transactional.
void save_profile(const std::filesystem::path&,const Profile&,bool binary=false);
} // namespace edir
#endif
