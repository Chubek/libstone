#include "internal.hpp"

#include "tilly/TillySDK.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <new>
#include <sstream>
#include <string>

extern "C" const char tilly_builtin_library_bundle[] __attribute__((weak));

namespace {

tilly_string_t span(const std::string &s) { return tilly_string_t{s.data(), s.size()}; }
tilly_string_t span(const char *s) {
    return tilly_string_t{s, s ? std::strlen(s) : 0};
}

std::string read_file(const char *path, bool &ok) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        ok = false;
        return {};
    }
    std::ostringstream bytes;
    bytes << in.rdbuf();
    ok = !in.bad();
    return bytes.str();
}

} // namespace

extern "C" {

const char *tilly_sdk_version_string(void) { return "Tilly SDK 1.0.0 (tilly-expand)"; }
uint32_t tilly_sdk_abi_version(void) { return TILLY_SDK_ABI_VERSION; }

tilly_sdk_t *tilly_sdk_create(const tilly_sdk_config_t *config) {
    if (!config || config->struct_size < sizeof(tilly_sdk_config_t)) return nullptr;
    auto *sdk = new (std::nothrow) tilly_sdk_t{};
    if (!sdk) return nullptr;
    sdk->struct_size = sizeof(tilly_sdk_t);
    sdk->abi_version = TILLY_SDK_ABI_VERSION;
    sdk->host = config->host;

    sdk->diagnostics = config->diagnostics;
    if (!sdk->diagnostics) {
        sdk->diagnostics = tilly_diagnostics_create();
        if (!sdk->diagnostics) {
            delete sdk;
            return nullptr;
        }
        sdk->flags |= TILLY_SDK_OWN_DIAGNOSTICS;
    }

    sdk->loader = tilly_loader_create(sdk->diagnostics);
    sdk->directives = tilly_directive_registry_create(sdk->diagnostics);
    sdk->intrinsics = tilly_intrin_registry_create(sdk->diagnostics);
    sdk->kernels = tilly_kernel_registry_create(sdk->diagnostics, sdk->intrinsics);
    sdk->frontend = tilly_frontend_create(sdk->diagnostics);
    if (!sdk->loader || !sdk->directives || !sdk->intrinsics || !sdk->kernels ||
        !sdk->frontend) {
        tilly_sdk_destroy(sdk);
        return nullptr;
    }

    const char *bundle = config->library_bundle;
    size_t bundle_size = config->library_bundle_size;
    if (!bundle && tilly_builtin_library_bundle) {
        bundle = tilly_builtin_library_bundle;
        bundle_size = std::strlen(bundle);
    }
    if (bundle && bundle_size)
        tilly_loader_add_bundle(sdk->loader, bundle, bundle_size);
    if (config->preludes)
        tilly_loader_set_preludes(sdk->loader, span(config->preludes));
    const char *domainlet_path = config->domainlet_path;
    if (!domainlet_path) domainlet_path = std::getenv("TILLY_DOMAINLET_PATH");
    if (domainlet_path) tilly_loader_set_domainlet_path(sdk->loader, span(domainlet_path));
    tilly_loader_bind_prelude_defaults(sdk->loader);

    tilly_executor_config_t executor{};
    executor.struct_size = sizeof(executor);
    executor.diagnostics = sdk->diagnostics;
    executor.loader = sdk->loader;
    executor.directives = sdk->directives;
    executor.intrinsics = sdk->intrinsics;
    executor.kernels = sdk->kernels;
    if (config->engine && config->engine_size)
        executor.engine = tilly_string_t{config->engine, config->engine_size};
    if (bundle && bundle_size)
        executor.library_bundle = tilly_string_t{bundle, bundle_size};
    if (config->manifest_json)
        executor.manifest_json = span(config->manifest_json);
    if (config->preludes) executor.preludes = span(config->preludes);
    executor.output = config->output;
    executor.host = config->host;
    sdk->executor = tilly_executor_create(&executor);
    if (!sdk->executor) {
        tilly_sdk_destroy(sdk);
        return nullptr;
    }

    if (config->kernel_library) {
        const tilly_status_t status =
            config->kernel_catalogue
                ? tilly_kernel_bind_catalogue_file(sdk->kernels, config->kernel_catalogue,
                                                   config->kernel_library)
                : tilly_kernel_bind_library(sdk->kernels, config->kernel_library);
        if (status != TILLY_OK) {
            tilly_sdk_destroy(sdk);
            return nullptr;
        }
    }
    return sdk;
}

void tilly_sdk_destroy(tilly_sdk_t *sdk) {
    if (!sdk) return;
    tilly_executor_destroy(sdk->executor);
    tilly_frontend_destroy(sdk->frontend);
    tilly_kernel_registry_destroy(sdk->kernels);
    tilly_intrin_registry_destroy(sdk->intrinsics);
    tilly_directive_registry_destroy(sdk->directives);
    tilly_loader_destroy(sdk->loader);
    if (sdk->flags & TILLY_SDK_OWN_DIAGNOSTICS) tilly_diagnostics_destroy(sdk->diagnostics);
    delete sdk;
}

tilly_status_t tilly_sdk_run_source(tilly_sdk_t *sdk, tilly_string_t source,
                                    const char *source_name,
                                    const tilly_run_options_t *options) {
    if (!sdk || !sdk->frontend || !sdk->executor) return TILLY_INVALID_ARGUMENT;
    const tilly_forms_t *forms = nullptr;
    if (tilly_frontend_parse(sdk->frontend, source, source_name, &forms) != TILLY_OK)
        return TILLY_REJECT;
    return tilly_executor_run(sdk->executor, forms, options);
}

tilly_status_t tilly_sdk_run_file(tilly_sdk_t *sdk, const char *path,
                                  const tilly_run_options_t *options) {
    if (!sdk || !path) return TILLY_INVALID_ARGUMENT;
    bool ok = true;
    const std::string bytes = read_file(path, ok);
    if (!ok) {
        tilly_diagnostics_error(sdk->diagnostics, "tilly.sdk.io", tilly_span_t{},
                                "cannot open %s", path);
        return TILLY_IO;
    }
    return tilly_sdk_run_source(sdk, span(bytes), path, options);
}

tilly_string_t tilly_sdk_output(const tilly_sdk_t *sdk) {
    return sdk ? tilly_executor_output(sdk->executor) : tilly_string_t{nullptr, 0};
}

int tilly_sdk_failed(const tilly_sdk_t *sdk) {
    return sdk ? tilly_diagnostics_failed(sdk->diagnostics) : 1;
}

tilly_status_t tilly_sdk_render_diagnostics(const tilly_sdk_t *sdk,
                                            tilly_owned_string_t *out) {
    if (!sdk || !out) return TILLY_INVALID_ARGUMENT;
    return tilly_diagnostics_render(sdk->diagnostics, out);
}

} // extern "C"
