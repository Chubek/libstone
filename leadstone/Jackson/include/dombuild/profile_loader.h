#ifndef DOMBUILD_PROFILE_LOADER_H
#define DOMBUILD_PROFILE_LOADER_H

#include "dombuild/types.h"
#include <string>
#include <vector>
#include <unordered_map>

namespace dombuild {

class LuaRuntime;

struct ProfileInfo {
    std::string name;
    std::string version;
    std::string path;
    StringList extensions;
    StringList provides;
};

class ProfileLoader {
public:
    explicit ProfileLoader(LuaRuntime &lua);
    ~ProfileLoader();

    bool load_standard_profile(const std::string &name);
    bool load_custom_profile(const std::string &path);

    const ProfileInfo *find_profile(const std::string &name) const;
    const ProfileInfo *find_profile_for_extension(const std::string &ext) const;

    StringList available_profiles() const;
    const std::unordered_map<std::string, ProfileInfo> &profiles() const { return profiles_; }

private:
    LuaRuntime &lua_;
    std::unordered_map<std::string, ProfileInfo> profiles_;
    std::unordered_map<std::string, std::string> ext_to_profile_;
};

} // namespace dombuild

#endif // DOMBUILD_PROFILE_LOADER_H
