#include "util/logging.hpp"
#include <string>

#ifdef DOMPOD_HAS_LUA
#include <sol/sol.hpp>
#endif

namespace dompod {
namespace lua {

class LuaEngine {
public:
    LuaEngine() {
        auto logger = util::get_logger("lua");
        logger->info("Initializing Lua engine");
#ifdef DOMPOD_HAS_LUA
        state_.open_libraries();
#endif
    }

    int load_script(const std::string &path) {
        auto logger = util::get_logger("lua");
        logger->info("Loading Lua script: {}", path);
#ifdef DOMPOD_HAS_LUA
        state_.script_file(path);
#endif
        return 0;
    }

    int execute_string(const std::string &code) {
        auto logger = util::get_logger("lua");
#ifdef DOMPOD_HAS_LUA
        state_.script(code);
#endif
        return 0;
    }

private:
#ifdef DOMPOD_HAS_LUA
    sol::state state_;
#endif
};

} // namespace lua
} // namespace dompod
