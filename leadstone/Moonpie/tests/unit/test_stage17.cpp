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

void test_semantic_analysis_tracks_lua_style_logical_results() {
    auto ast = moonpie::parser::parse("local lhs = nil or \"fallback\"\nlocal rhs = true and 9");
    moonpie::papermoon::SemanticAnalyzer analyzer;
    analyzer.analyze(*ast);
    require(analyzer.ok(), "semantic analysis should accept Lua-style logical result propagation");
}

void test_constant_fold_preserves_logical_operand_values() {
    auto ast = moonpie::parser::parse("local result = nil or \"fallback\"");
    moonpie::papermoon::PassManager manager;
    manager.register_pass(std::make_unique<moonpie::papermoon::ConstantFoldPass>(), 0);
    manager.run_passes(ast.get());

    auto* local = static_cast<moonpie::LocalDeclarationNode*>(ast->children[0].get());
    auto* literal = dynamic_cast<moonpie::StringLiteralNode*>(local->initializer);
    require(literal != nullptr, "constant folding should keep the selected operand value");
    require(literal->value == "fallback", "folded logical expression should preserve string operand");
}

void test_runtime_uses_lua_style_and_or_results() {
    auto ast = moonpie::parser::parse(
        "local fallback = nil or \"fallback\"\n"
        "local chosen = true and \"value\"\n"
        "local sticky = 7 or 8\n"
        "local stopped = false and 99\n");
    moonpie::runtime::LuaVM vm;
    vm.execute(*ast);
    require(vm.environment().get("fallback").as_string() == "fallback", "runtime should return right operand for nil or value");
    require(vm.environment().get("chosen").as_string() == "value", "runtime should return right operand for true and value");
    require(vm.environment().get("sticky").as_number() == 7.0, "runtime should preserve truthy left operand for or");
    require(!vm.environment().get("stopped").as_boolean(), "runtime should preserve false left operand for and");
}

void test_native_codegen_replays_lua_style_logical_results() {
    auto ast = moonpie::parser::parse("local result = nil or \"fallback\"");
    moonpie::codegen::XbyakEngine engine;
    const auto image = engine.compile_image(*ast);
    require(image.machine_code.empty(), "logical result propagation should remain in constant replay mode");
    require(engine.execute_image(image).as_string() == "fallback", "native execution should replay propagated operand values");
}

void test_ayda_build_supports_lua_style_logical_results() {
    const std::filesystem::path root = "/tmp/moonpie-stage17-project";
    std::filesystem::remove_all(root);

    moonpie::ayda::init_project(root, "stage17-app");
    {
        std::ofstream source(root / "src" / "main.lua");
        source << "local result = nil or \"fallback\"\n";
    }

    const auto result = moonpie::ayda::build_project(root);
    require(result.final_value.type == moonpie::runtime::LuaValue::Type::String, "build should preserve propagated operand types");
    require(result.final_value.as_string() == "fallback", "build should preserve propagated operand value");

    std::filesystem::remove_all(root);
}

} // namespace

int main() {
    try {
        test_semantic_analysis_tracks_lua_style_logical_results();
        test_constant_fold_preserves_logical_operand_values();
        test_runtime_uses_lua_style_and_or_results();
        test_native_codegen_replays_lua_style_logical_results();
        test_ayda_build_supports_lua_style_logical_results();
        std::cout << "stage17 tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "stage17 test failure: " << error.what() << '\n';
        return 1;
    }
}
