#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#include "moonpie/ayda/project.hpp"
#include "moonpie/codegen/xbyak_engine.hpp"
#include "moonpie/papermoon/pass_manager.hpp"
#include "moonpie/parser/pegtl_parser.hpp"
#include "moonpie/runtime/vm.hpp"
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

void test_constant_fold_handles_precedence_driven_numeric_expression() {
    auto ast = moonpie::parser::parse("local result = 2 + 3 * 4");
    moonpie::papermoon::PassManager manager;
    manager.register_pass(std::make_unique<moonpie::papermoon::ConstantFoldPass>(), 0);
    manager.run_passes(ast.get());

    auto* local = static_cast<moonpie::LocalDeclarationNode*>(ast->children.front().get());
    auto* literal = dynamic_cast<moonpie::NumberLiteralNode*>(local->initializer);
    require(literal != nullptr, "constant folding should replace expression with number literal");
    require(literal->value == 14.0, "constant folding should respect precedence");
}

void test_runtime_supports_subtract_and_multiply() {
    auto ast = moonpie::parser::parse("local result = 9 - 3 * 2");
    moonpie::runtime::LuaVM vm;
    vm.execute(*ast);
    require(vm.environment().get("result").as_number() == 3.0, "runtime should evaluate subtract/multiply expression");
}

void test_native_codegen_emits_deeper_expression_program() {
    auto ast = moonpie::parser::parse("local result = 10 - 3 * 2");
    moonpie::codegen::XbyakEngine engine;
    const auto image = engine.compile_image(*ast);
    require(!image.machine_code.empty(), "native codegen should emit code for multiply/subtract tree");
    require(image.machine_code.size() > 5, "native emission should be deeper than constant move/return bootstrap");
    require(engine.execute_image(image).as_number() == 4.0, "native execution should preserve subtract/multiply result");
}

void test_ayda_build_supports_richer_numeric_expression() {
    const std::filesystem::path root = "/tmp/moonpie-stage12-project";
    std::filesystem::remove_all(root);

    moonpie::ayda::init_project(root, "stage12-app");
    auto manifest = moonpie::ayda::make_default_manifest("stage12-app");
    manifest.stencils.push_back(std::string{MOONPIE_BUILD_ROOT} + "/stencils/CMakeFiles/stencils.dir/custom_ops.c.o");
    {
        std::ofstream manifest_file(root / "QaMR.yaml");
        manifest_file << moonpie::ayda::serialize_manifest(manifest);
    }
    {
        std::ofstream source(root / "src" / "main.lua");
        source << "local result = 2 + 3 * 4\n";
    }

    const auto result = moonpie::ayda::build_project(root);
    require(result.final_value.type == moonpie::runtime::LuaValue::Type::Number, "build should evaluate richer numeric expression");
    require(result.final_value.as_number() == 14.0, "build should preserve precedence-correct numeric result");

    const auto image = moonpie::codegen::NativeImage::deserialize(read_bytes(result.native_image_path));
    require(!image.embedded_stencils.empty(), "build should still embed resolved stencils");
    require(!image.machine_code.empty(), "build should emit native code for richer numeric expression");
    require(image.machine_code.size() > 5, "native image should carry deeper emitted code");
    require(image.constant_value.as_number() == 14.0, "native image should preserve richer numeric result");

    std::filesystem::remove_all(root);
}

} // namespace

int main() {
    try {
        test_constant_fold_handles_precedence_driven_numeric_expression();
        test_runtime_supports_subtract_and_multiply();
        test_native_codegen_emits_deeper_expression_program();
        test_ayda_build_supports_richer_numeric_expression();
        std::cout << "stage12 tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "stage12 test failure: " << error.what() << '\n';
        return 1;
    }
}
