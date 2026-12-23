/**
 * main.cpp — DOMBuild CLI entry point
 *
 * Usage:
 *   dombuild enact [--file DOMBuildFile] [--root project] [targets...]
 *   dombuild emit [--backend ninja|make|cmake|meson|bazel] [--output dir]
 *   dombuild init [--language c|rust|cpp|python] [--name name] [--backend ninja]
 *   dombuild version
 *   dombuild help
 */

#include "dombuild.h"
#include "dombuild/types.h"
#include "dombuild/project.h"
#include "dombuild/beeld_parser.h"
#include "dombuild/bindlet_bridge.h"
#include "dombuild/lua_runtime.h"
#include "dombuild/profile_loader.h"
#include "dombuild/executor.h"
#include "dombuild/scheduler.h"
#include "dombuild/dep_graph.h"
#include "dombuild/cache.h"
#include "dombuild/fingerprint.h"
#include "dombuild/hermetic.h"
#include "dombuild/meta_emitter.h"
#include "dombuild/diagnostics.h"
#include "dombuild/init.h"
#include "dombuild/config.h"
#include "dombuild/services.h"
#include "dombuild/piper.h"

#include <iostream>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <filesystem>
#include <fstream>
#include <unistd.h>

#ifndef DOMBUILD_PROJECT_DRIVER
#define DOMBUILD_PROJECT_DRIVER ""
#endif

namespace {

void print_usage(const char *prog) {
    std::cerr << "DOMBuild " << "0.1.0" << " — Language-Agnostic, Hermetic Build System\n\n";
    std::cerr << "Usage: " << prog << " <command> [options]\n\n";
    std::cerr << "Commands:\n";
    std::cerr << "  enact [targets...]           Execute the build (direct mode)\n";
    std::cerr << "  emit [options]               Generate build files for another system\n";
    std::cerr << "  init [options]               Initialize a new DOMBuild project\n";
    std::cerr << "  piper [args...]              Python package installer (pip replacement)\n";
    std::cerr << "  cache [stats|clear|gc]       Inspect/manage the LMDB action cache (--cache-dir)\n";
    std::cerr << "  version                      Print version\n";
    std::cerr << "  help                         Show this message\n\n";
    std::cerr << "  pool / fetch / registry      Package pool and registry services\n";
    std::cerr << "  git backend / fetch / ls-remote  Native Git transport\n";
    std::cerr << "  env / seal                   Environment and encrypted file services\n";
    std::cerr << "  Use '<command> --help' for service commands.\n\n";
    std::cerr << "Options:\n";
    std::cerr << "  --file <path>                DOMBuildFile path (default: ./DOMBuildFile)\n";
    std::cerr << "  --root <path>                Project root directory\n";
    std::cerr << "  --backend <name>             Meta backend: ninja, make, cmake, meson, bazel\n";
    std::cerr << "  --output <dir>               Output directory for meta mode\n";
    std::cerr << "  --language <name>            Language for 'init' command\n";
    std::cerr << "  --name <name>                Project name for 'init' command\n";
    std::cerr << "  --jobs <n>                   Parallel jobs (default: 1)\n";
    std::cerr << "  --keep-going                 Continue after errors\n";
    std::cerr << "  --verbose                    Verbose output\n";
    std::cerr << "  --dry-run                    Validate and print build actions without execution\n";
    std::cerr << "  --cache-dir <path>           Cache directory\n";
    std::cerr << "  --no-cache                   Disable caching\n";
    std::cerr << "  --sandbox                    Enable sandboxed execution\n";
    std::cerr << "  --offline                    Disable network access\n";
    std::cerr << "  --preset <name>              Select a composed-project preset\n";
    std::cerr << "  --list-presets               List composed-project presets\n";
    std::cerr << "  --venvfs <mounted-view>       Use a read-only environment view\n";
    std::cerr << "  plan / packages / acquire / presets  Inspect composed projects\n";
    std::cerr << "  workflow [options] NAME [-- args]  Run a manifest installation workflow\n";
    std::cerr << "  --plugin <path>              Load a DOMBuild plugin before execution\n";
    std::cerr << "  --domainlet-path <path>      Path to domainlet package\n";
}

int cmd_enact(const std::string &file_path,
              const std::string &root_dir,
              const std::string &domainlet_path,
              const std::vector<std::string> &plugin_paths,
              const std::string &cache_dir,
              bool no_cache,
              bool keep_going,
              bool verbose,
              bool dry_run,
              int jobs,
              const std::vector<std::string> &targets) {
    // Initialize bindlet runtime
    int rc = dombuild_runtime_init(domainlet_path.c_str());
    if (rc != DOMBUILD_OK) {
        std::cerr << "error: failed to initialize runtime: " << dombuild_last_error() << "\n";
        return 1;
    }

    // Set executable path for plugins to find stdlib
    char exe_path[4096];
    ssize_t len = readlink("/proc/self/exe", exe_path, sizeof(exe_path) - 1);
    if (len > 0) {
        exe_path[len] = '\0';
        setenv("DOMBUILD_EXECUTABLE_PATH", exe_path, 1);
    }

    for (const auto &plugin_path : plugin_paths) {
        rc = dombuild_plugin_load(plugin_path.c_str());
        if (rc != DOMBUILD_OK) {
            std::cerr << "error: failed to load plugin '" << plugin_path
                      << "': " << dombuild_last_error() << "\n";
            dombuild_runtime_shutdown();
            return 1;
        }
    }

    // Parse DOMBuildFile
    dombuild::BeeldParser parser;
    auto result = parser.parse_file(file_path);

    if (!result.errors.empty()) {
        for (const auto &err : result.errors) {
            std::cerr << "error: " << err << "\n";
        }
        dombuild_runtime_shutdown();
        return 1;
    }

    if (!result.project) {
        std::cerr << "error: no project found in " << file_path << "\n";
        dombuild_runtime_shutdown();
        return 1;
    }

    auto &project = *result.project;
    project.set_file_path(file_path);

    if (!root_dir.empty()) {
        project.set_root(root_dir);
    }

    // Setup diagnostics
    dombuild::DiagnosticEngine diag;

    // Setup bindlet bridge
    dombuild::BindletBridge bridge;
    if (!bridge.init(domainlet_path)) {
        std::cerr << "error: bindlet bridge initialization failed\n";
        dombuild_runtime_shutdown();
        return 1;
    }

    // Setup Lua runtime for profiles
    dombuild::LuaRuntime lua;
    if (!lua.init()) {
        std::cerr << "warning: Lua runtime initialization failed, profiles disabled\n";
    }

    // Setup cache
    auto cache_path = std::filesystem::path(project.effective_root()) / (cache_dir.empty() ? "build/cache" : cache_dir);
    std::unique_ptr<dombuild::Cache> cache;
    if (!dry_run) {
        cache = std::make_unique<dombuild::Cache>(cache_path.string());
        cache->set_enabled(!no_cache);
    }

    // Execute
    dombuild::Executor executor(project, bridge, diag);
    executor.set_cache(cache.get());
    executor.set_dry_run(dry_run);
    executor.set_keep_going(keep_going);
    executor.set_verbose(verbose);
    executor.set_jobs(jobs);

    bool ok;
    if (targets.empty()) {
        ok = executor.build_default();
    } else {
        ok = executor.build(targets);
    }

    // Print diagnostics
    std::cerr << diag.format_all();

    bridge.shutdown();
    dombuild_runtime_shutdown();

    return ok ? 0 : 1;
}

int cmd_emit(const std::string &file_path,
             const std::string &backend_str,
             const std::string &output_dir,
              const std::string &domainlet_path) {
    (void)domainlet_path;
    // Parse DOMBuildFile
    dombuild::BeeldParser parser;
    auto result = parser.parse_file(file_path);

    if (!result.errors.empty()) {
        for (const auto &err : result.errors) {
            std::cerr << "error: " << err << "\n";
        }
        return 1;
    }

    if (!result.project) {
        std::cerr << "error: no project found in " << file_path << "\n";
        return 1;
    }

    auto &project = *result.project;

    dombuild_backend_t backend = DOMBUILD_BACKEND_NINJA;
    if (backend_str == "make") backend = DOMBUILD_BACKEND_MAKE;
    else if (backend_str == "ninja") backend = DOMBUILD_BACKEND_NINJA;
    else if (backend_str == "cmake") backend = DOMBUILD_BACKEND_CMAKE;
    else if (backend_str == "meson") backend = DOMBUILD_BACKEND_MESON;
    else if (backend_str == "bazel") backend = DOMBUILD_BACKEND_BAZEL;
    else { std::cerr << "error: unknown backend '" << backend_str << "'\n"; return 1; }

    dombuild::DiagnosticEngine diag;
    dombuild::MetaEmitter emitter(project, diag);

    std::string out_dir = output_dir.empty() ? "build/meta/" + backend_str : output_dir;

    if (!emitter.emit(backend, out_dir)) {
        std::cerr << diag.format_all();
        return 1;
    }

    std::cout << "Generated " << backend_str << " build files in " << out_dir << "\n";
    return 0;
}

int cmd_init(const std::string &language,
             const std::string &name,
             const std::string &backend) {
    dombuild::InitOptions opts;
    opts.language = language;
    opts.name = name;
    opts.backend = backend;

    dombuild::ProjectInitializer init(opts);
    if (!init.initialize()) {
        std::cerr << "error: failed to initialize project\n";
        return 1;
    }

    std::cout << "Initialized DOMBuild project";
    if (!name.empty()) std::cout << " '" << name << "'";
    std::cout << "\n";
    std::cout << "  Created: DOMBuildFile\n";
    std::cout << "  Created: src/main." << (language.empty() ? "c" : language == "cpp" ? "cpp" : language == "rust" ? "rs" : "c") << "\n";
    std::cout << "  Created: dombuild/ directory structure\n";
    std::cout << "  Created: build/ directory structure\n";
    return 0;
}

int cmd_cache(const std::string &cache_dir, const std::vector<std::string> &args) {
    const std::string operation = args.empty() ? "stats" : args[0];
    const std::string dir = cache_dir.empty() ? "build/cache" : cache_dir;
    dombuild::Cache cache(dir);
    if (!cache.lmdb_active() && operation != "clear") {
        std::cerr << "note: LMDB cache inactive at " << dir
                  << "; showing flat-file fallback information only\n";
    }
    if (operation == "stats") {
        const auto stats = cache.stats();
        std::cout << "cache directory: " << dir << "\n"
                  << "  backend:      " << (cache.lmdb_active() ? "lmdb" : "flat-file") << "\n"
                  << "  actions:      " << stats.actions << "\n"
                  << "  acquisitions: " << stats.acquisitions << "\n"
                  << "  hits:         " << stats.hits << "\n"
                  << "  misses:       " << stats.misses << "\n"
                  << "  stores:       " << stats.stores << "\n"
                  << "  evictions:    " << stats.evictions << "\n"
                  << "  value bytes:  " << stats.bytes << "\n"
                  << "  map size:     " << stats.map_size << "\n";
        return 0;
    }
    if (operation == "clear") {
        const bool cleared = cache.clear();
        std::cout << (cleared ? "cleared " : "failed to clear ") << dir << "\n";
        return cleared ? 0 : 1;
    }
    if (operation == "gc") {
        uint64_t max_entries = args.size() > 1 ? std::strtoull(args[1].c_str(), nullptr, 10) : 100000;
        uint64_t max_age = args.size() > 2 ? std::strtoull(args[2].c_str(), nullptr, 10) : 0;
        std::cout << "evicted " << cache.gc(max_entries, max_age) << " entr(ies)\n";
        return 0;
    }
    std::cerr << "usage: dombuild cache [stats|clear|gc [max-entries] [max-age-seconds]] [--cache-dir DIR]\n";
    return 2;
}

} // anonymous namespace

int main(int argc, char **argv) {
    // Composed package manifests use the stdlib project driver. Native Beeld
    // files continue through the action engine below.
    if (argc > 1) {
        std::string file = "DOMBuildFile";
        for (int i = 2; i + 1 < argc; ++i)
            if (std::string(argv[i]) == "--file") file = argv[i + 1];
        std::ifstream input(file);
        input >> std::ws;
        const std::string command = argv[1];
        if (input.peek() == '{' && (command == "build" || command == "enact" ||
            command == "plan" || command == "packages" || command == "acquire" || command == "presets" || command == "workflow" || command == "--list-presets")) {
            std::error_code ec;
            auto executable = std::filesystem::read_symlink("/proc/self/exe", ec);
            auto driver = executable.parent_path() / "../share/dombuild/project_driver.py";
            if (!std::filesystem::exists(driver)) {
                driver = DOMBUILD_PROJECT_DRIVER;
                if (driver.empty()) driver = std::filesystem::path(__FILE__).parent_path().parent_path() / "tools/project_driver.py";
            }
            std::string script = driver.lexically_normal().string();
            if (!executable.empty())
                setenv("DOMBUILD_EXECUTABLE_PATH", executable.c_str(), 1);
            std::vector<char *> args{const_cast<char *>("python3"), script.data()};
            if (command == "--list-presets") args.push_back(const_cast<char *>("presets"));
            for (int i = command == "--list-presets" ? 2 : 1; i < argc; ++i) args.push_back(argv[i]);
            args.push_back(nullptr);
            execvp("python3", args.data());
            std::cerr << "error: cannot launch composed-project driver: " << script << "\n";
            return 1;
        }
    }
    int handled = 0;
    int service_status = dbld_services_cli(argc, argv, &handled);
    if (handled) return service_status;
    if (argc < 2) {
        print_usage(argv[0]);
        return 1;
    }

    std::string command = argv[1];

    // Handle piper command early - forward all remaining args
    if (command == "piper") {
        std::vector<const char *> piper_argv;
        for (int j = 2; j < argc; ++j) {
            piper_argv.push_back(argv[j]);
        }
        piper_argv.push_back(nullptr);
        return dombuild_piper_main(static_cast<int>(piper_argv.size()) - 1, piper_argv.data());
    }

    // Parse options
    std::string file_path = "DOMBuildFile";
    std::string root_dir;
    std::string backend = "ninja";
    std::string output_dir;
    std::string language = "c";
    std::string name;
    std::string domainlet_path = "domainlet";
    std::string cache_dir;
    std::vector<std::string> plugin_paths;
    std::string proxy;
    std::string proxy_command;
    bool no_cache = false;
    bool keep_going = false;
    bool verbose = false;
    bool dry_run = false;
    int jobs = 1;
    std::vector<std::string> targets;

    int i = 2;
    while (i < argc) {
        std::string arg = argv[i];
        if (arg == "--file" && i + 1 < argc) {
            file_path = argv[++i];
        } else if (arg == "--root" && i + 1 < argc) {
            root_dir = argv[++i];
        } else if (arg == "--backend" && i + 1 < argc) {
            backend = argv[++i];
        } else if (arg == "--output" && i + 1 < argc) {
            output_dir = argv[++i];
        } else if (arg == "--language" && i + 1 < argc) {
            language = argv[++i];
        } else if (arg == "--name" && i + 1 < argc) {
            name = argv[++i];
        } else if (arg == "--domainlet-path" && i + 1 < argc) {
            domainlet_path = argv[++i];
        } else if (arg == "--cache-dir" && i + 1 < argc) {
            cache_dir = argv[++i];
        } else if (arg == "--plugin" && i + 1 < argc) {
            plugin_paths.push_back(argv[++i]);
        } else if (arg == "--jobs" && i + 1 < argc) {
            try {
                size_t consumed = 0;
                std::string value = argv[++i];
                jobs = std::stoi(value, &consumed);
                if (jobs <= 0 || consumed != value.size()) throw std::invalid_argument("jobs");
            } catch (const std::exception &) {
                std::cerr << "error: --jobs requires a positive integer\n";
                return 1;
            }
        } else if (arg == "--proxy" && i + 1 < argc) {
            proxy = argv[++i];
        } else if (arg == "--proxy-command" && i + 1 < argc) {
            proxy_command = argv[++i];
        } else if (arg == "--no-cache") {
            no_cache = true;
        } else if (arg == "--keep-going") {
            keep_going = true;
        } else if (arg == "--verbose") {
            verbose = true;
        } else if (arg == "--dry-run") {
            dry_run = true;
        } else if (arg == "--help" || arg == "-h") {
            print_usage(argv[0]);
            return 0;
        } else if (arg[0] != '-') {
            targets.push_back(arg);
        } else {
            std::cerr << "unknown option: " << arg << "\n";
            return 1;
        }
        i++;
    }

    if (dry_run && command != "enact" && command != "build") {
        std::cerr << "error: --dry-run is supported for build/enact only\n";
        return 1;
    }
    if (!proxy.empty()) {
        setenv("HTTP_PROXY", proxy.c_str(), 1);
        setenv("HTTPS_PROXY", proxy.c_str(), 1);
        setenv("ALL_PROXY", proxy.c_str(), 1);
    }
    if (!proxy_command.empty()) {
        setenv("DOMBUILD_PIPER_PROXY_COMMAND", proxy_command.c_str(), 1);
    }
    if (command == "enact" || command == "build") {
        return cmd_enact(file_path, root_dir, domainlet_path, plugin_paths, cache_dir,
                         no_cache, keep_going, verbose, dry_run, jobs, targets);
    } else if (command == "emit" || command == "generate") {
        return cmd_emit(file_path, backend, output_dir, domainlet_path);
    } else if (command == "init") {
        return cmd_init(language, name, backend);
    } else if (command == "cache") {
        return cmd_cache(cache_dir, targets);
    } else if (command == "version" || command == "--version") {
        std::cout << "DOMBuild 0.1.0\n";
        return 0;
    } else if (command == "help" || command == "--help" || command == "-h") {
        print_usage(argv[0]);
        return 0;
    } else {
        std::cerr << "unknown command: " << command << "\n";
        print_usage(argv[0]);
        return 1;
    }
}
