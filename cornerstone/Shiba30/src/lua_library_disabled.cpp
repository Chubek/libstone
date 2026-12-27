#include "lua_library.hpp"
#include "internal.hpp"
#include <ccamr/vm.hpp>

namespace shiba_lua {
struct Libraries::Impl {
    static ccamr::Value reject(ccamr::State &, std::span<const ccamr::Value>, ccamr::Span where) {
        throw ccamr::Error(where, "native plugins unavailable in this build");
    }
};
Libraries::Libraries(const sh_context *) : impl(std::make_unique<Impl>()) {}
Libraries::~Libraries() = default;
void Libraries::bind(ccamr::State &state, const char *table) {
    const string prefix = string(table) + ".";
    require(state.register_function(prefix + "load_library", &Impl::reject) &&
            state.register_function(prefix + "load_plugin", &Impl::reject) &&
            state.register_function(prefix + "call", &Impl::reject),
            "could not initialize disabled Lua native library bindings");
}
}
