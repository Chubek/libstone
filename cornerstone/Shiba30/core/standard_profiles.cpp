#include <shiba30/frontend_manifest.hpp>
#include <shiba30/pascal.hpp>
#include <shiba30/scheme.hpp>
#include <shiba30_features.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace shiba30::frontend {
void register_c23_services(registry&);

namespace {
namespace fs = std::filesystem;
const char module_anchor = 0;

fs::path frontend_library() {
#ifdef _WIN32
    HMODULE module = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                           GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&module_anchor), &module)) {
        std::wstring name(32768, L'\0');
        const auto size = GetModuleFileNameW(module, name.data(), static_cast<DWORD>(name.size()));
        if (size && size < name.size()) {
            name.resize(size);
            return fs::path(name);
        }
    }
#else
    Dl_info info{};
    if (dladdr(&module_anchor, &info) && info.dli_fname)
        return fs::path(info.dli_fname);
#endif
    throw profile_error("cannot locate the Shiba30 frontend library");
}

fs::path shipped_profiles() {
    const auto library_dir = fs::canonical(frontend_library()).parent_path();
    std::error_code error;
    if (fs::equivalent(library_dir, SHIBA30_PROFILE_BUILD_ROOT, error))
        return SHIBA30_PROFILE_SOURCE_DIR;
    return (library_dir / SHIBA30_PROFILE_INSTALL_RELATIVE).lexically_normal();
}
}

registry standard_registry() {
    auto result = language_neutral_registry();
    result.add_service({"pascal.frontend",role::parser,{},[](sh_context* c){return install_pascal(c);}});
    result.add_service({"scheme.frontend",role::parser,{},[](sh_context* c){return install_scheme(c);}});

    const auto directory = shipped_profiles();
    auto load = [&](std::string_view name) {
        const auto file = directory / name / "profile.yaml";
        if (load_manifest(result, file) != name)
            throw profile_error("unexpected profile name in " + file.string());
    };
    if (sh_has_capability("language.c23")) {
        register_c23_services(result);
        load("c23");
    }
    load("pascal");
    load("scheme");
    load("scheme-eqsat");
    if (sh_has_capability("parser.external")) {
        for (auto name : {"python", "typescript", "lua", "standardml"})
            load(name);
    }
    return result;
}
}
