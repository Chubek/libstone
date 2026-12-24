#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include "moonpie/ayda/project.hpp"
#include "moonpie/codegen/xbyak_engine.hpp"
#include "moonpie/papermoon/pass_manager.hpp"
#include "moonpie/papermoon/semantic_analysis.hpp"
#include "moonpie/parser/pegtl_parser.hpp"
#include "moonpie/runtime/vm.hpp"

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void test_constant_fold_propagates_identifier_literals() {
    auto ast = moonpie::parser::parse(
        "local seed = 7\n"
        "local result = seed or 8\n");
    moonpie::papermoon::PassManager manager;
    manager.register_pass(std::make_unique<moonpie::papermoon::ConstantFoldPass>(), 0);
    manager.run_passes(ast.get());

    auto* local = static_cast<moonpie::LocalDeclarationNode*>(ast->children[1].get());
    auto* literal = dynamic_cast<moonpie::NumberLiteralNode*>(local->initializer);
    require(literal != nullptr, "constant folding should replace identifier-backed logical expressions");
    require(literal->value == 7.0, "constant propagation should preserve the identifier value");
}

void test_native_codegen_supports_identifier_backed_logical_results() {
    auto ast = moonpie::parser::parse(
        "local fallback = \"fallback\"\n"
        "local result = nil or fallback\n");
    moonpie::codegen::XbyakEngine engine;
    const auto image = engine.compile_image(*ast);
    require(image.machine_code.empty(), "identifier-backed logical replay should remain in constant mode");
    require(engine.execute_image(image).as_string() == "fallback", "native replay should resolve identifier-backed logical result");
}

void test_native_codegen_supports_identifier_backed_comparisons() {
    auto ast = moonpie::parser::parse(
        "local left = 4\n"
        "local right = 4\n"
        "local result = left == right\n");
    moonpie::codegen::XbyakEngine engine;
    const auto image = engine.compile_image(*ast);
    require(image.machine_code.empty(), "identifier-backed comparisons should stay in constant replay mode");
    require(engine.execute_image(image).as_boolean(), "native replay should resolve identifier-backed equality");
}

void test_ayda_build_supports_identifier_backed_constants() {
    const std::filesystem::path root = "/tmp/moonpie-stage18-project";
    std::filesystem::remove_all(root);

    moonpie::ayda::init_project(root, "stage18-app");
    {
        std::ofstream source(root / "src" / "main.lua");
        source << "local label = \"done\"\n";
        source << "local result = nil or label\n";
    }

    const auto result = moonpie::ayda::build_project(root);
    require(result.final_value.type == moonpie::runtime::LuaValue::Type::String, "build should preserve identifier-backed constant type");
    require(result.final_value.as_string() == "done", "build should preserve identifier-backed constant value");

    std::filesystem::remove_all(root);
}

} // namespace

int main() {
    try {
        test_constant_fold_propagates_identifier_literals();
        test_native_codegen_supports_identifier_backed_logical_results();
        test_native_codegen_supports_identifier_backed_comparisons();
        test_ayda_build_supports_identifier_backed_constants();
        std::cout << "stage18 tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "stage18 test failure: " << error.what() << '\n';
        return 1;
    }
}
