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

std::vector<std::uint8_t> read_bytes(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
}

void test_native_image_round_trips_embedded_stencils() {
    moonpie::codegen::NativeImage image;
    image.constant_value = moonpie::runtime::LuaValue::make_number(7.0);
    image.machine_code = {0xaa, 0xbb};
    image.embedded_stencils.push_back({{0x01, 0x02, 0x03}, "moonpie_stencil_fast_add"});

    const auto bytes = image.serialize();
    const auto restored = moonpie::codegen::NativeImage::deserialize(bytes);

    require(restored.embedded_stencils.size() == 1, "native image should round-trip embedded stencil count");
    require(restored.embedded_stencils.front().symbol_name == "moonpie_stencil_fast_add", "native image should round-trip stencil symbol");
    require(restored.embedded_stencils.front().code.size() == 3, "native image should round-trip stencil bytes");
}

void test_build_extracts_real_stencil_object_code() {
    const std::filesystem::path root = "/tmp/moonpie-stage10-project";
    std::filesystem::remove_all(root);

    moonpie::ayda::init_project(root, "stage10-app");
    auto manifest = moonpie::ayda::make_default_manifest("stage10-app");
    manifest.stencils.push_back(std::string{MOONPIE_BUILD_ROOT} + "/stencils/CMakeFiles/stencils.dir/custom_ops.c.o");
    {
        std::ofstream manifest_file(root / "QaMR.yaml");
        manifest_file << moonpie::ayda::serialize_manifest(manifest);
    }

    const auto result = moonpie::ayda::build_project(root);
    require(std::filesystem::exists(result.native_image_path), "build should emit native image");

    const auto image = moonpie::codegen::NativeImage::deserialize(read_bytes(result.native_image_path));
    require(!image.embedded_stencils.empty(), "build should embed extracted stencil code");

    bool found_add = false;
    for (const auto& stencil : image.embedded_stencils) {
        if (stencil.symbol_name == "moonpie_stencil_fast_add") {
            found_add = !stencil.code.empty();
        }
    }
    require(found_add, "build should embed fast_add stencil bytes from object file");

    std::filesystem::remove_all(root);
}

} // namespace

int main() {
    try {
        test_native_image_round_trips_embedded_stencils();
        test_build_extracts_real_stencil_object_code();
        std::cout << "stage10 tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "stage10 test failure: " << error.what() << '\n';
        return 1;
    }
}
