#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include "moonpie/ayda/project.hpp"

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void test_richer_manifest_parser() {
    moonpie::ayda::ProjectManifestParser parser;
    const auto manifest = parser.parse_file(std::string{MOONPIE_SOURCE_ROOT} + "/QaMR.yaml");

    require(manifest.papermoon_passes.size() == 2, "manifest should parse papermoon passes");
    require(manifest.stencils.size() == 1, "manifest should parse stencils");
    require(manifest.papermoon_passes.front() == "constant-folding", "manifest should preserve pass order");
    require(manifest.stencils.front() == "stencils/custom_ops.c", "manifest should parse stencil path");
}

void test_manifest_roundtrip_helpers() {
    auto manifest = moonpie::ayda::make_default_manifest("demo-project");
    manifest.dependencies.push_back("moonpie-core: ^1.0");
    manifest.batteries.push_back("batteries.json");
    manifest.stencils.push_back("stencils/demo.c");

    const auto yaml = moonpie::ayda::serialize_manifest(manifest);
    moonpie::ayda::ProjectManifestParser parser;
    const auto reparsed = parser.parse(yaml);

    require(reparsed.name == "demo-project", "serialized manifest should round-trip name");
    require(reparsed.dependencies.size() == 1, "serialized manifest should round-trip dependencies");
    require(reparsed.batteries.size() == 1, "serialized manifest should round-trip batteries");
    require(reparsed.papermoon_passes.size() == 1, "serialized manifest should round-trip passes");
    require(reparsed.stencils.size() == 1, "serialized manifest should round-trip stencils");
}

void test_ayda_init_cli() {
    const std::filesystem::path root = "/tmp/moonpie-stage7-project";
    std::filesystem::remove_all(root);

    const std::string command =
        std::string("\"") + AYDA_TOOL_PATH + "\" init \"" + root.string() + "\" sample-app";
    const int exit_code = std::system(command.c_str());
    require(exit_code == 0, "ayda init should succeed");

    require(std::filesystem::exists(root / "QaMR.yaml"), "ayda init should write QaMR.yaml");
    require(std::filesystem::exists(root / "src" / "main.lua"), "ayda init should write src/main.lua");

    moonpie::ayda::ProjectManifestParser parser;
    const auto manifest = parser.parse_file(root / "QaMR.yaml");
    require(manifest.name == "sample-app", "ayda init should use requested project name");

    std::ifstream main_file(root / "src" / "main.lua");
    const std::string main_source((std::istreambuf_iterator<char>(main_file)), std::istreambuf_iterator<char>());
    require(main_source.find("Hello from sample-app!") != std::string::npos, "ayda init should scaffold hello-world source");

    std::filesystem::remove_all(root);
}

} // namespace

int main() {
    try {
        test_richer_manifest_parser();
        test_manifest_roundtrip_helpers();
        test_ayda_init_cli();
        std::cout << "stage7 tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "stage7 test failure: " << error.what() << '\n';
        return 1;
    }
}
