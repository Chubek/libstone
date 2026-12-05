#include <dynamo/register_vm_lift.hpp>
#include <dynamo/ssa_evaluate.hpp>

#include <libir/DataflowAnalysis.hpp>

#include <algorithm>
#include <map>
#include <set>
#include <utility>

namespace dynamo {
namespace {

namespace ir = firestone::ir;
using Registers = std::set<std::size_t>;
using RegisterKinds = std::map<std::size_t, unsigned>;
constexpr unsigned integer_kind = 1, boolean_kind = 2;

struct Binding {
    std::string name, type;
};
using Bindings = std::map<std::size_t, Binding>;

struct Range {
    std::size_t begin, end;
};

RegisterVmLiftResult refuse(std::string code, std::string message,
                            std::optional<std::size_t> instruction = std::nullopt) {
    RegisterVmLiftResult result;
    result.diagnostics.push_back({std::move(code), std::move(message), instruction});
    return result;
}

class Lifter {
public:
    Lifter(const RegisterVmProgram &program, const RegisterVmProfile &profile)
        : source_(program), instructions_(program.instructions), first_cell_(profile.register_count) {
        for (const auto &[name, semantics] : profile.semantics)
            semantics_.emplace(name, semantics);
        for (auto &inst : instructions_) {
            const auto &semantics = semantics_.at(inst.op);
            if (semantics == "i64.cell.load") inst.arguments = {first_cell_ + *inst.cell};
            if (semantics == "i64.cell.store") inst.destination = first_cell_ + *inst.cell;
        }
    }

    RegisterVmLiftResult run(const Model &register_model, const Model &ssa_model) {
        if (ssa_model.kind() != "graphical")
            return refuse("lift.model", "lifting requires a graphical SSA target model");
        build_cfg();
        std::vector<ir::BlockId> order;
        bool cyclic = false;
        try {
            order = cfg_.graph().topological_order();
        } catch (const std::logic_error &) {
            cyclic = true;
            order = cfg_.blocks();
        }
        if (ranges_.size() > 256)
            return refuse("lift.limit", "lifted SSA exceeds the limit of 256 blocks");

        // Bind Firestone's backward solver to the live-register lattice.
        const auto live = ir::solve_dataflow<Registers>(cfg_, {},
            [](const std::vector<Registers> &states) {
                Registers result;
                for (const auto &state : states) result.insert(state.begin(), state.end());
                return result;
            },
            [&](ir::BlockId block, Registers state) {
                const auto range = ranges_[block];
                for (auto pc = range.end; pc-- > range.begin;) {
                    const auto &inst = instructions_[pc];
                    if (inst.destination) state.erase(*inst.destination);
                    state.insert(inst.arguments.begin(), inst.arguments.end());
                }
                return state;
            }, {}, ir::FlowDirection::Backward, 100'000);
        if (!live.converged)
            return refuse("lift.limit", "live-register analysis exceeded its evaluation budget");

        const auto vm_budget = cyclic ? ssa_evaluation_step_cap : source_.instructions.size();
        const auto vm = check_register_vm_program(register_model, source_, vm_budget);
        if (vm.status != VmProgramStatus::returned && cyclic) {
            RegisterVmLiftResult result;
            result.diagnostics = vm.diagnostics;
            result.diagnostics.push_back({"lift.cycle", "cyclic VM did not return within the execution budget",
                                          std::nullopt});
            return result;
        }
        ir::DataflowResult<RegisterKinds> kinds;
        if (cyclic) {
            if (!cfg_.predecessors(cfg_.entry()).empty())
                return refuse("lift.cycle", "a cyclic lift cannot branch to the SSA entry", 0);
            kinds = infer_kinds();
            if (!kinds.converged)
                return refuse("lift.limit", "register-kind analysis exceeded its evaluation budget");
        }

        SsaProgram output{ssa_model.name(), label(cfg_.entry()), {}, {}};
        for (auto block : cfg_.blocks()) output.blocks.push_back({label(block), {}});
        std::vector<Bindings> outgoing(ranges_.size());
        std::vector<std::vector<std::size_t>> pending_phis(ranges_.size());
        std::size_t records = 0;
        for (auto block : order) {
            auto &instructions = output.blocks[block].instructions;
            const auto range = ranges_[block];
            Bindings current;
            const auto predecessors = cfg_.predecessors(block);
            for (auto reg : live.in.at(block)) {
                if (predecessors.empty()) {
                    if (reg < first_cell_)
                        return refuse("lift.assignment", "live entry register is unassigned", range.begin);
                    const auto cell = reg - first_cell_;
                    const auto name = "cell" + std::to_string(cell);
                    current.emplace(reg, Binding{name, "i64"});
                    instructions.push_back({"const", name, "i64", {{source_.memory.at(cell), "i64"}}, {}, {}});
                    continue;
                }
                auto phi_name = "p" + std::to_string(range.begin) + "r" + std::to_string(reg);
                if (cyclic) {
                    // Loop predecessors may be emitted later. Their value
                    // kinds are known from the forward dataflow fixed point.
                    const auto &entry_kinds = kinds.in.at(block);
                    const auto found = entry_kinds.find(reg);
                    if (found == entry_kinds.end() ||
                        (found->second != integer_kind && found->second != boolean_kind))
                        return refuse("lift.type", "live register " + std::to_string(reg) +
                                      " has incompatible kinds at a join", range.begin);
                    const std::string type = found->second == boolean_kind ? "i1" : "i64";
                    current.emplace(reg, Binding{phi_name, type});
                    instructions.push_back({"phi", std::move(phi_name), type, {}, {}, {}});
                    pending_phis[block].push_back(reg);
                    continue;
                }
                std::vector<SsaIncoming> incoming;
                std::optional<Binding> first;
                bool differs = false;
                for (auto predecessor : predecessors) {
                    const auto found = outgoing[predecessor].find(reg);
                    if (found == outgoing[predecessor].end())
                        return refuse("lift.assignment", "register is not assigned on every incoming edge", range.begin);
                    const auto &value = found->second;
                    if (!first) first = value;
                    if (value.type != first->type)
                        return refuse("lift.type", "live register " + std::to_string(reg) +
                                      " has incompatible kinds at a join", range.begin);
                    differs = differs || value.name != first->name;
                    incoming.push_back({label(predecessor), {value.name, {}}});
                }
                if (differs) {
                    SsaInstruction phi;
                    phi.op = "phi";
                    phi.result = std::move(phi_name);
                    phi.type = first->type;
                    phi.incoming = std::move(incoming);
                    current.emplace(reg, Binding{*phi.result, *phi.type});
                    instructions.push_back(std::move(phi));
                } else {
                    current.emplace(reg, *first);
                }
            }
            for (auto pc = range.begin; pc < range.end; ++pc) {
                const auto &source = instructions_[pc];
                const auto &semantics = bound(pc);
                SsaInstruction inst;
                std::vector<std::string> types;
                // Read before assigning: an update may overwrite its own source.
                for (auto reg : source.arguments) {
                    const auto found = current.find(reg);
                    if (found == current.end())
                        return refuse("lift.assignment", "source register is unassigned", pc);
                    inst.args.push_back({found->second.name, {}});
                    types.push_back(found->second.type);
                }
                const bool equality = semantics == "eq";
                const bool branch = semantics == "branch";
                const bool bad_types = equality ? types[0] != types[1] :
                    std::ranges::any_of(types, [&](const auto &type) { return type != (branch ? "i1" : "i64"); });
                if (bad_types)
                    return refuse("lift.type", "register kind is incompatible with " + semantics, pc);

                if (semantics == "i64.const") {
                    inst.op = "const";
                    inst.args.push_back({*source.immediate, "i64"});
                } else if (semantics == "i64.add.checked") inst.op = "add";
                else if (semantics == "i64.sub.checked") inst.op = "sub";
                else if (semantics == "i64.cell.load" || semantics == "i64.cell.store") inst.op = "copy";
                else if (equality) inst.op = "eq";
                else if (semantics == "i64.return") inst.op = "ret";
                else {
                    inst.op = branch ? "branch" : "jump";
                    for (auto target : source.targets) inst.targets.push_back(label(owner_[target]));
                    if (branch && inst.targets[0] == inst.targets[1]) {
                        inst.op = "jump";
                        inst.args.clear();
                        inst.targets.resize(1);
                    }
                }
                if (source.destination) {
                    inst.result = "v" + std::to_string(pc);
                    inst.type = equality ? "i1" : "i64";
                    current[*source.destination] = {*inst.result, *inst.type};
                }
                instructions.push_back(std::move(inst));
            }
            if (!control(range.end - 1)) {
                SsaInstruction jump;
                jump.op = "jump";
                jump.targets = {label(owner_[range.end])};
                instructions.push_back(std::move(jump));
            }
            records += instructions.size();
            if (records > 4096)
                return refuse("lift.limit", "lifted SSA exceeds the limit of 4096 instructions");
            outgoing[block] = std::move(current);
        }
        for (auto block : order) {
            const auto &registers = pending_phis[block];
            if (registers.empty()) continue;
            const auto predecessors = cfg_.predecessors(block);
            for (std::size_t i = 0; i < registers.size(); ++i) {
                auto &phi = output.blocks[block].instructions[i];
                for (auto predecessor : predecessors) {
                    const auto found = outgoing[predecessor].find(registers[i]);
                    if (found == outgoing[predecessor].end() || found->second.type != *phi.type)
                        return refuse("lift.assignment", "invalid loop phi input", ranges_[block].begin);
                    phi.incoming.push_back({label(predecessor), {found->second.name, {}}});
                }
            }
        }

        RegisterVmLiftResult result;
        result.ssa_diagnostics = verify_ssa_program(ssa_model, output);
        if (!result.ssa_diagnostics.empty()) {
            result.diagnostics.push_back({"lift.ssa", "lifted program failed SSA verification", std::nullopt});
            return result;
        }
        if (vm.status != VmProgramStatus::returned) {
            result.diagnostics = vm.diagnostics;
            result.diagnostics.push_back({"lift.execution", "checked VM did not return; no lift is emitted", std::nullopt});
            return result;
        }
        const auto ssa = evaluate_ssa_program(ssa_model, output, {}, cyclic ? ssa_evaluation_step_cap : records);
        if (ssa.status != SsaEvaluationStatus::returned || !ssa.result || ssa.result->width != 64 ||
            ssa.result->bits != static_cast<std::uint64_t>(*vm.value))
            return refuse("lift.differential", "VM and lifted SSA did not return the same concrete i64 value");

        result.status = RegisterVmLiftStatus::lifted;
        result.program = std::move(output);
        result.checked_return = vm.value;
        return result;
    }

private:
    ir::DataflowResult<RegisterKinds> infer_kinds() const {
        RegisterKinds initial;
        for (std::size_t cell = 0; cell < source_.memory.size(); ++cell)
            initial.emplace(first_cell_ + cell, integer_kind);
        return ir::solve_dataflow<RegisterKinds>(cfg_, {},
            [](const std::vector<RegisterKinds> &states) {
                RegisterKinds joined;
                for (const auto &state : states)
                    for (const auto &[reg, bits] : state) joined[reg] |= bits;
                return joined;
            },
            [&](ir::BlockId block, RegisterKinds state) {
                const auto range = ranges_[block];
                for (auto pc = range.begin; pc < range.end; ++pc) {
                    const auto destination = instructions_[pc].destination;
                    if (destination) state[*destination] = bound(pc) == "eq" ? boolean_kind : integer_kind;
                }
                return state;
            }, {{cfg_.entry(), std::move(initial)}});
    }

    const std::string &bound(std::size_t pc) const { return semantics_.at(source_.instructions[pc].op); }
    bool control(std::size_t pc) const {
        const auto &semantics = bound(pc);
        return semantics == "jump" || semantics == "branch" || semantics == "i64.return";
    }
    std::string label(ir::BlockId block) const { return "b" + std::to_string(ranges_[block].begin); }

    void build_cfg() {
        ir::DirectedGraph<std::size_t> graph;
        const auto count = source_.instructions.size();
        for (std::size_t pc = 0; pc < count; ++pc) graph.add_node(pc);
        for (std::size_t pc = 0; pc < count; ++pc) {
            if (!control(pc)) graph.add_edge(pc, pc + 1, ir::EdgeKind::Control);
            else for (auto target : source_.instructions[pc].targets)
                graph.add_edge(pc, target, ir::EdgeKind::Control);
        }
        const auto reachable = graph.reachable(0);
        std::set<std::size_t> leaders{0};
        for (auto pc : reachable) {
            if (!control(pc)) continue;
            for (auto target : source_.instructions[pc].targets) leaders.insert(target);
            if (reachable.contains(pc + 1)) leaders.insert(pc + 1);
        }
        owner_.resize(count);
        for (auto begin : leaders) {
            auto end = begin + 1;
            while (!control(end - 1) && !leaders.contains(end)) ++end;
            const auto block = cfg_.create_block("b" + std::to_string(begin));
            ranges_.push_back({begin, end});
            for (auto pc = begin; pc < end; ++pc) owner_[pc] = block;
        }
        for (auto block : cfg_.blocks()) {
            const auto range = ranges_[block];
            const auto &last = source_.instructions[range.end - 1];
            const auto &semantics = bound(range.end - 1);
            if (semantics == "i64.return") cfg_.return_value(block);
            else if (!control(range.end - 1)) cfg_.jump(block, owner_[range.end]);
            else if (semantics == "jump" || last.targets[0] == last.targets[1])
                cfg_.jump(block, owner_[last.targets[0]]);
            else cfg_.branch(block, ir::Operand::constant(1, ir::Type::boolean()),
                             owner_[last.targets[0]], owner_[last.targets[1]]);
        }
    }

    const RegisterVmProgram &source_;
    std::vector<RegisterVmOperation> instructions_;
    const std::size_t first_cell_;
    std::map<std::string, std::string> semantics_;
    ir::ControlFlowGraph cfg_;
    std::vector<Range> ranges_;
    std::vector<ir::BlockId> owner_;
};

} // namespace

RegisterVmLiftResult lift_register_vm_program(const Model &register_model, const RegisterVmProgram &program,
                                             const Model &ssa_model) {
    const auto checked = check_register_vm_program(register_model, program);
    if (checked.status != VmProgramStatus::verified) {
        RegisterVmLiftResult result;
        result.status = RegisterVmLiftStatus::invalid;
        result.diagnostics = checked.diagnostics;
        return result;
    }
    // Closed cells have no escaping handles or external observers. Treat
    // them as additional virtual registers only when there are no callees
    // sharing their state.
    const auto &profile = *register_model.register_vm_profile();
    for (std::size_t pc = 0; pc < program.instructions.size(); ++pc) {
        const auto bound = std::ranges::find(profile.semantics, program.instructions[pc].op,
                                             &std::pair<std::string, std::string>::first);
        if (bound != profile.semantics.end() && bound->second == "i64.call")
            return refuse("lift.unsupported", "calls are outside register-to-SSA lifting", pc);
    }
    if (!program.functions.empty())
        return refuse("lift.unsupported", "function declarations are outside register-to-SSA lifting");
    return Lifter(program, profile).run(register_model, ssa_model);
}

} // namespace dynamo
