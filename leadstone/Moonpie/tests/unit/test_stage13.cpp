#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#include "moonpie/ayda/project.hpp"
#include "moonpie/codegen/xbyak_engine.hpp"
#include "moonpie/papermoon/pass_manager.hpp"
#include "moonpie/papermoon/semantic_analysis.hpp"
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

void test_semantic_analysis_rejects_invalid_grouped_string_math() {
    auto ast = moonpie::parser::parse("local result = (\"hi\" + \"there\") * 2");
    moonpie::papermoon::SemanticAnalyzer analyzer;
    analyzer.analyze(*ast);
    require(!analyzer.ok(), "semantic analysis should reject string multiply");
}

void test_constant_fold_handles_grouped_unary_expression() {
    auto ast = moonpie::parser::parse("local result = -(2 + 3) * 4");
    moonpie::papermoon::PassManager manager;
    manager.register_pass(std::make_unique<moonpie::papermoon::ConstantFoldPass>(), 0);
    manager.run_passes(ast.get());

    auto* local = static_cast<moonpie::LocalDeclarationNode*>(ast->children.front().get());
    auto* literal = dynamic_cast<moonpie::NumberLiteralNode*>(local->initializer);
    require(literal != nullptr, "constant folding should collapse grouped unary expression");
    require(literal->value == -20.0, "constant folding should preserve grouped unary semantics");
}

void test_runtime_supports_grouped_and_unary_expressions() {
    auto ast = moonpie::parser::parse("local result = -(2 + 3) * 4");
    moonpie::runtime::LuaVM vm;
    vm.execute(*ast);
    require(vm.environment().get("result").as_number() == -20.0, "runtime should evaluate grouped unary numeric expression");
}

void test_native_codegen_supports_negative_grouped_numeric_expression() {
    auto ast = moonpie::parser::parse("local result = -(2 + 3) * 4");
    moonpie::codegen::XbyakEngine engine;
    const auto image = engine.compile_image(*ast);
    require(!image.machine_code.empty(), "native codegen should emit code for unary/grouped tree");
    require(engine.execute_image(image).as_number() == -20.0, "native execution should preserve unary/grouped result");
}

void test_ayda_build_supports_grouped_unary_expression() {
    const std::filesystem::path root = "/tmp/moonpie-stage13-project";
    std::filesystem::remove_all(root);

    moonpie::ayda::init_project(root, "stage13-app");
    auto manifest = moonpie::ayda::make_default_manifest("stage13-app");
    manifest.stencils.push_back(std::string{MOONPIE_BUILD_ROOT} + "/stencils/CMakeFiles/stencils.dir/custom_ops.c.o");
    {
        std::ofstream manifest_file(root / "QaMR.yaml");
        manifest_file << moonpie::ayda::serialize_manifest(manifest);
    }
    {
        std::ofstream source(root / "src" / "main.lua");
        source << "local result = -(2 + 3) * 4\n";
    }

    const auto result = moonpie::ayda::build_project(root);
    require(result.final_value.type == moonpie::runtime::LuaValue::Type::Number, "build should evaluate grouped unary expression");
    require(result.final_value.as_number() == -20.0, "build should preserve grouped unary result");

    const auto image = moonpie::codegen::NativeImage::deserialize(read_bytes(result.native_image_path));
    require(!image.embedded_stencils.empty(), "build should still embed resolved stencils");
    require(!image.machine_code.empty(), "build should emit native code for grouped unary expression");
    require(image.constant_value.as_number() == -20.0, "native image should preserve grouped unary result");

    std::filesystem::remove_all(root);
}

} // namespace

int main() {
    try {
        test_semantic_analysis_rejects_invalid_grouped_string_math();
        test_constant_fold_handles_grouped_unary_expression();
        test_runtime_supports_grouped_and_unary_expressions();
        test_native_codegen_supports_negative_grouped_numeric_expression();
        test_ayda_build_supports_grouped_unary_expression();
        std::cout << "stage13 tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "stage13 test failure: " << error.what() << '\n';
        return 1;
    }
}
