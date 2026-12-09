#include "manifest.hpp"
#include "marble.hpp"

#include "tilly/TillySDK.h"

#include <cstring>
#include <cstdio>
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
                 "       tilly marble COMMAND [ARG...]\n"
                 "       tilly version\n";
    return 2;
}

int run_cli(int argc, char **argv, const tilly_marble::Execution *project) {
    if (argc < 2) return usage();
    if (!std::strcmp(argv[1], "marble"))
        return tilly_marble::command(argc - 2, argv + 2, run_cli);
    if (!std::strcmp(argv[1], "version")) {
        std::cout << tilly_sdk_version_string() << '\n';
        return 0;
    }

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
        std::string source = project ? project->source : read_file(path);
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
        tilly_output_sink_t sink{};
        sink.struct_size = sizeof(sink);
        sink.write = write_stream;
        sink.user = daemon ? static_cast<void *>(stderr) : static_cast<void *>(stdout);
        config.output = &sink;
        tilly_sdk_t *sdk = tilly_sdk_create(&config);
        if (!sdk) {
            std::cerr << path << ": cannot create Tilly SDK\n";
            return 1;
        }
        if (project) {
            for (const auto &module : project->modules) {
                if (tilly_loader_add_module(sdk->loader, span(module.name), span(module.source),
                                            TILLY_MODULE_FORMS) != TILLY_OK) {
                    print_diagnostics(sdk);
                    tilly_sdk_destroy(sdk);
                    return 1;
                }
            }
        }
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

} // namespace

int main(int argc, char **argv) { return run_cli(argc, argv, nullptr); }
