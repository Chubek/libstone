#pragma once
#include "Plugin.hpp"
#if defined(__unix__) || defined(__APPLE__)
#include <dlfcn.h>
#include <cstring>
namespace Henpeck::sdk {
// This loads explicitly selected, trusted native code into the process.
// Neither the ABI nor the proof kernel is a process isolation mechanism.
inline void load_native(Registry& registry, const std::string& path) {
    fp::require(!path.empty() && path.find('\0') == std::string::npos, "invalid extension path");
    auto* handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!handle) { const char* error = dlerror(); throw fp::Error(error ? error : "native extension load failed"); }
    std::shared_ptr<void> owner(handle, [](void* h) { dlclose(h); });
    dlerror();
    void* raw = dlsym(handle, HENPECK_PLUGIN_ENTRY);
    const char* error = dlerror();
    fp::require(!error && raw, "native extension entry unavailable");
    henpeck_plugin_entry_v1 entry = nullptr;
    static_assert(sizeof(entry) == sizeof(raw), "POSIX symbol pointer size mismatch");
    std::memcpy(&entry, &raw, sizeof(entry));
    const auto* descriptor = entry();
    fp::require(descriptor != nullptr, "native extension descriptor missing");
    registry.add_native(*descriptor, std::move(owner));
}
}
#endif
