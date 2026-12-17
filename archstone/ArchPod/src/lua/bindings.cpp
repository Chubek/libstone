#include "util/logging.hpp"

#ifdef DOMPOD_HAS_LUA
#include <sol/sol.hpp>
#endif

namespace dompod {
namespace lua {

class LuaBindings {
public:
#ifdef DOMPOD_HAS_LUA
    void register_all(sol::state &lua) {
        auto logger = util::get_logger("lua");
        logger->info("Registering Lua bindings");
        register_container_api(lua);
        register_network_api(lua);
        register_storage_api(lua);
    }

private:
    void register_container_api(sol::state &lua) {
        auto container = lua.new_usertype<ContainerBinding>("Container");
        container["id"] = sol::readonly(&ContainerBinding::id);
        container["start"] = &ContainerBinding::start;
        container["stop"] = &ContainerBinding::stop;
    }

    void register_network_api(sol::state &lua) {
        auto net = lua.create_table("network");
        net["create_veth_pair"] = [](const std::string &ns, const std::string &a,
                                      const std::string &b) { return true; };
        net["assign_ip"] = [](const std::string &ns, const std::string &iface,
                               const std::string &ip) { return true; };
    }

    void register_storage_api(sol::state &lua) {
        auto storage = lua.create_table("storage");
        storage["mount"] = [](const std::string &src, const std::string &dst) {
            return true;
        };
    }

    struct ContainerBinding {
        std::string id;
        bool start() { return true; }
        bool stop() { return true; }
    };
#endif
};

} // namespace lua
} // namespace dompod
