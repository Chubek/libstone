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

std::string read_file(const std::filesystem::path& path) {
    std::ifstream input(path);
    return std::string((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
}

void test_build_project_helper() {
    const std::filesystem::path root = "/tmp/moonpie-stage8-helper";
    std::filesystem::remove_all(root);

    moonpie::ayda::init_project(root, "stage8-helper");
    const auto result = moonpie::ayda::build_project(root);

    require(result.manifest.name == "stage8-helper", "build helper should parse manifest");
    require(result.statement_count == 1, "build helper should count scaffolded statements");
    require(result.final_value.type == moonpie::runtime::LuaValue::Type::String, "build helper should evaluate scaffolded source");
    require(result.final_value.as_string() == "Hello from stage8-helper!", "build helper should retain final value");
    require(std::filesystem::exists(result.artifact_path), "build helper should write build artifact");

    const auto artifact = read_file(result.artifact_path);
    require(artifact.find("name: stage8-helper") != std::string::npos, "artifact should summarize project name");
    require(artifact.find("result: Hello from stage8-helper!") != std::string::npos, "artifact should summarize final value");

    std::filesystem::remove_all(root);
}

void test_ayda_build_cli() {
    const std::filesystem::path root = "/tmp/moonpie-stage8-cli";
    std::filesystem::remove_all(root);

    const std::string init_command =
        std::string("\"") + AYDA_TOOL_PATH + "\" init \"" + root.string() + "\" cli-app";
    require(std::system(init_command.c_str()) == 0, "ayda init should succeed before build");

    const std::filesystem::path output_path = "/tmp/moonpie_stage8_build.txt";
    const std::string build_command =
        std::string("\"") + AYDA_TOOL_PATH + "\" build \"" + root.string() + "\" > " + output_path.string();
    require(std::system(build_command.c_str()) == 0, "ayda build should succeed");

    const auto output = read_file(output_path);
    require(output.find("name: cli-app") != std::string::npos, "ayda build should print manifest summary");
    require(output.find("statements: 1") != std::string::npos, "ayda build should report statement count");

    const auto artifact = read_file(root / "build" / "moonpie.build.txt");
    require(artifact.find("result: Hello from cli-app!") != std::string::npos, "ayda build should emit build artifact");

    std::filesystem::remove_all(root);
    std::filesystem::remove(output_path);
}

void test_ayda_build_failure_for_missing_source() {
    const std::filesystem::path root = "/tmp/moonpie-stage8-missing-source";
    std::filesystem::remove_all(root);

    moonpie::ayda::init_project(root, "missing-source");
    std::filesystem::remove(root / "src" / "main.lua");

    const int exit_code = std::system((std::string("\"") + AYDA_TOOL_PATH + "\" build \"" + root.string() + "\" > /tmp/moonpie_stage8_missing.txt 2>&1").c_str());
    require(exit_code != 0, "ayda build should fail when no source is present");

    const auto output = read_file("/tmp/moonpie_stage8_missing.txt");
    require(output.find("failed to locate project source") != std::string::npos, "ayda build should explain missing source");

    std::filesystem::remove_all(root);
    std::filesystem::remove("/tmp/moonpie_stage8_missing.txt");
}

} // namespace

int main() {
    try {
        test_build_project_helper();
        test_ayda_build_cli();
        test_ayda_build_failure_for_missing_source();
        std::cout << "stage8 tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "stage8 test failure: " << error.what() << '\n';
        return 1;
    }
}
