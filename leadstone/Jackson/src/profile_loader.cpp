#include "dombuild/profile_loader.h"
#include "dombuild/lua_runtime.h"
#include <lua.hpp>
#include <fstream>
#include <sstream>

namespace dombuild {

ProfileLoader::ProfileLoader(LuaRuntime &lua) : lua_(lua) {}

ProfileLoader::~ProfileLoader() = default;

bool ProfileLoader::load_standard_profile(const std::string &name) {
    std::string path = "dombuild/stdprofile/" + name + ".lua";
    if (!lua_.execute_file(path)) {
        return false;
    }

    // Extract profile info from the returned table
    lua_State *L = lua_.state();
    if (lua_istable(L, -1)) {
        ProfileInfo info;
        info.name = name;
        info.path = path;

        lua_getfield(L, -1, "version");
        if (lua_isstring(L, -1)) info.version = lua_tostring(L, -1);
        lua_pop(L, 1);

        lua_getfield(L, -1, "extensions");
        if (lua_istable(L, -1)) {
            lua_getfield(L, -1, "source");
            if (lua_istable(L, -1)) {
                lua_pushnil(L);
                while (lua_next(L, -2) != 0) {
                    if (lua_isstring(L, -1)) {
                        std::string ext = lua_tostring(L, -1);
                        info.extensions.push_back(ext);
                        ext_to_profile_[ext] = name;
                    }
                    lua_pop(L, 1);
                }
            }
            lua_pop(L, 1);
        }
        lua_pop(L, 1);

        profiles_[name] = info;
        lua_pop(L, 1);
    }

    return true;
}

bool ProfileLoader::load_custom_profile(const std::string &path) {
    if (!lua_.execute_file(path)) {
        return false;
    }

    lua_State *L = lua_.state();
    if (lua_istable(L, -1)) {
        ProfileInfo info;
        info.path = path;

        lua_getfield(L, -1, "name");
        if (lua_isstring(L, -1)) info.name = lua_tostring(L, -1);
        lua_pop(L, 1);

        lua_getfield(L, -1, "version");
        if (lua_isstring(L, -1)) info.version = lua_tostring(L, -1);
        lua_pop(L, 1);

        if (!info.name.empty()) {
            profiles_[info.name] = info;
        }
        lua_pop(L, 1);
    }

    return true;
}

const ProfileInfo *ProfileLoader::find_profile(const std::string &name) const {
    auto it = profiles_.find(name);
    return (it != profiles_.end()) ? &it->second : nullptr;
}

const ProfileInfo *ProfileLoader::find_profile_for_extension(const std::string &ext) const {
    auto it = ext_to_profile_.find(ext);
    if (it != ext_to_profile_.end()) {
        return find_profile(it->second);
    }
    return nullptr;
}

StringList ProfileLoader::available_profiles() const {
    StringList names;
    for (const auto &kv : profiles_) {
        names.push_back(kv.first);
    }
    return names;
}

} // namespace dombuild
