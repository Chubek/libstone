#include <cstdlib>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include "moonpie/ayda/project.hpp"
#include "moonpie/batteries/registry.hpp"

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void test_manifest_parser() {
    moonpie::ayda::ProjectManifestParser parser;
    const auto manifest = parser.parse_file(std::string{MOONPIE_SOURCE_ROOT} + "/QaMR.yaml");

    require(manifest.name == "moonpie-project", "manifest should parse project name");
    require(manifest.version == "1.0.0", "manifest should parse version");
    require(manifest.dependencies.size() == 1, "manifest should parse dependencies");
    require(manifest.batteries.size() == 2, "manifest should parse batteries");
    require(manifest.build.compiler == "clang++", "manifest should parse compiler");
    require(manifest.build.flags.size() == 2, "manifest should parse flags");
}

void test_battery_discovery() {
    moonpie::batteries::BatteryRegistry registry;
    registry.discover(std::string{MOONPIE_SOURCE_ROOT} + "/batteries");

    require(registry.size() >= 2, "battery discovery should find repo batteries");
    require(registry.require("http").entrypoint.filename() == "init.lua", "battery discovery should expose entrypoints");
    require(registry.require("json").entrypoint.filename() == "init.lua", "battery discovery should expose json battery");
}

void test_ayda_manifest_cli() {
    const std::string output_path = "/tmp/moonpie_stage6_manifest.txt";
    const std::string command =
        std::string("\"") + AYDA_TOOL_PATH + "\" manifest \"" + MOONPIE_SOURCE_ROOT + "/QaMR.yaml\" > " + output_path;

    const int exit_code = std::system(command.c_str());
    require(exit_code == 0, "ayda manifest command should succeed");

    std::ifstream output(output_path);
    const std::string summary((std::istreambuf_iterator<char>(output)), std::istreambuf_iterator<char>());
    require(summary.find("name: moonpie-project") != std::string::npos, "ayda manifest should summarize name");
    require(summary.find("batteries: 2") != std::string::npos, "ayda manifest should summarize batteries");
    std::remove(output_path.c_str());
}

void test_ayda_batteries_cli() {
    const std::string output_path = "/tmp/moonpie_stage6_batteries.txt";
    const std::string command =
        std::string("\"") + AYDA_TOOL_PATH + "\" batteries \"" + MOONPIE_SOURCE_ROOT + "/batteries\" > " + output_path;

    const int exit_code = std::system(command.c_str());
    require(exit_code == 0, "ayda batteries command should succeed");

    std::ifstream output(output_path);
    const std::string listing((std::istreambuf_iterator<char>(output)), std::istreambuf_iterator<char>());
    require(listing.find("http ") != std::string::npos, "ayda batteries should list http battery");
    require(listing.find("json ") != std::string::npos, "ayda batteries should list json battery");
    std::remove(output_path.c_str());
}

} // namespace

int main() {
    try {
        test_manifest_parser();
        test_battery_discovery();
        test_ayda_manifest_cli();
        test_ayda_batteries_cli();
        std::cout << "stage6 tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "stage6 test failure: " << error.what() << '\n';
        return 1;
    }
}
