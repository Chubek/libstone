#include "latex_runtime.h"

#include "../core/source_commands.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace quotex {
namespace {

namespace fs = std::filesystem;

std::string_view trim(std::string_view value) {
    const auto start = value.find_first_not_of(" \t\r\n");
    if (start == value.npos) return {};
    return value.substr(start, value.find_last_not_of(" \t\r\n") - start + 1);
}

std::vector<fs::path> package_roots() {
    std::vector<fs::path> roots;
#ifdef DOMLATEX_STDLIB_DIR
    roots.emplace_back(DOMLATEX_STDLIB_DIR);
#endif
    if (const char* env = std::getenv("DOMLATEX_PACKAGE_PATH")) {
        std::string_view paths(env);
        while (!paths.empty()) {
            const auto colon = paths.find(':');
            const auto root = trim(paths.substr(0, colon));
            if (!root.empty()) roots.emplace_back(root);
            if (colon == paths.npos) break;
            paths.remove_prefix(colon + 1);
        }
    }
    roots.emplace_back(".");
    return roots;
}

// Inspect old bridge descriptors without loading package code. Plain .sty
// files had no executable implementation at this boundary.
bool check_package(std::string_view name) {
    if (name.empty() || !std::all_of(name.begin(), name.end(), [](unsigned char ch) {
            return std::isalnum(ch) || ch == '_' || ch == '-' || ch == '.';
        }) || name == "." || name == "..") return false;

    const std::string filename = std::string(name) + ".sty";
    for (const auto& root : package_roots()) {
        for (const auto& path : {root / name / filename, root / "packages" / name / filename,
                                 root / filename}) {
            std::error_code ec;
            if (!fs::is_regular_file(path, ec)) continue;
            std::ifstream style(path);
            if (!style) continue;
            for (std::string line; std::getline(style, line);) {
                const auto directive = trim(line);
                if (directive.starts_with("% domlatex-domscript:") ||
                    directive.starts_with("% domlatex-command:")) {
                    throw std::runtime_error("package '" + std::string(name) + "' (" +
                                             path.string() + ") uses the obsolete Domscript bridge");
                }
            }
            return true;
        }
    }
    // The distributed bridge package is no longer installed. Keep a useful
    // diagnostic for documents that still request it.
    if (name == "domdesign")
        throw std::runtime_error("package 'domdesign' uses the obsolete Domscript bridge");
    return false;
}

} // namespace

bool LatexRuntime::load_package(const std::string& package_name, const std::string&) {
    install();
    try {
        if (check_package(trim(package_name))) return true;
        std::cerr << "quolatex: package '" << package_name << "' not found\n";
    } catch (const std::runtime_error& error) {
        std::cerr << "quolatex: " << error.what() << '\n';
    }
    return false;
}

std::string LatexRuntime::preprocess_packages(const std::string& text,
                                              const std::string& source_name) {
    std::string out;
    std::size_t pos = 0;
    std::size_t copied = 0;
    std::string_view command;
    while (source::next_control_word(text, pos, command)) {
        if (command != "usepackage") continue;
        const auto start = pos - command.size() - 1;
        auto arg = pos;
        source::skip_space(text, arg);
        std::string_view options;
        if (arg < text.size() && text[arg] == '[') {
            if (!source::group(text, arg, '[', ']', options)) continue;
            source::skip_space(text, arg);
        }
        std::string_view packages;
        if (!source::group(text, arg, '{', '}', packages)) continue;
        std::string names;
        for (std::size_t i = 0; i < packages.size();) {
            if (packages[i] == '%') source::skip_comment(packages, i);
            else names.push_back(packages[i++]);
        }
        std::string_view names_left(names);
        while (!names_left.empty()) {
            const auto comma = names_left.find(',');
            try {
                check_package(trim(names_left.substr(0, comma)));
            } catch (const std::runtime_error& error) {
                throw std::runtime_error(source_name + ": " + error.what());
            }
            if (comma == names_left.npos) break;
            names_left.remove_prefix(comma + 1);
        }
        out.append(text, copied, start - copied);
        copied = pos = arg;
    }
    out.append(text, copied, text.npos);
    return out;
}

} // namespace quotex
