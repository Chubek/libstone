// Synthesis adapter test: bounded SMTLIB2 search over the superopt grammar.
//
// Two cases exercise the truth conditions directly through the public
// `dynamo::run_facet` surface:
//   1. a grammar that can express `x + 1` must report a candidate with
//      verification "proved" (and never adopt it);
//   2. a grammar that cannot express the source must report "unknown" with no
//      candidate, never a proof.
#include <dynamo/facet.hpp>
#include <dynamo/ldynamo.hpp>

#include <iostream>
#include <stdexcept>
#include <string>
#include <variant>

namespace {

void check(bool condition, const char *message)
{
    if (!condition)
        throw std::runtime_error(message);
}

const char *kControl = R"lua(
return { name = "superopt", kind = "linear", operations = {
    { name = "add",  operands = { "dst", "a", "b" } },
    { name = "sub",  operands = { "dst", "a", "b" } },
    { name = "and",  operands = { "dst", "a", "b" } },
    { name = "or",   operands = { "dst", "a", "b" } },
    { name = "xor",  operands = { "dst", "a", "b" } },
    { name = "addi", operands = { "dst", "a", "imm" } },
    { name = "slli", operands = { "dst", "a", "imm" } },
    { name = "srli", operands = { "dst", "a", "imm" } },
}}
)lua";

const char *kFacet = R"lua(
return { facet = "synthesis", name = "bounded", ir = "superopt", form = "linear",
         algorithm = "CEGIS", grammar = "contracts/grammar.json",
         bounds = { max_instructions = 4, max_virtual_registers = 5,
                    max_expression_depth = 3 } }
)lua";

dynamo::Model build_model()
{
    dynamo::Project project{"superopt", "linear",
                            {"ir.superopt.lua", kControl},
                            {{"synthesis", {"synthesis.superopt.lua", kFacet}}}};
    return dynamo::build(project);
}

dynamo::SynthesisResult run(const std::string &contract_json)
{
    const auto model = build_model();
    const auto *facet = model.find_facet("synthesis", "bounded");
    check(facet != nullptr, "missing synthesis facet descriptor");
    const auto result = dynamo::run_facet({model, *facet, contract_json});
    const auto *synthesis = std::get_if<dynamo::SynthesisResult>(&result);
    check(synthesis != nullptr, "synthesis facet returned the wrong result kind");
    return *synthesis;
}

const char *kReachable = R"json({
  "ir": "superopt",
  "provenance": "authored",
  "instructions": ["ADD", "SUB", "ADDI", "AND", "OR", "XOR", "SLLI", "SRLI"],
  "semantics": {
    "ADD": { "op": "add", "kind": "reg_reg" },
    "SUB": { "op": "sub", "kind": "reg_reg" },
    "ADDI": { "op": "add", "kind": "reg_imm" },
    "AND": { "op": "and", "kind": "reg_reg" },
    "OR": { "op": "or", "kind": "reg_reg" },
    "XOR": { "op": "xor", "kind": "reg_reg" },
    "SLLI": { "op": "shl", "kind": "reg_imm" },
    "SRLI": { "op": "lshr", "kind": "reg_imm" }
  },
  "bounds": { "max_instructions": 4, "max_virtual_registers": 5, "max_expression_depth": 3 },
  "immediates": [1, 2, 4, 8, 16, 32, 63],
  "equivalence": { "bit_width": 64, "inputs": ["x"], "source": "(bvadd x (_ bv1 64))" }
})json";

const char *kUnreachable = R"json({
  "ir": "superopt",
  "provenance": "authored",
  "instructions": ["XOR"],
  "semantics": { "XOR": { "op": "xor", "kind": "reg_reg" } },
  "bounds": { "max_instructions": 2, "max_virtual_registers": 3, "max_expression_depth": 2 },
  "immediates": [1],
  "equivalence": { "bit_width": 64, "inputs": ["x"], "source": "(bvadd x (_ bv1 64))" }
})json";

} // namespace

int main()
{
    try {
        const auto proved = run(kReachable);
        check(proved.verification == "proved", "reachable grammar did not prove a candidate");
        check(proved.candidate_json.find("ADDI(x, 1)") != std::string::npos,
              "proved candidate is not ADDI(x, 1)");
        check(proved.candidate_json.find("bvadd") != std::string::npos,
              "proved candidate expression is missing bvadd");
        check(proved.engine.find("SMTLIB2") != std::string::npos,
              "proved result did not name the SMTLIB2 engine");

        const auto unknown = run(kUnreachable);
        check(unknown.verification == "unknown",
              "an unverified search must be reported as unknown, never proved");
        check(unknown.candidate_json == "null", "an unverified search must not adopt a candidate");

        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
