#include <dynamo/ldynamo.hpp>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {

namespace fs = std::filesystem;

dynamo::Source read(const fs::path &path) {
    std::ifstream input(path, std::ios::binary);
    if (!input)
        throw std::runtime_error("cannot open " + path.string());
    return {path.string(), {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()}};
}

void check(bool condition, const char *description) {
    if (!condition)
        throw std::runtime_error(description);
}

void reject(const dynamo::Project &input, const std::string &path, std::string_view message) {
    try {
        dynamo::build(input);
    } catch (const std::runtime_error &error) {
        const std::string_view diagnostic(error.what());
        check(diagnostic.substr(0, path.size() + 1) == path + ":", "missing diagnostic location");
        check(diagnostic.find(message) != std::string_view::npos, error.what());
        return;
    }
    throw std::runtime_error("expected rejection: " + std::string(message));
}

void run(const fs::path &example) {
    const auto facets = example / "facets";
    dynamo::Project input{
        "threeaddr", "linear", read(facets / "ir.threeaddr.lua"),
        {{"analysis", read(facets / "analysis.threeaddr.lua")},
         {"rewrite", read(facets / "rewrite.threeaddr.lua")},
         {"proof", {"proof.lua", R"lua(
            {!origin#proof:(threeaddr)}
            return { facet = "proof", name = "equality", ir = "threeaddr", form = "linear",
                     obligation = "equivalence", script = "contracts/proof.smt2",
                     on_timeout = "unknown" }
         )lua"}},
         {"synthesis", {"synthesis.lua", R"lua(
            return { facet = "synthesis", name = "bounded", ir = "threeaddr", form = "linear",
                     algorithm = "CEGIS", grammar = "contracts/grammar.json",
                     bounds = { max_instructions = 4 } }
         )lua"}}}};
    const auto model = dynamo::build(input);
    check(model.name() == "threeaddr" && model.kind() == "linear", "incorrect IR identity");
    check(model.operation_count() == 4, "incorrect operation count");
    check(model.operations().front().name == "const" &&
              model.operations().front().operands == std::vector<std::string>{"dst", "imm"} &&
              model.operations().front().result == "ThreeAddr.Value",
          "const operation did not retain operand order and term name");
    check(model.operations().back().name == "ret" && !model.operations().back().result,
          "ret operation did not retain nil result");
    check(model.control_ast().find("ThreeAddr.Reg") != std::string::npos, "missing control AST");
    check(model.facets().size() == 4, "incorrect facet count");
    const auto *analysis = model.find_facet("analysis", "analysis.threeaddr");
    check(analysis != nullptr, "missing analysis descriptor");
    bool transfer_declaration = false;
    for (const auto &field : analysis->payload) {
        if (field.name == "transfer")
            transfer_declaration = std::holds_alternative<dynamo::FunctionDeclaration>(field.value);
    }
    check(transfer_declaration, "missing opaque transfer declaration");
    check(model.find_facet("rewrite", "rewrite.threeaddr") != nullptr, "missing rewrite descriptor");
    const auto *proof = model.find_facet("proof", "equality");
    check(proof && proof->serialized_ast.find("origin") != std::string::npos,
          "missing named proof descriptor or parsed directive");
    check(model.find_facet("synthesis", "bounded") != nullptr, "missing synthesis descriptor");
    check(model.find_facet("analysis", "equality") == nullptr, "facet dispatch mixed category names");
    check(dynamo::emit_c11(model).find("ThreeAddr.Value") != std::string::npos, "missing C11 term name");

    auto invalid = input;
    invalid.control = {"duplicate.lua", R"lua(
        return { name = "threeaddr", kind = "linear", operations = {
            { name = "const", operands = {} }, { name = "const", operands = {} },
        }}
    )lua"};
    reject(invalid, invalid.control.path, "duplicate operation 'const'");
    invalid.control = {"computed.lua", R"lua(
        return { name = "threeaddr", kind = "linear", operations = {
            { name = compute_name(), operands = {} },
        }}
    )lua"};
    reject(invalid, invalid.control.path, "invalid type for 'name'");
    invalid = input;
    invalid.facets.push_back(input.facets[0]);
    reject(invalid, input.facets[0].source.path, "duplicate analysis facet name");
    invalid = input;
    invalid.facets[2].source.text = R"lua(
        return { facet = "proof", ir = "threeaddr", form = "linear",
                 obligation = "equivalence", script = "contracts/proof.smt2",
                 on_timeout = "proved" }
    )lua";
    reject(invalid, invalid.facets[2].source.path, "proof timeout must be classified as 'unknown'");
    invalid = input;
    invalid.facets[1].source.text = R"lua(
        return { facet = "rewrite", ir = "threeaddr", form = "linear", rules = {
            { name = "r", pattern = { x = 1, [("x")] = 2 }, replace = nil, precondition = "true" }
        }}
    )lua";
    reject(invalid, invalid.facets[1].source.path, "duplicate field 'x'");
}

} // namespace

int main(int argc, char **argv) {
    try {
        check(argc == 2, "expected path to 01-linear-3ac");
        run(argv[1]);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
