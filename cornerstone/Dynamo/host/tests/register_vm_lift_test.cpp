#include <dynamo/register_vm_lift.hpp>
#include <dynamo/ssa_evaluate.hpp>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <stdexcept>

namespace {

using namespace dynamo;
namespace fs = std::filesystem;

void check(bool condition, const char *description) {
    if (!condition) throw std::runtime_error(description);
}

Source read(const fs::path &path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("cannot read " + path.string());
    return {path.string(), {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()}};
}

SsaProgram lift(const Model &vm, const Model &ssa, const RegisterVmProgram &source, std::int64_t expected) {
    const auto result = lift_register_vm_program(vm, source, ssa);
    if (result.status != RegisterVmLiftStatus::lifted) {
        for (const auto &d : result.diagnostics) std::cerr << d.code << ": " << d.message << '\n';
        for (const auto &d : result.ssa_diagnostics) std::cerr << d.code << ": " << d.message << '\n';
        throw std::runtime_error("expected a lifted program");
    }
    check(result.program && result.checked_return == expected, "wrong checked return");
    check(result.diagnostics.empty() && result.ssa_diagnostics.empty(), "unexpected success diagnostics");
    const auto &program = *result.program;
    check(program.parameters.empty() && program.ir == ssa.name(), "unexpected lifted signature");
    check(verify_ssa_program(ssa, program).empty(), "lift must pass the public SSA verifier");
    const auto evaluated = evaluate_ssa_program(ssa, program, {}, 4096);
    check(evaluated.status == SsaEvaluationStatus::returned && evaluated.result &&
          evaluated.result->bits == static_cast<std::uint64_t>(expected), "wrong SSA return");
    const auto executed = check_register_vm_program(vm, source, 4096);
    check(executed.status == VmProgramStatus::returned && executed.value == expected, "wrong VM return");
    return program;
}

void rejected(const Model &vm, const Model &ssa, const RegisterVmProgram &source,
              RegisterVmLiftStatus status, std::string_view code,
              std::optional<std::size_t> instruction = std::nullopt) {
    const auto result = lift_register_vm_program(vm, source, ssa);
    check(result.status == status && !result.program && !result.checked_return, "refusal released a program");
    for (const auto &d : result.diagnostics)
        if (d.code == code && (!instruction || d.instruction == instruction)) return;
    throw std::runtime_error("missing refusal diagnostic: " + std::string(code));
}

const SsaBlock &block(const SsaProgram &program, std::string_view name) {
    for (const auto &b : program.blocks) if (b.id == name) return b;
    throw std::runtime_error("missing block: " + std::string(name));
}

void run(const fs::path &example) {
    const auto vm = build({"regvm", "register_vm", read(example / "facets/ir.regvm.lua"), {}});
    const auto ssa = build({"regvm", "graphical",
                           {"lift-target.lua", "return {name = 'regvm', kind = 'graphical'}"}, {}});
    const auto fixture = [&](const char *name) {
        return parse_register_vm_program(read(example / "contracts" / name).text);
    };
    auto source = fixture("register-program.json");
    const auto diamond = lift(vm, ssa, source, 42);
    check(diamond.blocks.size() == 4 && diamond.entry == "b0", "diamond block boundaries");
    const auto &join = block(diamond, "b7");
    check(join.instructions.size() == 2 && join.instructions[0].op == "phi", "expected only one live phi");
    const auto &phi = join.instructions[0];
    check(phi.result == "p7r0" && phi.type == "i64" && phi.incoming.size() == 2, "integer phi shape");
    check(phi.incoming[0].block == "b4" && std::get<std::string>(phi.incoming[0].value.value) == "v4" &&
          phi.incoming[1].block == "b6" && std::get<std::string>(phi.incoming[1].value.value) == "v6",
          "phi values must belong to their incoming edges");
    check(block(diamond, "b4").instructions[0].args[0].value == SsaOperand{"v0", {}}.value,
          "self-update must read the previous register definition");
    source.instructions[0].immediate = 3;
    lift(vm, ssa, source, 6); // Also exercise the other diamond edge.
    source.instructions[0].immediate = std::numeric_limits<std::int64_t>::max();
    source.instructions[1].immediate = 1;
    // The unused add arm would overflow. Only the concrete sub arm is checked.
    lift(vm, ssa, source, std::numeric_limits<std::int64_t>::max() - 1);

    source = fixture("register-program.join-order.json");
    const auto reordered = lift(vm, ssa, source, 5);
    check(reordered.blocks[1].id == "b4" && reordered.blocks[2].id == "b7", "source block ordering");
    check(reordered.blocks.size() == 4, "unreachable instruction must be omitted");
    const auto &early_phi = block(reordered, "b4").instructions[0];
    check(early_phi.op == "phi" && early_phi.incoming.size() == 2 &&
          early_phi.incoming[0].block == "b7" && early_phi.incoming[1].block == "b9",
          "join must be renamed after all predecessors, regardless of numeric order");
    source.instructions[0].immediate = 1;
    lift(vm, ssa, source, 3);

    source = fixture("register-program.multiple-returns.json");
    lift(vm, ssa, source, 2);
    source.instructions[1].immediate = 1;
    lift(vm, ssa, source, 1);
    source.instructions.push_back({"jump", {}, {}, {}, {6}});
    const auto unreachable_loop = lift(vm, ssa, source, 1);
    check(unreachable_loop.blocks.size() == 3, "unreachable loops must be omitted");

    source = fixture("register-program.boolean-phi.json");
    const auto boolean = lift(vm, ssa, source, 1);
    const auto &boolean_phi = block(boolean, "b8").instructions[0];
    check(boolean_phi.op == "phi" && boolean_phi.type == "i1" && boolean_phi.incoming.size() == 2,
          "Boolean join requires an i1 phi");
    source.instructions[1].immediate = 1;
    lift(vm, ssa, source, 1);

    const auto dead = lift(vm, ssa, fixture("register-program.dead-kinds.json"), 7);
    check(block(dead, "b8").instructions[0].op == "const", "dead incompatible kinds must not produce a phi");
    source = fixture("register-program.dead-kinds.json");
    source.instructions.erase(source.instructions.begin() + 8); // Now the mixed-kind register is live.
    rejected(vm, ssa, source, RegisterVmLiftStatus::refused, "lift.type", 8);

    source = fixture("register-program.invalid-assignment.json");
    rejected(vm, ssa, source, RegisterVmLiftStatus::invalid, "vm.uninitialized", 4);
    source = fixture("register-program.json");
    source.instructions[0].op = "load";
    rejected(vm, ssa, source, RegisterVmLiftStatus::invalid, "vm.semantics", 0);
    source = fixture("register-program.json");
    source.instructions[0].destination = 256;
    rejected(vm, ssa, source, RegisterVmLiftStatus::invalid, "vm.register", 0);
    source = fixture("register-program.json");
    source.instructions[3].targets[0] = 100;
    rejected(vm, ssa, source, RegisterVmLiftStatus::invalid, "vm.target", 3);
    source = fixture("register-program.json");
    source.ir = "wrong";
    rejected(vm, ssa, source, RegisterVmLiftStatus::invalid, "vm.model");
    rejected(vm, ssa, fixture("register-program.loop.json"), RegisterVmLiftStatus::refused, "lift.cycle");
    source = fixture("register-program.json");
    source.instructions[5].targets[0] = 4;
    lift(vm, ssa, source, 42); // The loop is reachable in the CFG, but this input skips it.
    source.instructions[0].immediate = 3;
    rejected(vm, ssa, source, RegisterVmLiftStatus::refused, "lift.cycle");

    source = {"regvm", {
        {"const", 0, {}, 3, {}},
        {"const", 1, {}, 1, {}},
        {"const", 2, {}, 0, {}},
        {"eq", 3, {0, 2}, {}, {}},
        {"branch", {}, {3}, {}, {7, 5}},
        {"sub", 0, {0, 1}, {}, {}},
        {"jump", {}, {}, {}, {3}},
        {"ret", {}, {0}, {}, {}},
    }};
    const auto countdown = lift(vm, ssa, source, 0);
    const auto &counter_phi = block(countdown, "b3").instructions[0];
    check(counter_phi.result == "p3r0" && counter_phi.incoming.size() == 2 &&
          counter_phi.incoming[0].value.value == SsaOperand{"v0", {}}.value &&
          counter_phi.incoming[1].value.value == SsaOperand{"v5", {}}.value,
          "loop-header phi must select the initial or backedge definition");

    source = fixture("register-program.overflow.json");
    rejected(vm, ssa, source, RegisterVmLiftStatus::refused, "vm.overflow", 2);
    source.instructions[0].immediate = std::numeric_limits<std::int64_t>::min();
    source.instructions[2].op = "sub";
    rejected(vm, ssa, source, RegisterVmLiftStatus::refused, "vm.overflow", 2);
    source.instructions[2].op = "add";
    lift(vm, ssa, source, std::numeric_limits<std::int64_t>::min() + 1);
    source = fixture("register-program.multiple-returns.json");
    source.instructions[3].targets = {4, 4};
    const auto same_target = lift(vm, ssa, source, 1);
    check(block(same_target, "b0").instructions.back().op == "jump", "duplicate targets must become a jump");

    // Identical incoming definitions are shared, even at a real join.
    source = fixture("register-program.json");
    source.instructions[4] = {"jump", {}, {}, {}, {7}};
    source.instructions[6] = {"jump", {}, {}, {}, {7}};
    const auto shared = lift(vm, ssa, source, 45);
    check(block(shared, "b7").instructions[0].op == "ret", "shared definition needs no phi");
    source = fixture("register-program.json");
    source.instructions[2].arguments = {0, 2};
    rejected(vm, ssa, source, RegisterVmLiftStatus::invalid, "vm.uninitialized", 2);
    source = fixture("register-program.json");
    source.instructions[3].arguments = {0};
    rejected(vm, ssa, source, RegisterVmLiftStatus::refused, "lift.type", 3);
    source = fixture("register-program.json");
    source.instructions[4].arguments = {2, 2};
    rejected(vm, ssa, source, RegisterVmLiftStatus::refused, "lift.type", 4);
    source = fixture("register-program.json");
    source.instructions[7].arguments = {2};
    rejected(vm, ssa, source, RegisterVmLiftStatus::refused, "lift.type", 7);
    rejected(vm, ssa, {"regvm", {}}, RegisterVmLiftStatus::invalid, "vm.code");
    rejected(vm, vm, fixture("register-program.json"), RegisterVmLiftStatus::refused, "lift.model");

    // Structural bounds include synthetic jumps and phis.
    source = {"regvm", {{"const", 0, {}, 1, {}}}};
    for (std::size_t pc = 1; pc < 257; ++pc)
        source.instructions.push_back({"jump", {}, {}, {}, {pc + 1}});
    source.instructions.push_back({"ret", {}, {0}, {}, {}});
    rejected(vm, ssa, source, RegisterVmLiftStatus::refused, "lift.limit");
    source = fixture("register-program.json");
    source.instructions.pop_back();
    while (source.instructions.size() < 4095) source.instructions.push_back({"const", 3, {}, 0, {}});
    source.instructions.push_back({"ret", {}, {0}, {}, {}});
    rejected(vm, ssa, source, RegisterVmLiftStatus::refused, "lift.limit");

    // Bind semantics by declaration, never by the instruction's spelling.
    const auto aliases = build({"aliases", "register_vm", {"aliases.lua", R"lua(
        return {name = 'aliases', kind = 'register_vm', registers = 4,
                register = 'Reg', state = {registers = 'array<4, Word>', memory = 'none', pc = 'index'},
                lifting = {register_state = 'SSA', memory_state = 'none', normalise = {}, recover = {}},
                operations = {'literal', 'plus', 'minus', 'same', 'go', 'choose', 'finish'},
                semantics = {literal = 'i64.const', plus = 'i64.add.checked', minus = 'i64.sub.checked',
                             same = 'eq', go = 'jump', choose = 'branch', finish = 'i64.return'}}
    )lua"}, {}});
    source = {"aliases", {{"literal", 0, {}, -42, {}}, {"finish", {}, {0}, {}, {}}}};
    lift(aliases, ssa, source, -42);
}

} // namespace

int main(int argc, char **argv) {
    try {
        check(argc == 2, "expected register example path");
        run(argv[1]);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
