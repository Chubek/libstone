#include "dombuild/piper.h"
#include "dombuild/plugin.h"

#include <iostream>
#include <string>
#include <vector>
#include <cstdlib>
#include <filesystem>
#include <unistd.h>

namespace {

std::string get_stdlib_dir() {
    // Try to find stdlib relative to the plugin
    // Plugin is at: <prefix>/lib/dombuild/plugins/
    // Stdlib is at: <prefix>/share/dombuild/stdlib/
    // Or in-tree: <build>/plugins/ and <source>/stdlib/
    char *executable_path = std::getenv("DOMBUILD_EXECUTABLE_PATH");
    std::filesystem::path base;

    if (executable_path) {
        base = std::filesystem::path(executable_path).parent_path().parent_path();
    } else {
        // Fallback: try to find via __FILE__
        base = std::filesystem::path(__FILE__).parent_path().parent_path();
    }

    // Check common locations
    std::vector<std::filesystem::path> candidates = {
        base / "share" / "dombuild" / "stdlib",
        base / "stdlib",
        base.parent_path() / "share" / "dombuild" / "stdlib",
        base.parent_path() / "stdlib",
    };

    for (const auto &candidate : candidates) {
        if (std::filesystem::exists(candidate / "piper" / "__init__.py")) {
            return candidate.string();
        }
    }

    return "";
}

int run_python_module(const std::string &module, const std::vector<std::string> &args) {
    std::string stdlib_dir = get_stdlib_dir();
    if (!stdlib_dir.empty()) {
        // Prepend to PYTHONPATH
        std::string pythonpath = stdlib_dir;
        const char *existing = std::getenv("PYTHONPATH");
        if (existing && *existing) {
            pythonpath += ":";
            pythonpath += existing;
        }
        setenv("PYTHONPATH", pythonpath.c_str(), 1);
    }

    std::vector<char *> argv;
    argv.push_back(const_cast<char *>("python3"));
    argv.push_back(const_cast<char *>("-m"));
    argv.push_back(const_cast<char *>(module.c_str()));
    for (const auto &arg : args) {
        argv.push_back(const_cast<char *>(arg.c_str()));
    }
    argv.push_back(nullptr);

    execvp("python3", argv.data());
    std::cerr << "error: failed to launch python3 -m " << module << "\n";
    return 127;
}

std::string get_install_dir() {
    // Default to Python's user site-packages
    // Piper Python module will resolve the actual target
    return "";
}

} // namespace

int dombuild_piper_main(int argc, const char *const *argv) {
    std::vector<std::string> args;
    for (int i = 0; i < argc; ++i) {
        args.push_back(argv[i]);
    }

    if (args.empty()) {
        std::cerr << "Usage: piper <command> [args...]\n";
        std::cerr << "Commands: install, list, show, remove, config, index\n";
        return 1;
    }

    const std::string &cmd = args[0];
    if (cmd == "install" || cmd == "list" || cmd == "show" || cmd == "remove" ||
        cmd == "config" || cmd == "index" || cmd == "help") {
        args.erase(args.begin());
        return run_python_module("piper", args);
    }

    std::cerr << "Unknown command: " << cmd << "\n";
    return 1;
}