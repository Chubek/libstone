#include <cstdlib>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#include "moonpie/interop/ffi.hpp"
#include "moonpie/interop/mil.hpp"
#include "moonpie/interop/scheme.hpp"

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void test_ffi_registry() {
    moonpie::interop::FFIRegistry registry;
    registry.attach_stencils({
        {{0x90}, "moonpie_stencil_fast_multiply"},
        {{0x90}, "moonpie_stencil_ffi_lookup"},
        {{0x90}, "moonpie_stencil_serialize_string"},
        {{0x90}, "moonpie_stencil_process_run"},
        {{0x90}, "moonpie_stencil_syscall_passthrough"}
    });
    moonpie::interop::register_default_functions(registry);
    require(registry.contains("identity"), "default ffi function should exist");
    require(registry.contains("add_numbers"), "numeric ffi function should exist");
    require(registry.contains("curl_get"), "http ffi function should exist");
    require(registry.contains("simdjson_parse"), "json ffi function should exist");

    const auto sum = registry.invoke("add_numbers", {
        moonpie::runtime::LuaValue::make_number(1.5),
        moonpie::runtime::LuaValue::make_number(2.5)
    });

    require(sum.as_number() == 4.0, "ffi add_numbers should sum arguments");

    const auto product = registry.invoke("mul_numbers", {
        moonpie::runtime::LuaValue::make_number(3.0),
        moonpie::runtime::LuaValue::make_number(4.0)
    });
    require(product.as_number() == 12.0, "ffi mul_numbers should multiply arguments");

    const auto fetched = registry.invoke("curl_get", {
        moonpie::runtime::LuaValue::make_string("https://moonpie.test")
    });
    require(fetched.as_string() == "GET:https://moonpie.test", "ffi curl_get should use stencil-backed lookup path");

    const auto parsed = registry.invoke("simdjson_parse", {
        moonpie::runtime::LuaValue::make_string("{\"ok\":true}")
    });
    require(parsed.as_string() == "{\"ok\":true}", "ffi simdjson_parse should preserve serialized payload");

    const auto processed = registry.invoke("process_run", {
        moonpie::runtime::LuaValue::make_string("cat"),
        moonpie::runtime::LuaValue::make_string("payload")
    });
    require(processed.as_string() == "payload", "ffi process_run should round-trip process payload");

    const auto syscall = registry.invoke("syscall_passthrough", {
        moonpie::runtime::LuaValue::make_number(1.0),
        moonpie::runtime::LuaValue::make_number(2.0),
        moonpie::runtime::LuaValue::make_number(3.0)
    });
    require(syscall.as_number() == 6.0, "ffi syscall_passthrough should aggregate numeric arguments");
}

void test_mil_parser_and_codegen() {
    const std::string source =
        "module math\n"
        "fn add(number: lhs, number: rhs) -> number\n"
        "fn label(string: value) -> string\n";

    moonpie::interop::MILParser parser;
    const auto module = parser.parse(source);

    require(module.name == "math", "mil parser should capture module name");
    require(module.functions.size() == 2, "mil parser should capture functions");
    require(module.functions.front().parameters.size() == 2, "mil parser should capture parameters");

    moonpie::interop::MILCodeGenerator generator;
    const auto header = generator.generate_header(module);
    require(header.find("namespace moonpie::generated::math") != std::string::npos, "mil codegen should emit namespace");
    require(header.find("number add(number lhs, number rhs);") != std::string::npos, "mil codegen should emit function signature");
}

void test_scheme_bootstrap() {
    moonpie::ProgramNode program;
    moonpie::interop::SchemeInterpreter scheme;
    scheme.eval("(display \"ok\")");
    require(scheme.last_program() == "(display \"ok\")", "scheme interpreter should store last program");

    moonpie::SourceSpan span {};
    span.end.column = 2;
    auto* literal = program.append_child<moonpie::NumberLiteralNode>(7.0, span);
    auto* transformed = scheme.transform_ast(literal, "tag:transformed");
    require(transformed == literal, "scheme transform should return original node");
    require(literal->span.end.column == 3, "scheme transform should apply bootstrap marker");
}

void test_igen_tool_output() {
    const std::string input_path = "/tmp/moonpie_stage5_test.mil";
    const std::string output_path = "/tmp/moonpie_stage5_test.hpp";
    {
        std::ofstream input(input_path);
        input << "module ffi\n";
        input << "fn ping(string: value) -> string\n";
    }

#ifndef MOONPIE_IGEN_PATH
#error "MOONPIE_IGEN_PATH must be defined for stage5 tests"
#endif
    const std::string command = std::string("\"") + MOONPIE_IGEN_PATH + "\" " + input_path + " " + output_path;
    const int exit_code = std::system(command.c_str());
    require(exit_code == 0, "moonpie-igen should succeed");

    std::ifstream output(output_path);
    require(output.good(), "moonpie-igen should write output file");
    const std::string generated((std::istreambuf_iterator<char>(output)), std::istreambuf_iterator<char>());
    require(generated.find("namespace moonpie::generated::ffi") != std::string::npos, "moonpie-igen output should include module namespace");

    std::remove(input_path.c_str());
    std::remove(output_path.c_str());
}

} // namespace

int main() {
    try {
        test_ffi_registry();
        test_mil_parser_and_codegen();
        test_scheme_bootstrap();
        test_igen_tool_output();
        std::cout << "stage5 tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "stage5 test failure: " << error.what() << '\n';
        return 1;
    }
}
