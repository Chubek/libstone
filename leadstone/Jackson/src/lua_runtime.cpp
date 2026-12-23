#include "dombuild/lua_runtime.h"
#include <lua.hpp>
#include <fstream>
#include <sstream>

namespace dombuild {

LuaRuntime::LuaRuntime() = default;

LuaRuntime::~LuaRuntime() {
    shutdown();
}

bool LuaRuntime::init() {
    if (initialized_) return true;

    L_ = luaL_newstate();
    if (!L_) {
        errors_.push_back("failed to create Lua state");
        return false;
    }

    luaL_openlibs(L_);

    if (!setup_paths()) {
        errors_.push_back("failed to setup Lua paths");
        return false;
    }

    if (!register_api()) {
        errors_.push_back("failed to register dombuild Lua API");
        return false;
    }

    initialized_ = true;
    return true;
}

void LuaRuntime::shutdown() {
    if (L_) {
        lua_close(L_);
        L_ = nullptr;
    }
    initialized_ = false;
}

bool LuaRuntime::setup_paths() {
    lua_getglobal(L_, "package");
    lua_getfield(L_, -1, "path");
    std::string path = lua_tostring(L_, -1);
    path += ";./dombuild/stdprofile/?.lua";
    path += ";./dombuild/meta/?.lua";
    path += ";./dombuild/profiles/?.lua";
    lua_pop(L_, 1);
    lua_pushstring(L_, path.c_str());
    lua_setfield(L_, -2, "path");
    lua_pop(L_, 1);
    return true;
}

bool LuaRuntime::register_api() {
    // Register dombuild global table
    lua_newtable(L_);

    // dombuild.version
    lua_pushstring(L_, "0.1.0");
    lua_setfield(L_, -2, "version");

    // dombuild.log(message)
    lua_pushcfunction(L_, [](lua_State *L) -> int {
        const char *msg = luaL_checkstring(L, 1);
        // log to stderr for now
        fprintf(stderr, "[dombuild] %s\n", msg);
        return 0;
    });
    lua_setfield(L_, -2, "log");

    lua_setglobal(L_, "dombuild");

    return true;
}

bool LuaRuntime::load_profile(const std::string &name, const std::string &path) {
    if (!initialized_) return false;

    if (luaL_dofile(L_, path.c_str()) != LUA_OK) {
        report_error("failed to load profile '" + name + "' from " + path + ": " + lua_tostring(L_, -1));
        lua_pop(L_, 1);
        return false;
    }
    return true;
}

bool LuaRuntime::load_meta_targets(const std::string &path) {
    return load_profile("meta", path);
}

bool LuaRuntime::load_stdlib(const std::string &path) {
    return load_profile("stdlib", path);
}

bool LuaRuntime::call_function(const std::string &func_name, const StringMap &args,
                                StringMap &out_results) {
    if (!initialized_) return false;

    lua_getglobal(L_, func_name.c_str());
    if (!lua_isfunction(L_, -1)) {
        lua_pop(L_, 1);
        errors_.push_back("function '" + func_name + "' not found");
        return false;
    }

    // Push args as a table
    lua_newtable(L_);
    for (const auto &kv : args) {
        lua_pushstring(L_, kv.second.c_str());
        lua_setfield(L_, -2, kv.first.c_str());
    }
    lua_pushinteger(L_, static_cast<lua_Integer>(args.size()));

    if (lua_pcall(L_, 2, 1, 0) != LUA_OK) {
        report_error("error calling '" + func_name + "': " + lua_tostring(L_, -1));
        lua_pop(L_, 1);
        return false;
    }

    // Read results table
    if (lua_istable(L_, -1)) {
        lua_pushnil(L_);
        while (lua_next(L_, -2) != 0) {
            if (lua_isstring(L_, -1)) {
                out_results[lua_tostring(L_, -2)] = lua_tostring(L_, -1);
            }
            lua_pop(L_, 1);
        }
    }
    lua_pop(L_, 1);
    return true;
}

bool LuaRuntime::execute_string(const std::string &code, const std::string &chunk_name) {
    if (!initialized_) return false;

    if (luaL_loadbuffer(L_, code.c_str(), code.size(), chunk_name.c_str()) != LUA_OK ||
        lua_pcall(L_, 0, 0, 0) != LUA_OK) {
        report_error(lua_tostring(L_, -1));
        lua_pop(L_, 1);
        return false;
    }
    return true;
}

bool LuaRuntime::execute_file(const std::string &path) {
    if (!initialized_) return false;

    if (luaL_dofile(L_, path.c_str()) != LUA_OK) {
        report_error("error executing " + path + ": " + lua_tostring(L_, -1));
        lua_pop(L_, 1);
        return false;
    }
    return true;
}

void LuaRuntime::report_error(const std::string &msg) {
    errors_.push_back(msg);
}

} // namespace dombuild
