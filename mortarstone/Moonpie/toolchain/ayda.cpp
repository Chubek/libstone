#include <filesystem>
#include <iostream>
#include <string>
#include "moonpie/ayda/project.hpp"
#include "moonpie/batteries/registry.hpp"

namespace {

int command_manifest(const std::string& path) {
    moonpie::ayda::ProjectManifestParser parser;
    const auto manifest = parser.parse_file(path);
    std::cout << moonpie::ayda::summarize_manifest(manifest);
    return 0;
}

int command_batteries(const std::string& path) {
    moonpie::batteries::BatteryRegistry registry;
    registry.discover(path);
    for (const auto& battery : registry.list()) {
        std::cout << battery.name << ' ' << battery.entrypoint.string() << '\n';
    }
    return 0;
}

int command_init(const std::string& path, const std::string& name) {
    moonpie::ayda::init_project(path, name);
    std::cout << "initialized " << name << " in " << std::filesystem::path(path).string() << '\n';
    return 0;
}

int command_build(const std::string& path) {
    const auto result = moonpie::ayda::build_project(path);
    std::cout << moonpie::ayda::summarize_build(result);
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3 || argc > 4) {
        std::cerr << "usage: ayda <manifest|batteries|build> <path>\n";
        std::cerr << "   or: ayda init <path> [name]\n";
        return 1;
    }

    try {
        const std::string command = argv[1];
        if (command == "manifest") {
            return command_manifest(argv[2]);
        }
        if (command == "batteries") {
            return command_batteries(argv[2]);
        }
        if (command == "init") {
            const std::filesystem::path root = argv[2];
            const std::string name = argc == 4 ? argv[3] : root.filename().string();
            return command_init(root.string(), name);
        }
        if (command == "build") {
            return command_build(argv[2]);
        }

        std::cerr << "unknown command: " << command << '\n';
        return 1;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 2;
    }
}
