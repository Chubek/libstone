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

void test_semantic_analysis_accepts_logical_not_boolean_and_nil() {
    auto ast = moonpie::parser::parse("local result = not nil\nlocal other = not true");
    moonpie::papermoon::SemanticAnalyzer analyzer;
    analyzer.analyze(*ast);
    require(analyzer.ok(), "semantic analysis should accept logical not over nil/boolean values");
}

void test_constant_fold_handles_logical_not_literals() {
    auto ast = moonpie::parser::parse("local a = not nil\nlocal b = not false");
    moonpie::papermoon::PassManager manager;
    manager.register_pass(std::make_unique<moonpie::papermoon::ConstantFoldPass>(), 0);
    manager.run_passes(ast.get());

    auto* first = static_cast<moonpie::LocalDeclarationNode*>(ast->children[0].get());
    auto* second = static_cast<moonpie::LocalDeclarationNode*>(ast->children[1].get());
    auto* first_bool = dynamic_cast<moonpie::BooleanLiteralNode*>(first->initializer);
    auto* second_bool = dynamic_cast<moonpie::BooleanLiteralNode*>(second->initializer);
    require(first_bool != nullptr && first_bool->value, "not nil should fold to true");
    require(second_bool != nullptr && second_bool->value, "not false should fold to true");
}

void test_runtime_supports_nil_boolean_and_not() {
    auto ast = moonpie::parser::parse("local absent = nil\nlocal visible = not absent\nlocal hidden = not true");
    moonpie::runtime::LuaVM vm;
    vm.execute(*ast);
    require(vm.environment().get("absent").is_nil(), "runtime should preserve nil literal");
    require(vm.environment().get("visible").as_boolean(), "not nil should be true");
    require(!vm.environment().get("hidden").as_boolean(), "not true should be false");
}

void test_native_codegen_serializes_boolean_constant_results() {
    auto ast = moonpie::parser::parse("local result = not nil");
    moonpie::codegen::XbyakEngine engine;
    const auto image = engine.compile_image(*ast);
    require(image.machine_code.empty(), "boolean constant results should stay in constant-value bootstrap mode");
    require(engine.execute_image(image).as_boolean(), "native execution should replay boolean constant values");
}

void test_ayda_build_supports_boolean_result_programs() {
    const std::filesystem::path root = "/tmp/moonpie-stage14-project";
    std::filesystem::remove_all(root);

    moonpie::ayda::init_project(root, "stage14-app");
    {
        std::ofstream source(root / "src" / "main.lua");
        source << "local result = not nil\n";
    }

    const auto result = moonpie::ayda::build_project(root);
    require(result.final_value.type == moonpie::runtime::LuaValue::Type::Boolean, "build should evaluate boolean programs");
    require(result.final_value.as_boolean(), "build should preserve logical-not result");

    std::filesystem::remove_all(root);
}

} // namespace

int main() {
    try {
        test_semantic_analysis_accepts_logical_not_boolean_and_nil();
        test_constant_fold_handles_logical_not_literals();
        test_runtime_supports_nil_boolean_and_not();
        test_native_codegen_serializes_boolean_constant_results();
        test_ayda_build_supports_boolean_result_programs();
        std::cout << "stage14 tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "stage14 test failure: " << error.what() << '\n';
        return 1;
    }
}
