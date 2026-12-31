#include "MLVM/ir/compiler.h"
#include "MLVM/optimization/superoptimizer.h"

#include "MLVM/ir/compiler_detail.hpp"

#include <cstdlib>
#include <iostream>

namespace {

using namespace mlvm::ilkern::detail;

void check(bool condition, const char *description)
{
    if (!condition) {
        std::cerr << description << '\n';
        std::exit(EXIT_FAILURE);
    }
}

bool equals_integer(const mlvm_k_value *value, long long expected)
{
    return value && value->kind == MLVM_K_INTEGER && value->as.integer == expected;
}

Value binary(std::string_view op, Value lhs, Value rhs)
{
    auto node = object(), operands = array();
    push(operands.get(), std::move(lhs));
    push(operands.get(), std::move(rhs));
    put(node.get(), "op", string(op));
    put(node.get(), "operands", std::move(operands));
    return node;
}

void test_proof()
{
    const auto product = binary("mul", string("x"), integer(8));
    const auto shift = binary("shl", string("x"), integer(3));
    const auto proof = owned(mlvm_superopt_prove(8, product.get(), shift.get()));
    check(text(get(proof.get(), "status")) == "proved" &&
          equals_integer(get(proof.get(), "assignments_checked"), 256), "expected exhaustive proof");

    const auto rare = binary("shr", string("x"), integer(11));
    const auto zero = integer(0);
    const auto refuted = owned(mlvm_superopt_prove(12, rare.get(), zero.get()));
    check(text(get(refuted.get(), "status")) == "disproved" &&
          equals_integer(get(get(refuted.get(), "counterexample"), "x"), 2048) &&
          equals_integer(get(refuted.get(), "left_value"), 1) &&
          equals_integer(get(refuted.get(), "right_value"), 0), "expected late counterexample");

    const auto wrap = binary("mul", integer(-1), integer(-1));
    const auto one = integer(1);
    const auto wide = owned(mlvm_superopt_prove(32, wrap.get(), one.get()));
    check(text(get(wide.get(), "status")) == "proved", "32-bit multiplication did not wrap");
    const auto overshift = binary("shl", integer(-1), integer(-1));
    const auto shifted = owned(mlvm_superopt_prove(8, overshift.get(), zero.get()));
    check(text(get(shifted.get(), "status")) == "proved", "out-of-range shift did not produce zero");

    const auto y = string("y");
    const auto x = string("x");
    const auto distinct = owned(mlvm_superopt_prove(6, x.get(), y.get()));
    check(text(get(distinct.get(), "status")) == "disproved", "proof ignored independent variables");
    const auto too_many = owned(mlvm_superopt_prove(7, x.get(), y.get()));
    check(text(get(too_many.get(), "status")) == "budget_exceeded", "combined proof budget not enforced");
}

void test_rewrite()
{
    const auto product = binary("mul", string("x"), integer(8));
    const auto improved = owned(mlvm_superopt_rewrite(8, product.get()));
    const auto replacement = get(improved.get(), "expression");
    check(text(get(improved.get(), "status")) == "rewritten" &&
          text(get(replacement, "op")) == "shl" &&
          equals_integer(get(improved.get(), "original_cost"), 4) &&
          equals_integer(get(improved.get(), "cost"), 1), "expected cheaper multiply-to-shift rewrite");
    const auto checked = owned(mlvm_superopt_prove(8, product.get(), replacement));
    check(text(get(checked.get(), "status")) == "proved", "replacement failed independent proof");
    check(text(get(product.get(), "op")) == "mul", "rewriter mutated the input tree");

    const auto difference = binary("sub", string("x"), string("y"));
    const auto unchanged = owned(mlvm_superopt_rewrite(6, difference.get()));
    check(text(get(unchanged.get(), "status")) == "unchanged" &&
          text(get(get(unchanged.get(), "expression"), "op")) == "sub", "accepted invalid rewrite");

    auto annotated = binary("add", string("x"), integer(1));
    put(annotated.get(), "overflow", string("trap"));
    const auto unsupported = owned(mlvm_superopt_rewrite(8, annotated.get()));
    check(text(get(unsupported.get(), "status")) == "unsupported" &&
          !get(unsupported.get(), "expression"), "rewrote unsupported overflow semantics");
    const auto divide = binary("udiv", string("x"), integer(0));
    const auto rejected = owned(mlvm_superopt_prove(8, divide.get(), difference.get()));
    check(text(get(rejected.get(), "status")) == "unsupported", "accepted an unsupported opcode");
    const auto too_wide = owned(mlvm_superopt_rewrite(33, product.get()));
    const auto too_many = owned(mlvm_superopt_rewrite(13, product.get()));
    check(text(get(too_wide.get(), "status")) == "unsupported" &&
          text(get(too_many.get(), "status")) == "budget_exceeded" &&
          !get(too_many.get(), "expression"), "rewrite must fail closed on invalid width and proof budget");

    auto long_expression = integer(0);
    for (unsigned i = 0; i < 32; ++i)
        long_expression = binary("add", std::move(long_expression), integer(1));
    const auto too_deep = owned(mlvm_superopt_rewrite(8, long_expression.get()));
    check(text(get(too_deep.get(), "status")) == "budget_exceeded", "tree size limit was ignored");
}

Value block(std::string_view name, std::initializer_list<std::string_view> successors)
{
    auto node = object(), targets = array();
    for (const auto successor : successors)
        push(targets.get(), string(successor));
    put(node.get(), "name", string(name));
    put(node.get(), "successors", std::move(targets));
    put(node.get(), "instructions", array());
    return node;
}

Value define(std::string_view name, std::string_view operand)
{
    auto node = binary("add", string(operand), integer(0));
    put(node.get(), "result", string(name));
    return node;
}

Value incoming(std::string_view predecessor, std::string_view value)
{
    auto node = object();
    put(node.get(), "block", string(predecessor));
    put(node.get(), "value", string(value));
    return node;
}

bool has_diagnostic(const mlvm_k_value *report, std::string_view code)
{
    for (const auto entry : items(get(report, "diagnostics")))
        if (text(get(entry, "code")) == code)
            return true;
    return false;
}

Value verify(const mlvm_k_value *source)
{
    auto envelope = owned(mlvm_ilkern_run("ilkern.verify.ir_verifier", source, nullptr));
    const auto result = get(envelope.get(), "result");
    check(text(get(result, "status")) == "ok", "missing verifier result envelope");
    return clone(get(result, "value"));
}

void test_ssa()
{
    auto input = object(), functions = array();
    auto function = object(), blocks = array(), params = array();
    put(function.get(), "name", string("diamond"));
    push(params.get(), string("argument"));
    put(function.get(), "params", std::move(params));
    push(blocks.get(), block("entry", {"left", "right"}));
    auto left = block("left", {"join"});
    push(get(left.get(), "instructions"), define("a", "argument"));
    push(blocks.get(), std::move(left));
    auto right = block("right", {"join"});
    push(get(right.get(), "instructions"), define("b", "argument"));
    push(blocks.get(), std::move(right));
    auto join = block("join", {});
    auto phi = object(), edges = array();
    put(phi.get(), "op", string("phi"));
    put(phi.get(), "result", string("merged"));
    push(edges.get(), incoming("left", "a"));
    push(edges.get(), incoming("right", "b"));
    auto *edge_list = edges.get();
    put(phi.get(), "incoming", std::move(edges));
    auto *join_body = get(join.get(), "instructions");
    push(join_body, std::move(phi));
    auto ret = object();
    put(ret.get(), "op", string("ret"));
    put(ret.get(), "value", string("merged"));
    put(join.get(), "terminator", std::move(ret));
    push(blocks.get(), std::move(join));
    put(function.get(), "blocks", std::move(blocks));
    push(functions.get(), std::move(function));
    auto *function_list = functions.get();
    put(input.get(), "functions", std::move(functions));

    const auto valid = verify(input.get());
    check(get(valid.get(), "valid")->as.boolean, "phi inputs should be available on their predecessor edges");
    check(text(get(get(valid.get(), "langsys_soundness"), "status")) == "error",
          "unconnected verifier dependency reported success");

    put(edge_list->as.array.items[0], "value", string("b"));
    push(edge_list, incoming("right", "b"));
    push(join_body, define("early", "later"));
    push(join_body, define("later", "merged"));
    auto other = object(), other_blocks = array();
    put(other.get(), "name", string("other"));
    auto entry = block("entry", {});
    push(get(entry.get(), "instructions"), define("unknown", "a"));
    push(other_blocks.get(), std::move(entry));
    put(other.get(), "blocks", std::move(other_blocks));
    push(function_list, std::move(other));

    const auto invalid = verify(input.get());
    check(!get(invalid.get(), "valid")->as.boolean &&
          has_diagnostic(invalid.get(), "use-without-def") &&
          has_diagnostic(invalid.get(), "def-does-not-dominate-use") &&
          has_diagnostic(invalid.get(), "phi-duplicate-predecessor"), "invalid SSA was accepted");
    unsigned dominance_errors = 0;
    for (const auto entry : items(get(invalid.get(), "diagnostics")))
        dominance_errors += text(get(entry, "code")) == "def-does-not-dominate-use";
    check(dominance_errors == 2, "expected separate phi edge and forward-use dominance failures");
}

void test_dead_code()
{
    auto input = object(), functions = array(), function = object(), blocks = array();
    auto entry = block("entry", {});
    auto *body = get(entry.get(), "instructions");
    push(body, define("unused", "argument"));
    push(body, define("returned", "argument"));
    auto effect = define("effect", "argument");
    put(effect.get(), "op", string("dialect.maybe_effectful"));
    push(body, std::move(effect));
    auto terminator = object();
    put(terminator.get(), "op", string("ret"));
    put(terminator.get(), "src", string("returned"));
    put(entry.get(), "terminator", std::move(terminator));
    push(blocks.get(), std::move(entry));
    put(function.get(), "blocks", std::move(blocks));
    push(functions.get(), std::move(function));
    put(input.get(), "functions", std::move(functions));
    auto options = object();
    put(options.get(), "operation", string("eliminate_dead_code"));
    const auto envelope = owned(mlvm_ilkern_run("ilkern.opt.dead_code", input.get(), options.get()));
    const auto result = get(envelope.get(), "result");
    check(text(get(result, "status")) == "ok", "missing dead code report");
    const auto report = get(result, "value");
    check(equals_integer(get(report, "removed"), 1), "DCE removed more than the unused pure instruction");
    const auto transformed_functions = items(get(get(report, "module"), "functions"));
    const auto transformed_blocks = items(get(transformed_functions.at(0), "blocks"));
    const auto kept = items(get(transformed_blocks.at(0), "instructions"));
    check(kept.size() == 2 && text(get(kept[0], "result")) == "returned" &&
          text(get(kept[1], "op")) == "dialect.maybe_effectful",
          "DCE removed a terminator input or unknown effect");
}

} // namespace

int main()
{
    test_proof();
    test_rewrite();
    test_ssa();
    test_dead_code();
}
