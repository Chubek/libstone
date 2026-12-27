#include <shiba30/detail/c23_native_services.hpp>

namespace shiba30::frontend {

void register_c23_services(registry& r) {
    detail::add_c23_native_services(r);
}

} // namespace shiba30::frontend
