#include <dynamo/program_lifting.hpp>

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>

using namespace dynamo::sem;
using namespace dynamo::sem::proglower;
using dynamo::sem::program_lifting::lift_stack_to_linear;

static void check(bool ok, const char *message) {
    if (!ok) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

int main(int argc, char **argv) {
    const std::string examples = argc > 1 ? argv[1] : "examples";
    std::ifstream file(examples + "/12-forge-lowering/stackvm.sem.json");
    check(bool(file), "model fixture exists");
    std::stringstream text;
    text << file.rdbuf();
    auto model = SemanticModel::from_json(text.str());
    StackProgram p;
    p.ir = model.name();
    p.source_ir = "mirth";
    p.slot_count = 3;
    p.parameters = {{"x", 0, t_int(32)}, {"y", 1, t_int(32)}};
    StackInstr push0; push0.kind = StackInstrKind::PushSlot; push0.slot = 0;
    StackInstr push1 = push0; push1.slot = 1;
    StackInstr sub; sub.kind = StackInstrKind::Apply; sub.op = "sub";
    sub.args = {{true, 0, {}}, {true, 0, {}}};
    StackInstr store; store.kind = StackInstrKind::StoreSlot;
    store.slot = 2; store.type = t_int(32);
    p.instructions = {push0, push1, sub, store};
    p.returns = {{"result", 2, t_int(32)}};
    auto lifted = lift_stack_to_linear(p, model);
    check(lifted.program.has_value(), "valid stack program lifts");
    check(lifted.program->instructions.size() == 1, "one ordered operation");
    check(lifted.program->instructions[0].operands[0].value == "arg0" &&
          lifted.program->instructions[0].operands[1].value == "arg1", "operand order");
    for (std::uint64_t x : {0u, 1u, 0xffffffffu}) {
        for (std::uint64_t y : {0u, 1u, 17u}) {
            ProgramInputs in;
            in.parameters = {{x, 32}, {y, 32}};
            auto a = execute_stack(p, model, in, Budget{});
            auto b = execute_program(*lifted.program, model, in, Budget{});
            std::string why;
            check(observations_equivalent(a, b, &why), "bounded differential evidence");
        }
    }
    // Keep an Apply result on the operand stack and mix it with an immediate.
    auto nested = p;
    StackInstr add; add.kind = StackInstrKind::Apply; add.op = "add";
    add.args = {{true, 0, {}}, {false, 7, t_int(32)}};
    nested.instructions = {push0, push1, sub, add, store};
    auto nl = lift_stack_to_linear(nested, model);
    check(nl.program.has_value(), "stack temporary and immediate lift");
    ProgramInputs ni;
    ni.parameters = {{4, 32}, {9, 32}};
    std::string why;
    check(observations_equivalent(execute_stack(nested, model, ni, Budget{}),
                                  execute_program(*nl.program, model, ni, Budget{}),
                                  &why), "nested bounded differential evidence");
    auto passthrough = p;
    passthrough.instructions.clear();
    passthrough.returns = {{"x", 0, t_int(32)}, {"y", 1, t_int(32)}};
    check(lift_stack_to_linear(passthrough, model).program.has_value(), "parameter returns");
    auto bad = p;
    bad.instructions[0].slot = 99;
    check(!lift_stack_to_linear(bad, model).program, "unknown slot refused");
    bad = p; bad.instructions[2].op = "unknown";
    check(!lift_stack_to_linear(bad, model).program, "unknown operation refused");
    bad = p; bad.instructions[0].kind = static_cast<StackInstrKind>(99);
    check(!lift_stack_to_linear(bad, model).program, "unknown instruction refused");
    bad = p; bad.ir = "other";
    check(!lift_stack_to_linear(bad, model).program, "wrong model refused");
    check(!lift_stack_to_linear(p, model, 3).program, "instruction budget refused");
    check(!lift_stack_to_linear(p, model, 4, 2).program, "slot budget refused");

    SemanticModel forbidden("forbidden");
    auto op = *model.find("sub");
    op.effects.add(Effect::Control);
    check(forbidden.add_operation(op), "add control fixture");
    bad = p; bad.ir = "forbidden";
    check(!lift_stack_to_linear(bad, forbidden).program, "control effect refused");
    SemanticModel calls("calls");
    op.effects = EffectSet{};
    op.semantics.args.push_back(SemExpr{});
    op.semantics.args.back().op = Op::Call;
    check(calls.add_operation(op), "add call fixture");
    bad.ir = "calls";
    check(!lift_stack_to_linear(bad, calls).program, "nested call refused");
    std::cout << "program lifting tests passed (samples are evidence, not proof)\n";
}
