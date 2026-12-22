#include "MLVM/backend/mull/pipeline.hpp"
#include "MLVM/dialect/registry.hpp"
#include "MLVM/ilkern/detail.hpp"
#include "MLVM/syntax/module.hpp"

#include <fstream>
#include <iostream>

namespace {

namespace backend = mlvm::backend::mull;
using backend::Stage;
using namespace mlvm::ilkern::detail;

void check(bool condition, std::string_view message)
{
    if (!condition)
        throw std::runtime_error(std::string(message));
}

void rejects(auto action, std::string_view diagnostic)
{
    try {
        action();
    } catch (const std::exception& error) {
        check(std::string_view(error.what()).find(diagnostic) != std::string_view::npos, error.what());
        return;
    }
    throw std::runtime_error("missing diagnostic: " + std::string(diagnostic));
}

std::string test_pipeline(const backend::Options& native)
{
    constexpr auto source = "return true and (+6 * 7);";
    auto options = native;
    options.optimize = false;
    const auto unoptimized = backend::compile(source, Stage::graph, options);
    check(unoptimized.find("binary \"and\"") != std::string::npos, "raw graph is missing and");
    check(unoptimized.find("unary \"+\"") != std::string::npos, "raw graph is missing unary plus");
    const auto optimized = backend::compile(source, Stage::graph);
    check(optimized.find("binary \"and\"") == std::string::npos, "graph rewrite did not remove and");
    check(optimized.find("unary \"+\"") == std::string::npos, "graph rewrite did not remove unary plus");

    const auto mu3ac = backend::compile(source, Stage::mu3ac);
    check(mu3ac.starts_with("(mu3ac 1"), "missing Firestone Mu3AC artifact");
    check(mu3ac.find("(branch-false ") == std::string::npos, "Mu3AC did not use the rewritten graph");
    check(backend::compile(source, Stage::mu3ac, options).find("(branch-false ") != std::string::npos,
          "unoptimized Mu3AC should preserve the branch");

    const auto assembly = backend::compile(source, Stage::assembly, native);
    check(assembly.find(".globl mu3ac_entry") != std::string::npos, "missing native entry");
    check(assembly.find("mulsd %xmm1, %xmm0") != std::string::npos, "missing catalog-selected mulsd");
    check(assembly.find("call mu3ac_unary@PLT") == std::string::npos, "assembly should use the rewritten graph");
    check(backend::compile(source, Stage::assembly, options).find("call mu3ac_unary@PLT") != std::string::npos,
          "unoptimized assembly should preserve unary plus");

    options = native;
    options.rewrite_rules = "";
    check(backend::compile(source, Stage::graph, options) == unoptimized, "empty custom bank used defaults");
    options.rewrite_rules = R"((rewrite remove-unary-plus
       (unary "+" (names) ?site (number ?value (names) ?origin))
       (number ?value (names) ?origin)))";
    const auto custom = backend::compile(source, Stage::graph, options);
    check(custom.find("binary \"and\"") != std::string::npos &&
          custom.find("unary \"+\"") == std::string::npos, "custom bank did not replace defaults");
    rejects([&] { backend::compile("return true or fn() { break; };", Stage::graph, native); },
            "fixture.mull:1:23: break outside loop");
    rejects([&] { backend::compile("Args <- [];", Stage::graph); }, "cannot assign immutable binding");
    check(backend::compile("return Missing();", Stage::mu3ac).find("(call ") != std::string::npos,
          "compilation tried to execute a call");
    options.target = "arm64";
    rejects([&] { backend::compile(source, Stage::assembly, options); }, "supported target: linux-amd64");
    return assembly;
}

Value constant(const char* name, Value value)
{
    auto instruction = object();
    put(instruction.get(), "op", string("const"));
    put(instruction.get(), "result", string(name));
    put(instruction.get(), "type", string("f64"));
    put(instruction.get(), "value", std::move(value));
    return instruction;
}

std::string test_scalar(const backend::Options& native)
{
    auto first = constant("%left", integer(6));
    auto* first_record = first.get();
    auto multiply = object();
    put(multiply.get(), "op", string("fmul"));
    put(multiply.get(), "result", string("%result"));
    put(multiply.get(), "type", string("f64"));
    auto operands = array();
    auto* operand_records = operands.get();
    push(operands.get(), string("%left"));
    push(operands.get(), string("%right"));
    put(multiply.get(), "operands", std::move(operands));
    auto instructions = array();
    push(instructions.get(), std::move(first));
    push(instructions.get(), constant("%right", owned(mlvm_k_number(7.0))));
    push(instructions.get(), std::move(multiply));
    auto ret = object();
    put(ret.get(), "op", string("ret"));
    put(ret.get(), "value", string("%result"));
    auto block = object();
    put(block.get(), "instructions", std::move(instructions));
    put(block.get(), "terminator", std::move(ret));
    auto blocks = array();
    push(blocks.get(), std::move(block));
    auto function = object();
    put(function.get(), "blocks", std::move(blocks));
    auto functions = array();
    push(functions.get(), std::move(function));
    auto module = object();
    put(module.get(), "functions", std::move(functions));

    const auto source = backend::lower_typed_scalar_to_mull(module.get());
    check(source.find("%result") == std::string::npos, "IR names should be remapped");
    check(backend::compile(source, Stage::graph).find("binary \"*\"") != std::string::npos,
          "typed IR did not lower to a scalar MuLL graph");
    const auto assembly = backend::compile(source, Stage::assembly, native);
    check(assembly.find("mulsd %xmm1, %xmm0") != std::string::npos, "typed IR did not select mulsd");

    put(first_record, "type", string("i64"));
    rejects([&] { backend::lower_typed_scalar_to_mull(module.get()); }, "const requires a finite f64 or bool");
    put(first_record, "type", string("f64"));
    auto* old = operand_records->as.array.items[0];
    auto missing = string("%undefined");
    operand_records->as.array.items[0] = missing.release();
    mlvm_k_free(old);
    rejects([&] { backend::lower_typed_scalar_to_mull(module.get()); }, "defined SSA operand: %undefined");
    return assembly;
}

std::string test_generic_scalar(const backend::Options& native)
{
    mlvm::dialect::Registry registry;
    backend::register_scalar_dialects(registry);
    auto parse = [&](std::string_view source) {
        return mlvm::syntax::parse(source, *registry.native_handle());
    };
    auto lower = [&](std::string_view source) {
        return backend::lower_typed_scalar_to_mull(parse(source));
    };
    auto module = parse(R"(module {
        %a = arith.constant() [-6.0e+0];
        %b = arith.constant() [-7] : () -> (f64);
        %p = arith.fmul(%a, %b);
        %zero = arith.constant() [-0.0];
        %sum = arith.fadd(%p, %zero);
        func.return(%sum);
    })");
    const auto source = backend::lower_typed_scalar_to_mull(module);
    check(source.find("val _mlvm3 <- -0;") != std::string::npos, "lost signed zero");
    const auto assembly = backend::compile(source, Stage::assembly, native);
    check(assembly.find("mulsd %xmm1, %xmm0") != std::string::npos &&
          assembly.find("addsd %xmm1, %xmm0") != std::string::npos, "flat SSA did not select arithmetic");
    const auto boolean_source = lower(R"(module {
        %a = arith.constant_bool() [true];
        %b = arith.not(%a);
        func.return_bool(%b);
    })");
    check(backend::compile(boolean_source, Stage::mu3ac).find("\"not\"") != std::string::npos,
          "flat SSA Boolean did not lower to Mu3AC");

    rejects([&] { backend::register_scalar_dialects(registry); }, "unregistered arith and func");
    rejects([&] { lower("module {%a = arith.constant() [true]; func.return(%a);}"); },
            "finite f64 or bool literal");
    rejects([&] { lower("module {%a = arith.constant() [1e999]; func.return(%a);}"); },
            "finite f64 or bool literal");
    rejects([&] { lower("module {%a = arith.constant(); func.return(%a);}"); }, "exactly one literal");
    rejects([&] { lower("module {%a = arith.constant() [1,2]; func.return(%a);}"); }, "exactly one literal");
    rejects([&] { lower("module {%a = arith.constant() [1]; %b = arith.fadd(%a,%a) [3]; func.return(%b);}"); },
            "arithmetic does not take literals");
    rejects([&] { lower("module {%a = arith.constant() [1]; func.return(%a) [true];}"); },
            "incorrect scalar return signature");
    rejects([&] { lower("module {%a = arith.constant_bool() [false]; func.return(%a);}"); },
            "operand signature mismatch");
    rejects([&] { lower("module {%a = arith.constant() [1]; func.return(%a); func.return(%a);}"); },
            "return must be the final operation");
    rejects([&] { lower("module {}"); }, "requires a final func.return");
    module.operations[2].operand_types[0] = "bool";
    try {
        backend::lower_typed_scalar_to_mull(module);
    } catch (const mlvm::syntax::ParseError& error) {
        check(error.offset() == module.operations[2].offset, "wrong generic scalar diagnostic offset");
        check(std::string_view(error.what()).find("operand type mismatch") != std::string_view::npos,
              error.what());
        return assembly;
    }
    throw std::runtime_error("generic scalar lowering accepted a forged operand type");
}

} // namespace

int main(int argc, char** argv)
{
    try {
        check(argc == 2 || argc == 5, "usage: mull_pipeline_test LIBDSL_ROOT [MULL_ASM TYPED_ASM GENERIC_ASM]");
        const std::filesystem::path libdsl = argv[1];
        backend::Options native;
        native.source_name = "fixture.mull";
        native.isa_directory = libdsl / "instr";
        native.selection_rules = libdsl / "rwbank/mull-native.sexpr";
        native.print_result = true;
        const auto mull_assembly = test_pipeline(native);
        const auto scalar_assembly = test_scalar(native);
        const auto generic_assembly = test_generic_scalar(native);
        if (argc == 5) {
            std::ofstream mull_output(argv[2]), scalar_output(argv[3]), generic_output(argv[4]);
            check(bool(mull_output << mull_assembly) && bool(scalar_output << scalar_assembly) &&
                  bool(generic_output << generic_assembly),
                  "cannot write test assembly");
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
