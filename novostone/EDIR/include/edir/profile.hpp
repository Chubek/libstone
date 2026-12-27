#ifndef NOVOSTONE_EDIR_PROFILE_HPP
#define NOVOSTONE_EDIR_PROFILE_HPP
#include <edir/model.hpp>
#include <edir/serialization.hpp>
#include <map>

namespace edir {
// Identities never change during replacement: form ID, feature name, or
// (register bank, register name). Renaming requires explicit remove and add.
struct RegisterKey {
    std::string bank,name;
    bool operator==(const RegisterKey&) const=default;
};
struct ProfileOverlay {
    std::uint32_t version=schema_version;
    std::string name;
    std::optional<std::uint16_t> max_bytes;
    std::optional<std::string> default_mode;
    std::optional<std::vector<std::string>> default_features;
    std::vector<std::string> add_modes,remove_modes;
    std::vector<Feature> add_features,replace_features;
    std::vector<std::string> remove_features;
    std::vector<Register> add_registers,replace_registers;
    std::vector<RegisterKey> remove_registers;
    std::vector<Form> add_forms,replace_forms;
    std::vector<std::string> remove_forms;
    std::optional<std::vector<LengthRule>> length_rules;
    bool operator==(const ProfileOverlay&) const=default;
};
Profile derive_profile(const Profile& base,const ProfileOverlay& patch);
std::string overlay_to_json(const ProfileOverlay&,bool pretty=false);
ProfileOverlay overlay_from_json(std::string_view,SerializationLimits={});

class ProfileRegistry {
    // Materialized validated profiles. Derivation can refer only to a
    // previously registered profile; no unresolved inheritance or cycles.
    std::map<std::string,Profile,std::less<>> profiles_;
public:
    void add(Profile);
    void add_derived(std::string_view base,const ProfileOverlay&);
    const Profile& at(std::string_view name) const;
    bool contains(std::string_view name) const noexcept;
    std::vector<std::string> names() const;
};
} // namespace edir
#endif
