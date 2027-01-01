#include "analysis.hpp"

#include <shiba30_diag.h>
#include <wetstone/abstract-interp/FiniteSet.hpp>
#include <wetstone/utils/Budget.hpp>

#include <algorithm>
#include <bit>
#include <deque>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string_view>
#include <vector>

namespace pascalp8::detail {
namespace {

using namespace p8code;
using O = Opcode;

constexpr char division_by_zero[] = "pascalp8.analysis.division-by-zero";
constexpr char arithmetic_overflow[] = "pascalp8.analysis.overflow";
constexpr char invalid_range[] = "pascalp8.analysis.range-check";
constexpr char constant_branch[] = "pascalp8.analysis.constant-branch";
constexpr sh_diag_descriptor catalog[] = {
    {division_by_zero, "Division by zero", "analysis",
     "P8 integer division and remainder trap on an exactly zero divisor.", SH_DIAG_WARNING},
    {arithmetic_overflow, "Integer arithmetic overflow", "analysis",
     "The operation's P8 type and overflow mode do not permit this result.", SH_DIAG_WARNING},
    {invalid_range, "Integer outside checked bounds", "analysis",
     "The P8 range check traps on values outside its inclusive bounds.", SH_DIAG_WARNING},
    {constant_branch, "Constant branch condition", "analysis",
     "The typed CFG proves that one distinct successor cannot be reached.", SH_DIAG_WARNING},
};

// The verified P8 stack supplies the type of each operand. Wetstone's finite
// set carries raw bit patterns (or a sum tag), never mathematical signed
// integers. Joins that exceed the cap lose precision rather than dropping a
// possible value.
using Facts = wetstone::ai::FiniteSet;
constexpr std::size_t fact_limit = 4;
constexpr std::size_t module_work_limit = 200000;
constexpr std::size_t entry_trace_limit = 2048;

Facts unknown() { return Facts::top(fact_limit); }
Facts empty() { return Facts::bottom(fact_limit); }
Facts point(Word value) { return Facts::point(std::bit_cast<std::int64_t>(value), fact_limit); }
Word bits(std::int64_t value) { return std::bit_cast<Word>(value); }

bool charge(wetstone::Budget& budget, std::size_t work) {
    if (work <= budget.limit - budget.used) {
        budget.used += work;
        return true;
    }
    budget.used = budget.limit;
    return false;
}

struct State {
    // Unmodeled instructions clear the stack suffix. Verified block signatures
    // restore its height at each edge, with unknown values for missing entries.
    std::vector<Facts> stack;
    std::map<Id, Facts> slots;

    Facts pop() {
        if (stack.empty()) return unknown();
        auto value = std::move(stack.back());
        stack.pop_back();
        return value;
    }

    Facts load(Id slot) const {
        const auto value = slots.find(slot);
        return value == slots.end() ? unknown() : value->second;
    }

    void store(Id slot, Facts value) {
        if (value.is_top()) slots.erase(slot);
        else slots.insert_or_assign(slot, std::move(value));
    }

    bool merge(const State& other) {
        bool changed = false;
        for (std::size_t i = 0; i < stack.size(); ++i) {
            auto merged = stack[i].join(other.stack[i]);
            changed |= merged != stack[i];
            stack[i] = std::move(merged);
        }
        for (auto slot = slots.begin(); slot != slots.end();) {
            auto merged = slot->second.join(other.load(slot->first));
            changed |= merged != slot->second;
            if (merged.is_top()) slot = slots.erase(slot);
            else {
                slot->second = std::move(merged);
                ++slot;
            }
        }
        return changed;
    }
};

// Reconstruct the verified handler stack without copying it at each block.
// An incoming handler stack is unique at every verifier-approved join.
struct HandlerFrame {
    Id descriptor;
    std::size_t parent;
};

struct Successors {
    std::vector<Id> direct;
    std::span<const Id> table;

    std::span<const Id> targets() const { return table.empty() ? std::span(direct) : table; }
};

std::vector<Successors> control_flow(const Module& module, const Function& function, wetstone::Budget& budget) {
    std::vector<Successors> edges(function.blocks.size());
    std::vector<HandlerFrame> handlers{{none, 0}};
    std::vector<std::optional<std::size_t>> incoming(function.blocks.size());
    std::deque<Id> pending{0};
    incoming[0] = 0;
    while (!pending.empty()) {
        const auto id = pending.front();
        pending.pop_front();
        auto active = *incoming[id];
        const auto& code = function.blocks[id].code;
        if (!charge(budget, code.size())) return {};
        for (const auto& instruction : code) {
            if (instruction.op == O::TRY) {
                handlers.push_back({arg(instruction, 0), active});
                active = handlers.size() - 1;
            } else if (instruction.op == O::ENDTRY) active = handlers[active].parent;
        }
        const auto& term = code.back();
        auto& next = edges[id];
        switch (term.op) {
        case O::UJP: next.direct = {arg(term, 0)}; break;
        case O::FJP: next.direct = {arg(term, 0), arg(term, 1)}; break; // false, true
        case O::XJP: next.table = function.case_tables[arg(term, 0)]; break;
        case O::ADT_SWITCH: next.table = function.case_tables[arg(term, 1)]; break;
        case O::RAISE:
            next.direct = {module.handlers[handlers[active].descriptor].block};
            active = handlers[active].parent;
            break;
        case O::AWAIT: next.direct = {arg(term, 1)}; break;
        case O::TASK_YIELD: case O::GEN_YIELD:
            next.direct = {function.resumes[arg(term, 0)].ready};
            break;
        case O::TRAP: case O::STP: case O::TAL: case O::RET: case O::A_RET:
        case O::GEN_RET: case O::ACTOR_BECOME:
            break;
        default: return {}; // No reachability claim if an edge kind is unknown.
        }
        if (!charge(budget, next.targets().size())) return {};
        for (const auto successor : next.targets()) {
            if (!incoming[successor]) {
                incoming[successor] = active;
                pending.push_back(successor);
            }
        }
    }
    return edges;
}

enum class Trap { none, zero, arithmetic_overflow, conversion_overflow, division_overflow, range };

struct Evaluation {
    Word value;
    Trap trap = Trap::none;
    bool known = true;
};

template<class Compute>
Evaluation evaluate_checked(Compute compute) {
    try {
        return {compute()};
    } catch (const Error& error) {
        const std::string_view message = error.what();
        if (message == "division by zero") return {0, Trap::zero};
        if (message == "signed division overflow") return {0, Trap::division_overflow};
        if (message == "checked integer overflow") return {0, Trap::arithmetic_overflow};
        if (message == "checked conversion overflow") return {0, Trap::conversion_overflow};
        return {0, Trap::none, false};
    }
}

struct Transfer {
    bool continues = true;
    bool exact = true; // whether the concrete entry walk may use this instruction
    Trap trap = Trap::none;
};

template<class Compute>
Transfer evaluate_facts(State& state, const Facts& left, const Facts& right, Compute compute) {
    if (left.is_top() || right.is_top()) {
        state.stack.push_back(unknown());
        return {true, false};
    }
    auto result = empty();
    Trap only_trap = Trap::none;
    bool different_traps = false;
    for (const auto x : left.values()) {
        for (const auto y : right.values()) {
            const auto part = compute(bits(x), bits(y));
            if (!part.known) {
                state.stack.push_back(unknown());
                return {true, false};
            }
            if (part.trap == Trap::none) result = result.join(point(part.value));
            else {
                different_traps |= only_trap != Trap::none && only_trap != part.trap;
                only_trap = part.trap;
            }
        }
    }
    const bool continues = !result.is_bottom();
    const bool exact = left.values().size() == 1 && right.values().size() == 1;
    if (continues) state.stack.push_back(std::move(result));
    return {continues, exact, !continues && !different_traps ? only_trap : Trap::none};
}

Transfer transfer(const Module& module, const Function& function, const Instruction& instruction,
                  State& state) {
    const auto op = instruction.op;
    const auto a = [&] { return arg(instruction, 0); };
    const auto b = [&] { return arg(instruction, 1); };
    const auto capture = [&] { return static_cast<Id>(module.signatures[function.signature].params.size()) + a(); };
    const auto push = [&](Facts value) { state.stack.push_back(std::move(value)); };
    const auto drop = [&](std::size_t count) {
        state.stack.resize(state.stack.size() - std::min(state.stack.size(), count));
    };
    const auto track_constant = [&](Id type, Word value) {
        const auto kind = module.types[type].kind;
        const bool known = scalar(module.types[type]) || kind == Kind::character || kind == Kind::enumeration;
        push(known ? point(value) : unknown());
        return known;
    };
    switch (op) {
    case O::NOP: case O::TRY: case O::ENDTRY: break;
    case O::SAFEPOINT: return {true, false};
    case O::LDC: return {true, track_constant(a(), module.constants[b()].bits)};
    case O::LDI: push(point(static_cast<Word>(instruction.args[1]) & mask(module.types[a()].arg))); break;
    case O::DUP: {
        auto value = state.pop();
        push(value);
        push(std::move(value));
        break;
    }
    case O::SWAP: {
        auto right = state.pop(), left = state.pop();
        push(std::move(right));
        push(std::move(left));
        break;
    }
    case O::ROT: {
        auto third = state.pop(), second = state.pop(), first = state.pop();
        push(std::move(second));
        push(std::move(third));
        push(std::move(first));
        break;
    }
    case O::POP: (void)state.pop(); break;
    case O::DROP: (void)state.pop(); return {true, copy_type(module.types[a()])};
    case O::LOD: case O::FRAME_LOD: case O::UPLOD: {
        const auto slot = op == O::LOD ? b() : op == O::FRAME_LOD ? a() : capture();
        push(state.load(slot));
        break;
    }
    case O::TAK: case O::FRAME_TAK: case O::UPTAK: {
        const auto slot = op == O::TAK ? b() : op == O::FRAME_TAK ? a() : capture();
        push(state.load(slot));
        state.slots.erase(slot);
        break;
    }
    case O::STR: case O::FRAME_STR: case O::UPSTR: {
        const auto slot = op == O::STR ? b() : op == O::FRAME_STR ? a() : capture();
        state.store(slot, state.pop());
        break;
    }
    case O::REPL: case O::FRAME_REPL: case O::UPREPL: {
        const auto slot = op == O::REPL ? b() : op == O::FRAME_REPL ? a() : capture();
        auto value = state.pop();
        push(state.load(slot));
        state.store(slot, std::move(value));
        break;
    }
    case O::ADD: case O::SUB: case O::MUL: case O::DIV: case O::REM:
    case O::CMP: case O::BAND: case O::BOR: case O::BXOR: case O::SHL: case O::SHR: {
        const auto right = state.pop(), left = state.pop();
        if ((op == O::DIV || op == O::REM) && right == point(0))
            return {false, true, Trap::zero};
        const auto selector = op == O::REM || op == O::BAND || op == O::BOR ||
                              op == O::BXOR || op == O::SHL ? 0 : b();
        return evaluate_facts(state, left, right, [&](Word x, Word y) {
            return evaluate_checked([&] { return evaluate(op, module.types[a()], x, y, selector); });
        });
    }
    case O::NEG: case O::ABS: case O::BNOT: case O::INC: case O::DEC: {
        const auto value = state.pop();
        const auto& type = module.types[a()];
        return evaluate_facts(state, value, point(0), [&](Word x, Word) {
            return evaluate_checked([&] {
                if (op == O::INC || op == O::DEC)
                    return evaluate(op == O::INC ? O::ADD : O::SUB, type, x, 1, b());
                if (op == O::ABS && (type.kind != Kind::sint || !(x & (Word{1} << (type.arg - 1)))))
                    return x;
                return evaluate(op == O::ABS ? O::NEG : op, type, x, 0, op == O::BNOT ? 0 : b());
            });
        });
    }
    case O::CONV: {
        const auto value = state.pop();
        return evaluate_facts(state, value, point(0), [&](Word x, Word) {
            return evaluate_checked([&] { return convert(module.types[a()], module.types[b()], x, arg(instruction, 2)); });
        });
    }
    case O::CHK: {
        const auto value = state.pop();
        const auto& type = module.types[a()];
        const auto lo = module.constants[b()].bits;
        const auto hi = module.constants[arg(instruction, 2)].bits;
        return evaluate_facts(state, value, point(0), [&](Word x, Word) {
            const bool inside = evaluate(O::CMP, type, x, lo, static_cast<Id>(Predicate::ge)) &&
                                evaluate(O::CMP, type, x, hi, static_cast<Id>(Predicate::le));
            return Evaluation{x, inside ? Trap::none : Trap::range};
        });
    }
    case O::ORD: break; // same bit pattern, with verifier-checked source type
    case O::REC_NEW:
        drop(module.types[a()].variants[0].size());
        push(unknown());
        return {true, false};
    case O::REC_UNPACK:
        (void)state.pop();
        state.stack.insert(state.stack.end(), module.types[a()].variants[0].size(), unknown());
        break;
    case O::ADT_NEW:
        drop(module.types[a()].variants[b()].size());
        push(point(b()));
        return {true, false}; // allocation/resource limits are outside the entry walk
    case O::ADT_UNPACK:
        (void)state.pop();
        if (module.types[a()].kind == Kind::cell_result) {
            if (b() == 0) push(unknown()); // a loan, not an ordinary scalar
            return {true, false};
        }
        state.stack.insert(state.stack.end(), module.types[a()].variants[b()].size(), unknown());
        break;
    case O::ADT_TAG: {
        const auto value = state.pop();
        push(value);
        push(value);
        break;
    }
    default:
        // Effects through aliases, calls, hosts, and the scheduler are opaque.
        // Keep the possible continuation, but forget all potentially stale facts.
        state = {};
        return {true, false};
    }
    return {};
}

bool consumes_selector(Opcode op) { return op == O::FJP || op == O::XJP || op == O::ADT_SWITCH; }

Facts selector(const State& state) { return state.stack.empty() ? unknown() : state.stack.back(); }

std::vector<std::size_t> feasible_edges(Opcode op, std::size_t count, const State& state) {
    const auto value = consumes_selector(op) ? selector(state) : unknown();
    if (value.is_top()) {
        std::vector<std::size_t> choices(count);
        for (std::size_t i = 0; i < count; ++i) choices[i] = i;
        return choices;
    }
    std::vector<std::size_t> choices;
    for (const auto member : value.values()) {
        const auto raw = bits(member);
        if (op == O::FJP) choices.push_back(raw != 0 ? 1 : 0);
        else if (op == O::XJP) choices.push_back(static_cast<std::size_t>(std::min<Word>(raw, count - 1)));
        else choices.push_back(static_cast<std::size_t>(raw)); // verified sum tag
    }
    std::sort(choices.begin(), choices.end());
    choices.erase(std::unique(choices.begin(), choices.end()), choices.end());
    return choices;
}

bool opaque_edge(Opcode op) {
    return op == O::RAISE || op == O::AWAIT || op == O::TASK_YIELD || op == O::GEN_YIELD;
}

State at_successor(const State& previous, const Block& target, Opcode op, std::size_t edge) {
    // Resumption may observe external effects; unwinding can run cleanups.
    // Preserve neither local nor operand facts across these edges.
    State next = opaque_edge(op) ? State{} : previous;
    if (consumes_selector(op)) (void)next.pop();
    if (op == O::ADT_SWITCH) next.stack.push_back(point(edge));

    const auto height = target.input.size();
    if (next.stack.size() > height) next.stack.erase(next.stack.begin(), next.stack.end() - height);
    if (next.stack.size() < height) next.stack.insert(next.stack.begin(), height - next.stack.size(), unknown());
    for (std::size_t i = 0; i < height; ++i) {
        const auto variant = target.input[i].variant;
        if (variant != none) next.stack[i] = point(variant);
    }
    return next;
}

std::vector<std::optional<State>> solve(const Module& module, const Function& function,
                                        const std::vector<Successors>& cfg, wetstone::Budget& budget) {
    // Missing facts represent unreachable blocks only at a completed fixpoint.
    // A budget stop returns no result rather than the explored prefix.
    std::vector<std::optional<State>> incoming(function.blocks.size());
    std::vector<bool> queued(function.blocks.size());
    std::deque<Id> work{0};
    incoming[0].emplace();
    queued[0] = true;

    while (!work.empty()) {
        const auto id = work.front();
        work.pop_front();
        queued[id] = false;
        const auto& code = function.blocks[id].code;
        const auto term = code.back().op;
        const auto targets = cfg[id].targets();
        if (!charge(budget, 1 + (incoming[id]->stack.size() + incoming[id]->slots.size()) / 8)) return {};
        auto state = *incoming[id];
        bool continues = true;
        for (auto instruction = code.begin(); instruction != code.end() - 1 && continues; ++instruction) {
            if (!budget.consume()) return {};
            continues = transfer(module, function, *instruction, state).continues;
        }
        if (!continues) continue;

        for (const auto edge : feasible_edges(term, targets.size(), state)) {
            const auto successor = targets[edge];
            const auto& target = function.blocks[successor];
            const auto values = state.stack.size() + state.slots.size() + target.input.size();
            if (!charge(budget, 1 + values / 8)) return {};
            auto next = at_successor(state, target, term, edge);
            auto& current = incoming[successor];
            const bool changed = !current || current->merge(next);
            if (!current) current = std::move(next);
            if (changed && !queued[successor]) {
                queued[successor] = true;
                work.push_back(successor);
            }
        }
    }
    return incoming;
}

class Findings {
    sh_context* context_;
    const InstructionLocations& locations_;
    std::set<std::tuple<Id, Id, Id>> reported_;
    static constexpr std::size_t limit = 64;

    void report(Id function, Id block, Id pc, const char* code, const char* message, const char* note) {
        if (full()) return;
        const auto position = std::tuple{function, block, pc};
        const auto span = locations_.find(position);
        if (span == locations_.end() || !reported_.insert(position).second) return;
        const sh_diag_info info{note, 0, 0, 0};
        sh_diag_details details{};
        details.information = &info;
        details.information_count = 1;
        sh_diag_report_details(context_, code, message, 1, span->second.begin, span->second.end, nullptr, 0, &details);
    }

public:
    Findings(sh_context* context, const InstructionLocations& locations) : context_(context), locations_(locations) {}
    bool full() const { return reported_.size() >= limit; }

    void trap(Id function, Id block, Id pc, Trap kind, bool witnessed) {
        const char* note = witnessed
            ? "A statically traced path from the program entry reaches this operation."
            : "This finding applies if execution reaches the operation; its reachability is not proved.";
        switch (kind) {
        case Trap::none: break;
        case Trap::zero:
            report(function, block, pc, division_by_zero,
                   witnessed ? "Division by zero traps on this entry path." :
                               "Division by zero traps if this operation executes.", note);
            break;
        case Trap::arithmetic_overflow:
            report(function, block, pc, arithmetic_overflow, "Checked integer arithmetic exceeds the result type's bounds.", note);
            break;
        case Trap::conversion_overflow:
            report(function, block, pc, arithmetic_overflow, "The value is outside the checked conversion's destination type.", note);
            break;
        case Trap::division_overflow:
            report(function, block, pc, arithmetic_overflow,
                   "The minimum signed value with divisor -1 traps in P8 division and remainder.", note);
            break;
        case Trap::range:
            report(function, block, pc, invalid_range, "The value is outside the inclusive bounds of this range check.", note);
            break;
        }
    }

    void branch(Id function, Id block, Id pc, bool truth) {
        report(function, block, pc, constant_branch,
               truth ? "The condition is always true when evaluated." : "The condition is always false when evaluated.",
               truth ? "The false successor is unreachable in the analyzed CFG." :
                       "The true successor is unreachable in the analyzed CFG.");
    }
};

// Under-approximation: trace one path only while the entry state and each
// selected transfer are concrete. No speculative choices through calls,
// effects, exception unwinding, or suspension establish a witness.
void trace_entry(const Module& module, Id id, const std::vector<Successors>& cfg, Findings& findings) {
    const auto& function = module.functions[id];
    if (function.async || !module.signatures[function.signature].params.empty()) return;
    wetstone::Budget budget{entry_trace_limit};
    State state;
    Id block = 0;
    while (budget.consume()) {
        const auto& code = function.blocks[block].code;
        const auto last = static_cast<Id>(code.size() - 1);
        for (Id pc = 0; pc < last; ++pc) {
            if (!budget.consume()) return;
            const auto step = transfer(module, function, code[pc], state);
            if (step.exact && step.trap != Trap::none) findings.trap(id, block, pc, step.trap, true);
            if (!step.exact || !step.continues) return;
        }
        const auto term = code.back().op;
        const auto targets = cfg[block].targets();
        if (targets.empty() || opaque_edge(term)) return;
        const auto choices = feasible_edges(term, targets.size(), state);
        if (choices.size() != 1) return;
        const auto edge = choices.front();
        block = targets[edge];
        state = at_successor(state, function.blocks[block], term, edge);
    }
}

void report_fixpoint(const Module& module, Id id, const std::vector<Successors>& cfg,
                     const std::vector<std::optional<State>>& incoming, Findings& findings) {
    const auto& function = module.functions[id];
    for (Id block = 0; block < function.blocks.size() && !findings.full(); ++block) {
        if (!incoming[block]) continue;
        const auto& code = function.blocks[block].code;
        auto state = *incoming[block];
        bool reaches_terminator = true;
        const auto last = static_cast<Id>(code.size() - 1);
        for (Id pc = 0; pc < last && reaches_terminator; ++pc) {
            const auto step = transfer(module, function, code[pc], state);
            findings.trap(id, block, pc, step.trap, false);
            reaches_terminator = step.continues;
        }
        if (!reaches_terminator || code.back().op != O::FJP) continue;
        const auto targets = cfg[block].targets();
        const auto choices = feasible_edges(O::FJP, targets.size(), state);
        if (choices.size() == 1 && !incoming[targets[1 - choices.front()]])
            findings.branch(id, block, last, choices.front() == 1);
    }
}

} // namespace

void register_diagnostics(sh_context* context) {
    for (const auto& descriptor : catalog)
        p8code::require(sh_diag_register(context, &descriptor), "cannot register Pascal-P8 diagnostic catalog");
}

void analyze(sh_context* context, const Module& module, const InstructionLocations& locations) {
    wetstone::Budget budget{module_work_limit};
    Findings findings(context, locations);
    for (Id id = 0; id < module.functions.size() && !budget.exhausted() && !findings.full(); ++id) {
        const auto& function = module.functions[id];
        const auto cfg = control_flow(module, function, budget);
        if (cfg.empty()) continue;
        if (id == module.entry) trace_entry(module, id, cfg, findings);
        const auto incoming = solve(module, function, cfg, budget);
        if (!incoming.empty()) report_fixpoint(module, id, cfg, incoming, findings);
    }
}

} // namespace pascalp8::detail
