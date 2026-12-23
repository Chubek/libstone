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

void test_semantic_analysis_accepts_ordered_comparisons() {
    auto ast = moonpie::parser::parse("local result = (2 < 3) and (\"ant\" <= \"bee\") and (5 >= 5)");
    moonpie::papermoon::SemanticAnalyzer analyzer;
    analyzer.analyze(*ast);
    require(analyzer.ok(), "semantic analysis should accept ordered numeric/string comparisons");
}

void test_constant_fold_handles_ordered_comparisons() {
    auto ast = moonpie::parser::parse("local result = (2 < 3) and (4 >= 4)");
    moonpie::papermoon::PassManager manager;
    manager.register_pass(std::make_unique<moonpie::papermoon::ConstantFoldPass>(), 0);
    manager.run_passes(ast.get());

    auto* local = static_cast<moonpie::LocalDeclarationNode*>(ast->children[0].get());
    auto* literal = dynamic_cast<moonpie::BooleanLiteralNode*>(local->initializer);
    require(literal != nullptr, "constant folding should reduce ordered comparisons to boolean literal");
    require(literal->value, "folded ordered comparison should evaluate to true");
}

void test_runtime_supports_ordered_comparisons() {
    auto ast = moonpie::parser::parse(
        "local less = 2 < 3\n"
        "local less_equal = \"a\" <= \"b\"\n"
        "local greater = 9 > 4\n"
        "local greater_equal = 5 >= 5\n");
    moonpie::runtime::LuaVM vm;
    vm.execute(*ast);
    require(vm.environment().get("less").as_boolean(), "runtime should evaluate <");
    require(vm.environment().get("less_equal").as_boolean(), "runtime should evaluate <=");
    require(vm.environment().get("greater").as_boolean(), "runtime should evaluate >");
    require(vm.environment().get("greater_equal").as_boolean(), "runtime should evaluate >=");
}

void test_native_codegen_replays_ordered_comparison_results() {
    auto ast = moonpie::parser::parse("local result = (2 < 3) and (5 >= 5)");
    moonpie::codegen::XbyakEngine engine;
    const auto image = engine.compile_image(*ast);
    require(image.machine_code.empty(), "ordered comparison results should stay in constant-value bootstrap mode");
    require(engine.execute_image(image).as_boolean(), "native execution should replay ordered comparison result");
}

void test_ayda_build_supports_ordered_comparison_programs() {
    const std::filesystem::path root = "/tmp/moonpie-stage16-project";
    std::filesystem::remove_all(root);

    moonpie::ayda::init_project(root, "stage16-app");
    {
        std::ofstream source(root / "src" / "main.lua");
        source << "local result = (2 < 3) and (5 >= 5)\n";
    }

    const auto result = moonpie::ayda::build_project(root);
    require(result.final_value.type == moonpie::runtime::LuaValue::Type::Boolean, "build should evaluate ordered comparison programs");
    require(result.final_value.as_boolean(), "build should preserve ordered comparison result");

    std::filesystem::remove_all(root);
}

} // namespace

int main() {
    try {
        test_semantic_analysis_accepts_ordered_comparisons();
        test_constant_fold_handles_ordered_comparisons();
        test_runtime_supports_ordered_comparisons();
        test_native_codegen_replays_ordered_comparison_results();
        test_ayda_build_supports_ordered_comparison_programs();
        std::cout << "stage16 tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "stage16 test failure: " << error.what() << '\n';
        return 1;
    }
}
