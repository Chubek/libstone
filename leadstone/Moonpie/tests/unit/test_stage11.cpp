#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#include "moonpie/ayda/project.hpp"
#include "moonpie/codegen/xbyak_engine.hpp"
#include "moonpie/parser/pegtl_parser.hpp"
#include "moonpie/stencils/loader.hpp"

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

void test_native_codegen_handles_constant_addition_with_stencils() {
    auto ast = moonpie::parser::parse("local result = 20 + 22");
    moonpie::codegen::XbyakEngine engine;
    std::vector<moonpie::stencils::StencilCode> stencils {
        {{0x90, 0xc3}, "moonpie_stencil_fast_add"}
    };

    const auto image = engine.compile_image(*ast, stencils);
    require(!image.machine_code.empty(), "native codegen should emit code for constant addition");
    require(!image.embedded_stencils.empty(), "native image should retain embedded stencils");
    require(image.used_stencil_symbols.size() == 1, "native image should record used stencils");
    require(image.used_stencil_symbols.front() == "moonpie_stencil_fast_add", "native image should record fast add usage");
    require(engine.execute_image(image).as_number() == 42.0, "native execution should preserve constant addition");
}

void test_ayda_build_supports_addition_expression() {
    const std::filesystem::path root = "/tmp/moonpie-stage11-project";
    std::filesystem::remove_all(root);

    moonpie::ayda::init_project(root, "stage11-app");
    auto manifest = moonpie::ayda::make_default_manifest("stage11-app");
    manifest.stencils.push_back(std::string{MOONPIE_BUILD_ROOT} + "/stencils/CMakeFiles/stencils.dir/custom_ops.c.o");
    {
        std::ofstream manifest_file(root / "QaMR.yaml");
        manifest_file << moonpie::ayda::serialize_manifest(manifest);
    }
    {
        std::ofstream source(root / "src" / "main.lua");
        source << "local result = 20 + 22\n";
    }

    const auto result = moonpie::ayda::build_project(root);
    require(result.final_value.type == moonpie::runtime::LuaValue::Type::Number, "build should evaluate addition");
    require(result.final_value.as_number() == 42.0, "build should preserve addition result");

    const auto image = moonpie::codegen::NativeImage::deserialize(read_bytes(result.native_image_path));
    require(!image.embedded_stencils.empty(), "build should embed real stencil bytes");
    require(image.used_stencil_symbols.empty(), "constant folding should remove stencil use from the final native image");
    require(image.constant_value.as_number() == 42.0, "native image should preserve addition result");

    std::filesystem::remove_all(root);
}

} // namespace

int main() {
    try {
        test_native_codegen_handles_constant_addition_with_stencils();
        test_ayda_build_supports_addition_expression();
        std::cout << "stage11 tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "stage11 test failure: " << error.what() << '\n';
        return 1;
    }
}
