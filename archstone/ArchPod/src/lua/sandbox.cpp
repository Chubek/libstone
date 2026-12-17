#include "util/logging.hpp"
#include <string>

#ifdef DOMPOD_HAS_LUA
#include <sol/sol.hpp>
#endif

namespace dompod {
namespace lua {

class LuaSandbox {
public:
    LuaSandbox() {
        auto logger = util::get_logger("lua");
        logger->info("Initializing Lua sandbox");
    }

#ifdef DOMPOD_HAS_LUA
    void apply(sol::state &state) {
        auto logger = util::get_logger("lua");
        logger->info("Applying sandbox restrictions");
        state["os"]["execute"] = sol::nil;
        state["os"]["exit"] = sol::nil;
        state["io"] = sol::nil;
        state["package"]["loadlib"] = sol::nil;
    }
#endif
};

} // namespace lua
} // namespace dompod
