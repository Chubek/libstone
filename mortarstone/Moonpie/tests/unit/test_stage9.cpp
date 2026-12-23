#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#include "moonpie/ayda/project.hpp"
#include "moonpie/codegen/xbyak_engine.hpp"

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

std::string read_text(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
}

std::vector<std::uint8_t> read_bytes(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
}

void test_build_applies_manifest_passes_and_writes_native_image() {
    const std::filesystem::path root = "/tmp/moonpie-stage9-project";
    std::filesystem::remove_all(root);

    moonpie::ayda::init_project(root, "stage9-app");
    {
        std::ofstream source(root / "src" / "main.lua");
        source << "local folded = \"42\"\n";
    }

    const auto result = moonpie::ayda::build_project(root);

    require(result.applied_passes.size() == 1, "build should apply manifest pass");
    require(result.applied_passes.front() == "constant-folding", "build should report applied pass");
    require(result.resolved_stencils.size() == 0, "default scaffold should not resolve stencils");
    require(result.used_stencil_symbols.empty(), "default scaffold should not record used stencils");
    require(std::filesystem::exists(result.native_image_path), "build should write native image");

    const auto image_bytes = read_bytes(result.native_image_path);
    const auto image = moonpie::codegen::NativeImage::deserialize(image_bytes);
    require(image.constant_value.type == moonpie::runtime::LuaValue::Type::Number, "native image should capture folded constant");
    require(image.constant_value.as_number() == 42.0, "native image should preserve folded result");

    const auto artifact = read_text(result.artifact_path);
    require(artifact.find("passes: 1") != std::string::npos, "artifact should report applied passes");
    require(artifact.find("native image: ") != std::string::npos, "artifact should report native image path");

    std::filesystem::remove_all(root);
}

void test_build_resolves_manifest_stencils() {
    const std::filesystem::path root = "/tmp/moonpie-stage9-stencils";
    std::filesystem::remove_all(root);

    moonpie::ayda::init_project(root, "stage9-stencils");
    auto manifest = moonpie::ayda::make_default_manifest("stage9-stencils");
    manifest.stencils.push_back(std::string{MOONPIE_SOURCE_ROOT} + "/stencils/custom_ops.c");
    {
        std::ofstream manifest_file(root / "QaMR.yaml");
        manifest_file << moonpie::ayda::serialize_manifest(manifest);
    }

    const auto result = moonpie::ayda::build_project(root);
    require(result.resolved_stencils.size() == 1, "build should resolve configured stencil");
    require(result.stencil_symbols.size() == 10, "build should expose builtin stencil symbols");
    require(result.used_stencil_symbols.empty(), "resolved but unused stencils should not be marked as used");
    require(result.resolved_stencils.front().filename() == "custom_ops.c", "build should retain stencil path");

    const auto artifact = read_text(result.artifact_path);
    require(artifact.find("stencils: 1") != std::string::npos, "artifact should report stencil count");
    require(artifact.find("used stencils: 0") != std::string::npos, "artifact should report used stencil count");

    std::filesystem::remove_all(root);
}

void test_build_rejects_unknown_pass() {
    const std::filesystem::path root = "/tmp/moonpie-stage9-bad-pass";
    std::filesystem::remove_all(root);

    moonpie::ayda::init_project(root, "stage9-bad-pass");
    auto manifest = moonpie::ayda::make_default_manifest("stage9-bad-pass");
    manifest.papermoon_passes.push_back("inline-functions");
    {
        std::ofstream manifest_file(root / "QaMR.yaml");
        manifest_file << moonpie::ayda::serialize_manifest(manifest);
    }

    bool threw = false;
    try {
        (void)moonpie::ayda::build_project(root);
    } catch (const moonpie::ayda::AydaError& error) {
        threw = std::string(error.what()).find("unsupported PaperMoon pass") != std::string::npos;
    }
    require(threw, "build should reject unsupported passes");

    std::filesystem::remove_all(root);
}

} // namespace

int main() {
    try {
        test_build_applies_manifest_passes_and_writes_native_image();
        test_build_resolves_manifest_stencils();
        test_build_rejects_unknown_pass();
        std::cout << "stage9 tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "stage9 test failure: " << error.what() << '\n';
        return 1;
    }
}
