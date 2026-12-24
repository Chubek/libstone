#include "sequentir/calculus_backend.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string_view>
#include <utility>

namespace {

using namespace sequentir::calculus;
using sequentir::Error;
namespace fs = std::filesystem;

const Type word;
const Type truth(sequentir::Type::parse("bool"));
const Type arrow = Type::arrow(word, word);
constexpr auto cbv = Strategy::call_by_value;

Producer add(Producer left, Producer right) { return primitive("add", {left, right}, word.scalar()); }
Command result(Producer term) { return cut(term, halt(word)); }
Command let(Producer term, Binding binding, Command body) { return cut(term, mu_tilde(binding, body)); }

void emit(const fs::path& directory, const std::string& name, const Program& program) {
    const auto c = compile_source(program, cbv, SourceTarget::c89);
    const auto python = compile_source(program, cbv, SourceTarget::python3);
    const auto expected = evaluate(program, cbv);
    if (expected.type != program.result || !expected.scalar)
        throw std::runtime_error(name + ": reference machine returned a non-scalar result");

    std::ofstream c_file(directory / (name + ".c")), python_file(directory / (name + ".py"));
    c_file.exceptions(std::ios::badbit | std::ios::failbit);
    python_file.exceptions(std::ios::badbit | std::ios::failbit);
    c_file << c;
    python_file << python;
    c_file.close();
    python_file.close();
    std::cout << name << ' ' << *expected.scalar << '\n';
}

void lexical_scope(const fs::path& directory) {
    // Names are deliberately shadowed and unsuitable as source identifiers.
    const Binding x{"return\n\"x", word}, ignored{"_", word}, f{"f", arrow};
    auto invoke = cut(variable(f), apply(variable(x), halt(word)));
    auto shadow = let(u32(99), x, invoke);
    auto capture = let(lambda(ignored, variable(x)), f, shadow);
    emit(directory, "shadowed_closure", {word, let(u32(17), x, capture)});

    const Binding n{"x", word};
    auto inner = mu(n, cut(variable(n), covariable(n)));
    auto outer = mu(n, let(inner, ignored, cut(add(variable(ignored), variable(n)), covariable(n))));
    emit(directory, "shadowed_continuation", {word, let(u32(5), n, result(outer)), Discipline::structured});

    // The same source subtree is compiled in two scopes; it has distinct
    // bindings even though the AST node is shared.
    auto shared = result(variable(n));
    auto arms = branch(let(u32(21), n, shared), let(u32(32), n, shared));
    emit(directory, "shared_node_true", {word, cut(boolean(true), arms)});
    emit(directory, "shared_node_false", {word, cut(boolean(false), arms)});
}

void higher_order(const fs::path& directory) {
    const Binding x{"x", word}, y{"y", word}, out{"out", word};
    const Binding fn{"fn", arrow}, twice{"twice", Type::arrow(arrow, arrow)};
    auto second = cut(variable(fn), apply(variable(y), covariable(out)));
    auto first = cut(variable(fn), apply(variable(x), mu_tilde(y, second)));
    auto doubler = lambda(fn, lambda(x, mu(out, first)));
    auto inc = lambda(x, add(variable(x), u32(1)));
    auto invoke = cut(doubler, apply(inc, apply(u32(20), halt(word))));
    emit(directory, "higher_order", {word, invoke, Discipline::structured});

    const Binding flag{"flag", truth}, yes{"yes", arrow}, no{"no", arrow}, selected{"selected", arrow};
    auto arms = branch(cut(variable(yes), covariable(selected)), cut(variable(no), covariable(selected)));
    auto choose = lambda(flag, mu(selected, cut(variable(flag), arms)));
    for (bool test : {true, false}) {
        auto call = cut(choose, apply(boolean(test), apply(u32(7), halt(word))));
        auto bind = let(inc, yes, let(lambda(x, u32(0)), no, call));
        emit(directory, test ? "select_function_true" : "select_function_false",
            {word, bind, Discipline::structured});
    }

    // Repeatedly replace a function binding with a closure over its previous
    // value. This executes thousands of nested calls with shallow source.
    auto composition = cut(variable(fn), apply(u32(0), halt(word)));
    for (unsigned i = 0; i < 12; ++i)
        composition = cut(variable(twice), apply(variable(fn), mu_tilde(fn, composition)));
    emit(directory, "trampoline", {word, let(doubler, twice, let(inc, fn, composition)), Discipline::structured});
}

void classical_control(const fs::path& directory) {
    const Binding x{"x", word}, y{"y", word}, out{"out", word}, saved{"saved", arrow};
    const auto escape = mu(out, result(u32(9)));
    const auto different_escape = mu(out, result(u32(8)));

    emit(directory, "mu_before_mu_tilde", {word, let(escape, x, result(u32(22)))});
    emit(directory, "unused_argument_is_strict",
        {word, cut(lambda(x, u32(5)), apply(escape, halt(word)))});
    emit(directory, "producer_before_argument",
        {word, cut(mu(saved, result(u32(7))), apply(escape, halt(word)))});
    emit(directory, "left_operand_first", {word, result(add(escape, different_escape))});
    emit(directory, "right_operand_escape", {word, result(add(u32(30), escape))});

    // Save an application frame in a function, run the frame, then jump back
    // to the same frame from the function (discarding its own return point).
    // The saved frame itself captures the caller's lexical value of x.
    auto final = lambda(y, add(variable(x), variable(y)));
    auto resume = lambda(y, mu(out, let(u32(88), x, cut(final, covariable(saved)))));
    auto argument = mu(out, cut(add(variable(x), variable(y)), covariable(out)));
    auto term = mu(saved, cut(resume, covariable(saved)));
    auto start = cut(term, apply(argument, halt(word)));
    emit(directory, "reenter_captured_application", {word, let(u32(19), x, let(u32(3), y, start))});

    // Save a pending *argument* and reuse it after shadowing an outer
    // continuation. The inner binder must receive its own continuation.
    auto inner = mu(out, cut(u32(7), covariable(out)));
    auto pass = let(inner, y, cut(add(variable(y), u32(5)), covariable(out)));
    auto run = cut(lambda(x, add(variable(x), u32(3))), apply(mu(out, pass), halt(word)));
    emit(directory, "shadowed_pending_argument", {word, run, Discipline::structured});

    // A continuation can also resume with a higher-order value inside
    // an argument evaluation and pass that function to another closure.
    const Binding f{"f", arrow};
    auto function_value = mu(saved, cut(lambda(x, variable(x)), covariable(saved)));
    auto call_body = mu(out, cut(variable(f), apply(u32(17), covariable(out))));
    emit(directory, "captured_function_argument",
        {word, cut(lambda(f, call_body), apply(function_value, halt(word)))});

    auto branch_to_outer = mu(out, cut(boolean(false), branch(result(u32(99)), cut(u32(6), covariable(out)))));
    emit(directory, "branch_captures_continuation", {word, result(add(branch_to_outer, u32(1)))});
}

void scalar_operations(const fs::path& directory) {
    for (const std::string op : {"add", "sub", "mul", "and", "or", "xor", "shl", "shr",
                                 "eq", "ne", "lt", "le", "gt", "ge"}) {
        const bool compare = op == "eq" || op == "ne" || op == "lt" || op == "le" || op == "gt" || op == "ge";
        const auto& type = compare ? truth : word;
        const std::pair<std::uint32_t, std::uint32_t> inputs[] = {{0xffffffffu, 33}, {0, 0xffffffffu}, {33, 33}};
        for (std::size_t i = 0; i < 3; ++i) {
            const auto term = primitive(op, {u32(inputs[i].first), u32(inputs[i].second)}, type.scalar());
            emit(directory, op + "_" + std::to_string(i), {type, cut(term, halt(type))});
        }
    }
    const Binding flag{"flag", truth};
    auto copied = primitive("copy", {variable(flag)}, truth.scalar());
    emit(directory, "bool_copy", {truth, let(boolean(true), flag, cut(copied, halt(truth)))});
    emit(directory, "scalar_only", {word, result(u32(42))});
}

template<class Test>
void rejects(Test test, std::string_view expected) {
    try {
        test();
    } catch (const Error& error) {
        if (std::string_view(error.what()).find(expected) != std::string_view::npos) return;
        throw;
    }
    throw std::runtime_error("expected diagnostic: " + std::string(expected));
}

void diagnostics() {
    const auto unit_type = Type::unit();
    const Type linear(sequentir::Type::parse("lin:u32"));
    const Binding x{"x", word}, y{"y", word}, token{"token", linear};
    constexpr auto structured = Discipline::structured;
    const auto zero = result(u32(0));
    const Program linear_types[] = {
        {word, cut(tensor(u32(1), u32(2)), split_tensor(x, y, zero)), structured},
        {word, cut(tensor_unit(), discard_tensor_unit(zero)), structured},
        {word, cut(plus_left(u32(1), word), plus_cases(x, zero, y, zero)), structured},
        {word, cut(with(u32(1), u32(2)), project_left(halt(word), word)), structured},
        {word, cut(linear_lambda(x, variable(x)), linear_apply(u32(1), halt(word))), structured},
        {word, cut(promote(u32(5)), derelict(halt(word))), structured},
    };
    for (auto target : {SourceTarget::c89, SourceTarget::python3}) {
        auto compile = [&](const Program& program) { (void)compile_source(program, cbv, target); };
        for (auto strategy : {Strategy::call_by_name, Strategy::call_by_need})
            rejects([&] { (void)compile_source({word, result(u32(5))}, strategy, target); }, "call-by-value");
        rejects([&] { compile({word, result(variable(x))}); }, "unbound calculus variable");
        rejects([&] { compile({word, cut(boolean(true), halt(word))}); }, "type mismatch");
        rejects([&] { compile({unit_type, cut(unit(), halt(unit_type))}); }, "requires a scalar result");
        rejects([&] { compile({arrow, cut(lambda(x, variable(x)), halt(arrow))}); }, "requires a scalar result");
        rejects([&] { compile({word, cut(unit(), discard_unit(result(u32(0))))}); }, "does not support type");
        rejects([&] {
            compile({word, cut(lambda({"u", unit_type}, u32(4)), apply(unit(), halt(word)))});
        }, "does not support type");
        for (const auto& program : linear_types)
            rejects([&] { compile(program); }, "does not support type");
        rejects([&] {
            auto resource = primitive("acquire", {u32(5)}, linear.scalar());
            auto release = primitive("release", {variable(token)}, word.scalar());
            compile({word, let(resource, token, result(release)), structured});
        }, "qualified type");
        rejects([&] {
            auto unreachable = cut(unit(), discard_unit(result(u32(0))));
            compile({word, cut(boolean(true), branch(result(u32(1)), unreachable))});
        }, "does not support type");
    }
    rejects([&] {
        (void)compile_source({word, result(u32(5))}, cbv, static_cast<SourceTarget>(-1));
    }, "unknown calculus source target");
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 2) throw std::runtime_error("expected the output directory");
        const fs::path directory(argv[1]);
        diagnostics();
        lexical_scope(directory);
        higher_order(directory);
        classical_control(directory);
        scalar_operations(directory);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
