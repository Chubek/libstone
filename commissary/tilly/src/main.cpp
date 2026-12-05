#include "manifest.hpp"

#include "tilly/TillySDK.h"

#include <climits>
#include <dlfcn.h>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

std::string read_file(const char *path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error(std::string("cannot open ") + path);
    std::ostringstream bytes;
    bytes << in.rdbuf();
    if (in.bad()) throw std::runtime_error(std::string("cannot read ") + path);
    return bytes.str();
}

tilly_string_t span(const std::string &text) {
    return tilly_string_t{text.data(), text.size()};
}

tilly_status_t write_stream(void *user, tilly_string_t chunk) {
    std::FILE *stream = static_cast<std::FILE *>(user);
    if (chunk.size && std::fwrite(chunk.data, 1, chunk.size, stream) != chunk.size)
        return TILLY_IO;
    std::fflush(stream);
    return TILLY_OK;
}

void print_diagnostics(const tilly_sdk_t *sdk) {
    tilly_owned_string_t rendered{};
    if (tilly_sdk_render_diagnostics(sdk, &rendered) == TILLY_OK && rendered.size)
        std::cerr << std::string(rendered.data, rendered.size);
    tilly_owned_string_destroy(&rendered);
}

int usage() {
    std::cerr << "usage: tilly check PROGRAM\n"
                 "       tilly inspect PROGRAM\n"
                 "       tilly run PROGRAM [PROCEDURE [ARG...]]\n"
                 "       tilly daemon PROGRAM LOGFILE\n"
                 "       tilly kernels [--library PATH] [--catalogue PATH] [--inventory]\n"
                 "       tilly version\n";
    return 2;
}

std::string discover_domainlets_beside_executable() {
    char executable[PATH_MAX];
    const ssize_t length = ::readlink("/proc/self/exe", executable, sizeof(executable) - 1);
    if (length <= 0) return {};
    executable[length] = '\0';
    std::string path(executable);
    const size_t slash = path.find_last_of('/');
    if (slash == std::string::npos) return {};
    path.resize(slash + 1);
    path += "domainlets";
    return ::access(path.c_str(), R_OK) == 0 ? path : std::string();
}

void discover_kernel_beside_executable(std::string &library, std::string &catalogue) {
    char executable[PATH_MAX];
    const ssize_t length = ::readlink("/proc/self/exe", executable, sizeof(executable) - 1);
    if (length <= 0) return;
    executable[length] = '\0';
    std::string path(executable);
    const size_t slash = path.find_last_of('/');
    if (slash == std::string::npos) return;
    path.resize(slash + 1);
    std::string shim = path + "tilly-kernels.so";
    if (::access(shim.c_str(), R_OK) != 0) return;
    library = shim;
    std::string manifest = path + "tilly-kernels.sexp";
    std::ifstream probe(manifest, std::ios::binary | std::ios::ate);
    if (probe && probe.tellg() > 0) catalogue = manifest;
}

int command_kernels(int argc, char **argv) {
    std::string discovered_library;
    std::string discovered_catalogue;
    if (!std::getenv("TILLY_KERNELS")) discover_kernel_beside_executable(discovered_library, discovered_catalogue);
    const char *library = std::getenv("TILLY_KERNELS");
    if (!library && !discovered_library.empty()) library = discovered_library.c_str();
    const char *catalogue = std::getenv("TILLY_KERNELS_CATALOGUE");
    if (!catalogue && !discovered_catalogue.empty()) catalogue = discovered_catalogue.c_str();
    bool inventory = false;
    for (int i = 2; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--library") && i + 1 < argc)
            library = argv[++i];
        else if (!std::strcmp(argv[i], "--catalogue") && i + 1 < argc)
            catalogue = argv[++i];
        else if (!std::strcmp(argv[i], "--inventory"))
            inventory = true;
        else
            return usage();
    }
    if (!library) {
        std::cerr << "tilly kernels: no kernel library; pass --library PATH or set "
                     "TILLY_KERNELS\n";
        return 2;
    }
    tilly_sdk_config_t config{};
    config.struct_size = sizeof(config);
    config.kernel_library = library;
    config.kernel_catalogue = catalogue;
    tilly_sdk_t *sdk = tilly_sdk_create(&config);
    if (!sdk) {
        std::cerr << "tilly kernels: cannot create SDK\n";
        return 1;
    }
    const size_t count = tilly_kernel_count(sdk->kernels);
    std::cout << "kernel-binding " << library << " symbols=" << count << '\n';
    for (size_t i = 0; i < count; ++i) {
        const tilly_kernel_symbol_t *symbol = tilly_kernel_at(sdk->kernels, i);
        std::cout << symbol->name.data << '\t' << symbol->signature.data << '\n';
    }

    /* The generated inventory is data compiled into the shim.  A new kernel
     * discovered by scripts/sync_kernels.pl shows up here without changing the
     * bound symbol table. */
    using InventoryFn = const tilly_kernel_inventory_entry_t *(*)(size_t *);
    union { void *object; InventoryFn function; } cast{};
    cast.object = dlsym(tilly_kernel_library(sdk->kernels),
                        "tilly_kernel_inventory_v1");
    if (cast.function) {
        size_t inventory_count = 0;
        const tilly_kernel_inventory_entry_t *entries = cast.function(&inventory_count);
        std::cout << "kernel-inventory kernels=" << inventory_count << '\n';
        if (inventory) {
            for (size_t i = 0; i < inventory_count; ++i) {
                const auto &entry = entries[i];
                std::cout << std::string(entry.symbol.data, entry.symbol.size) << '\t'
                          << std::string(entry.header.data, entry.header.size) << '\t'
                          << std::string(entry.impl.data, entry.impl.size) << '\t'
                          << entry.function_count << '\n';
            }
        }
    }
    tilly_sdk_destroy(sdk);
    return 0;
}

} // namespace

int main(int argc, char **argv) {
    if (argc < 2) return usage();
    if (!std::strcmp(argv[1], "version")) {
        std::cout << tilly_sdk_version_string() << '\n';
        return 0;
    }
    if (!std::strcmp(argv[1], "kernels")) return command_kernels(argc, argv);

    tilly_executor_mode_t mode;
    bool daemon = false;
    if (!std::strcmp(argv[1], "check") && argc == 3) {
        mode = TILLY_MODE_CHECK;
    } else if (!std::strcmp(argv[1], "inspect") && argc == 3) {
        mode = TILLY_MODE_INSPECT;
    } else if (!std::strcmp(argv[1], "run") && argc >= 3) {
        mode = TILLY_MODE_RUN;
    } else if (!std::strcmp(argv[1], "daemon") && argc == 4) {
        mode = TILLY_MODE_DAEMON;
        daemon = true;
    } else {
        return usage();
    }

    const char *path = argv[2];
    const char *procedure = (!daemon && argc >= 4) ? argv[3] : nullptr;
    const char *daemon_log = daemon ? argv[3] : nullptr;
    std::vector<const char *> inputs;
    for (int i = 4; i < argc; ++i) inputs.push_back(argv[i]);

    try {
        std::string source = read_file(path);
        if (source.find('\0') != std::string::npos)
            throw std::runtime_error("NUL in source");
        const std::string manifest = extract_manifest(source);
        ProgramManifest metadata{};
        if (!manifest.empty()) metadata = validate_manifest(manifest);
        if (daemon && !metadata.daemonizable)
            throw std::runtime_error("manifest requires daemonizable: true");
        if (!daemon && mode != TILLY_MODE_CHECK && mode != TILLY_MODE_INSPECT &&
            metadata.sandbox_requested)
            throw std::runtime_error(
                "execution with a declared sandbox requires a sandbox runner");

        tilly_sdk_config_t config{};
        config.struct_size = sizeof(config);
        config.preludes = TILLY_PRELUDES;
        config.manifest_json = metadata.json.empty() ? nullptr : metadata.json.c_str();
        /* Bind millstone/kernels by default when the shim sits next to the
         * executable.  TILLY_KERNELS overrides the search. */
        std::string default_kernel;
        std::string default_catalogue;
        if (!std::getenv("TILLY_KERNELS"))
            discover_kernel_beside_executable(default_kernel, default_catalogue);

        tilly_output_sink_t sink{};
        sink.struct_size = sizeof(sink);
        sink.write = write_stream;
        sink.user = daemon ? static_cast<void *>(stderr) : static_cast<void *>(stdout);
        config.output = &sink;
        config.kernel_library =
            default_kernel.empty() ? std::getenv("TILLY_KERNELS") : default_kernel.c_str();
        config.kernel_catalogue =
            default_catalogue.empty() ? std::getenv("TILLY_KERNELS_CATALOGUE")
                                      : default_catalogue.c_str();
        tilly_sdk_t *sdk = tilly_sdk_create(&config);
        if (!sdk) {
            std::cerr << path << ": cannot create Tilly SDK\n";
            return 1;
        }
        const std::string domainlets = discover_domainlets_beside_executable();
        if (!domainlets.empty())
            tilly_loader_add_domainlet_directory(
                sdk->loader, tilly_string_t{domainlets.data(), domainlets.size()});

        tilly_run_options_t options{};
        options.struct_size = sizeof(options);
        options.mode = mode;
        options.procedure = procedure;
        options.inputs = inputs.data();
        options.input_count = inputs.size();
        options.daemon_log = daemon_log;

        const tilly_status_t status =
            tilly_sdk_run_source(sdk, span(source), path, &options);
        if (status == TILLY_OK) {
            tilly_sdk_destroy(sdk);
            return 0;
        }
        if (tilly_sdk_failed(sdk)) {
            print_diagnostics(sdk);
        } else {
            std::cerr << path << ": " << tilly_status_name(status) << '\n';
        }
        tilly_sdk_destroy(sdk);
        return 1;
    } catch (const std::exception &error) {
        std::cerr << path << ": " << error.what() << '\n';
        return 1;
    }
}
