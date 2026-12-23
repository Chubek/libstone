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

void test_semantic_analysis_accepts_boolean_binary_operators() {
    auto ast = moonpie::parser::parse("local result = (2 + 2 == 4) and (not false) or false");
    moonpie::papermoon::SemanticAnalyzer analyzer;
    analyzer.analyze(*ast);
    require(analyzer.ok(), "semantic analysis should accept boolean binary operators");
}

void test_constant_fold_handles_comparisons_and_logic() {
    auto ast = moonpie::parser::parse("local result = (2 + 2 == 4) and (\"x\" ~= \"y\")");
    moonpie::papermoon::PassManager manager;
    manager.register_pass(std::make_unique<moonpie::papermoon::ConstantFoldPass>(), 0);
    manager.run_passes(ast.get());

    auto* local = static_cast<moonpie::LocalDeclarationNode*>(ast->children[0].get());
    auto* literal = dynamic_cast<moonpie::BooleanLiteralNode*>(local->initializer);
    require(literal != nullptr, "constant folding should reduce logical/comparison expression to boolean literal");
    require(literal->value, "folded boolean expression should evaluate to true");
}

void test_runtime_supports_equality_inequality_and_logic() {
    auto ast = moonpie::parser::parse(
        "local eq = 3 == 3\n"
        "local ne = nil ~= false\n"
        "local combined = eq and ne or false\n");
    moonpie::runtime::LuaVM vm;
    vm.execute(*ast);
    require(vm.environment().get("eq").as_boolean(), "runtime should evaluate equality");
    require(vm.environment().get("ne").as_boolean(), "runtime should evaluate inequality");
    require(vm.environment().get("combined").as_boolean(), "runtime should evaluate logical and/or");
}

void test_native_codegen_replays_boolean_binary_results() {
    auto ast = moonpie::parser::parse("local result = (2 * 3 == 6) and (not false)");
    moonpie::codegen::XbyakEngine engine;
    const auto image = engine.compile_image(*ast);
    require(image.machine_code.empty(), "boolean binary results should stay in constant-value bootstrap mode");
    require(engine.execute_image(image).as_boolean(), "native execution should replay boolean binary result");
}

void test_ayda_build_supports_boolean_binary_programs() {
    const std::filesystem::path root = "/tmp/moonpie-stage15-project";
    std::filesystem::remove_all(root);

    moonpie::ayda::init_project(root, "stage15-app");
    {
        std::ofstream source(root / "src" / "main.lua");
        source << "local result = (2 + 2 == 4) and (not false)\n";
    }

    const auto result = moonpie::ayda::build_project(root);
    require(result.final_value.type == moonpie::runtime::LuaValue::Type::Boolean, "build should evaluate boolean binary programs");
    require(result.final_value.as_boolean(), "build should preserve boolean binary result");

    std::filesystem::remove_all(root);
}

} // namespace

int main() {
    try {
        test_semantic_analysis_accepts_boolean_binary_operators();
        test_constant_fold_handles_comparisons_and_logic();
        test_runtime_supports_equality_inequality_and_logic();
        test_native_codegen_replays_boolean_binary_results();
        test_ayda_build_supports_boolean_binary_programs();
        std::cout << "stage15 tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "stage15 test failure: " << error.what() << '\n';
        return 1;
    }
}
