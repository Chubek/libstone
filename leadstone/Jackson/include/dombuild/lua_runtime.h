#ifndef DOMBUILD_LUA_RUNTIME_H
#define DOMBUILD_LUA_RUNTIME_H

#include "dombuild/types.h"
#include <string>
#include <vector>
#include <memory>

struct lua_State;

namespace dombuild {

class LuaRuntime {
public:
    LuaRuntime();
    ~LuaRuntime();

    bool init();
    void shutdown();

    bool load_profile(const std::string &name, const std::string &path);
    bool load_meta_targets(const std::string &path);
    bool load_stdlib(const std::string &path);

    bool call_function(const std::string &func_name, const StringMap &args,
                       StringMap &out_results);

    bool execute_string(const std::string &code, const std::string &chunk_name = "<string>");
    bool execute_file(const std::string &path);

    lua_State *state() { return L_; }

    StringList get_errors() const { return errors_; }

private:
    lua_State *L_ = nullptr;
    bool initialized_ = false;
    StringList errors_;

    void report_error(const std::string &msg);
    bool setup_paths();
    bool register_api();
};

} // namespace dombuild

#endif // DOMBUILD_LUA_RUNTIME_H
