#pragma once
// Optional development CLI adapter for trusted, in-process C++ plugins.
#include <ccamr/ccamr.hpp>

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

#if defined(__unix__) || defined(__APPLE__)
#include <dlfcn.h>
#endif

namespace ccamr_tool {

class NativeLibraries {
public:
    NativeLibraries() = default;
    NativeLibraries(const NativeLibraries&) = delete;
    NativeLibraries& operator=(const NativeLibraries&) = delete;

    ~NativeLibraries() {
#if defined(__unix__) || defined(__APPLE__)
        for (const auto& entry : handles_) dlclose(entry.second);
#endif
    }

    // This adapter and its libraries must outlive the state and its VM.
    void install(ccamr::State& state) {
        if (!state.register_value(kContext, ccamr::Value(
                static_cast<ccamr::LightUserdata>(reinterpret_cast<std::uintptr_t>(this)))) ||
            !state.register_multi_function("__ccamr.meta.native_library", &load))
            throw ccamr::Error({}, "cannot install CLI native library loader");
    }

private:
    static constexpr const char* kContext = "__ccamr.cli.native_libraries";

    static ccamr::ValueList load(ccamr::State& state, std::span<const ccamr::Value> args,
                                 ccamr::Span where) {
        using namespace ccamr;
        if (!state.capabilities().native_modules)
            throw StateError(ErrorKind::unsupported, where, "native library capability denied");
#if defined(__unix__) || defined(__APPLE__)
        const auto* path = args.empty() ? nullptr : args[0].as_string();
        if (path == nullptr || path->find('\0') != std::string::npos ||
            !std::filesystem::path(*path).is_absolute())
            throw Error(where, "native library requires an absolute path");
        stdlib::require_modules(state, where, "meta.load_library");
        stdlib::require_read(state, where, "meta.load_library", *path);
        const Value* context = state.find_value(kContext);
        const auto* handle = context == nullptr ? nullptr : context->as_light_userdata();
        if (handle == nullptr) throw Error(where, "missing CLI native library context");
        auto* libraries = reinterpret_cast<NativeLibraries*>(
            static_cast<std::uintptr_t>(*handle));
        auto entry = libraries->handles_.find(*path);
        if (entry == libraries->handles_.end()) {
            entry = libraries->handles_.emplace(*path, nullptr).first;
            entry->second = dlopen(path->c_str(), RTLD_NOW | RTLD_LOCAL);
            if (entry->second == nullptr) {
                libraries->handles_.erase(entry);
                const char* error = dlerror();
                throw Error(where, error == nullptr ? "cannot open native library" : error);
            }
        }
        dlerror();
        using Init = void (*)(State*, Value*);
        auto init = reinterpret_cast<Init>(dlsym(entry->second, "ccamr_library_v1"));
        if (const char* error = dlerror()) throw Error(where, error);
        if (init == nullptr) throw Error(where, "missing native entry point ccamr_library_v1");
        Value result;
        init(&state, &result);
        if (!is_table(result)) throw Error(where, "native library must return a table");
        return ValueList(std::vector<Value>{std::move(result)});
#else
        (void)args;
        throw StateError(ErrorKind::unsupported, where, "native libraries unavailable on this host");
#endif
    }

    std::map<std::string, void*> handles_;
};

}  // namespace ccamr_tool
