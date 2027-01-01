#include <p8code/vm.hpp>

#include <machina/machina.hpp>

namespace p8code {
namespace detail {
struct MachinaProgram {
    machina::Program code;
};
} // namespace detail
namespace {
using O = Opcode;
using detail::MachinaProgram;
constexpr std::size_t max_call_args = 8;
constexpr Word top_bit = Word{1} << 63;
static_assert(max_stack == 1024); // MachDL stack and slot capacities

const machina::Machine& scalar_machine() {
    static const auto machine = [] {
        std::string source =
#include "machina_scalar.inc"
        ;
        // The embedding supplies a call's result on memory port 0. MachDL
        // declares and performs all operand-stack effects at that boundary.
        for (std::size_t argc = 0; argc <= max_call_args; ++argc) {
            for (std::size_t results = 0; results <= 1; ++results) {
                source += "instruction CALL" + std::to_string(argc) + std::to_string(results)
                    + "(callee:imm) stack " + std::to_string(argc) + " -> "
                    + std::to_string(results) + " {";
                for (std::size_t i = 0; i < argc; ++i)
                    source += "let arg" + std::to_string(i) + " = pop();";
                if (results) source += "push(read(0));";
                source += "next;}\n";
            }
        }
        return machina::Machine::parse(source + "}");
    }();
    return machine;
}

Word sign_bit(const Type& type) {
    return type.kind == Kind::sint ? Word{1} << (type.arg - 1) : 0;
}

bool scalar_types(const Module& m, const std::vector<Id>& types) {
    return std::ranges::all_of(types, [&](Id id) { return scalar(m.types[id]); });
}

// This adapter is only called after P8 verification. Machina additionally
// checks the flattened control flow and each lowered word-stack transition.
std::shared_ptr<const MachinaProgram> lower(const Module& m, Id function) {
    const auto& f = m.functions[function];
    const auto& signature = m.signatures[f.signature];
    if (f.async || !f.captures.empty() || generator_type(m, function) != none ||
        signature.results.size() > 1 || !scalar_types(m, signature.params) ||
        !scalar_types(m, signature.results) || !scalar_types(m, f.locals))
        return {};

    auto lowered = std::make_shared<MachinaProgram>();
    auto& code = lowered->code.code;
    const auto& machine = scalar_machine();
    auto emit = [&](const char* name, std::vector<Word> args = {}) {
        code.push_back({static_cast<std::uint32_t>(machine.opcode(name)), std::move(args)});
    };
    std::vector<Word> offsets;
    Word size = 0;
    for (const auto& b : f.blocks) {
        offsets.push_back(size);
        size += b.code.size();
        if (!std::ranges::all_of(b.input, [&](const StackType& t) { return scalar(m.types[t.type]); }))
            return {};
    }
    code.reserve(size);

    for (const auto& block : f.blocks) for (const auto& inst : block.code) {
        auto a = [&] { return arg(inst, 0); };
        auto b = [&] { return arg(inst, 1); };
        auto type = [&]() -> const Type& { return m.types[a()]; };
        auto name = [&] { return lookup(inst.op)->name.data(); };
        switch (inst.op) {
        case O::NOP: case O::DUP: case O::SWAP: case O::ROT:
        case O::BAND: case O::BOR: case O::BXOR:
            emit(name()); break;
        case O::P_LOD: case O::P_TAK: emit("P_LOD"); break;
        case O::P_STR: emit("P_STR"); break;
        case O::P_REPL: emit("P_REPL"); break;
        case O::POP: case O::DROP: emit("POP"); break;
        case O::LOD: case O::TAK: emit("LOD", {b()}); break;
        case O::STR: case O::REPL: emit(name(), {b()}); break;
        case O::LDA: emit("PUSH", {b()}); break;
        case O::LDC:
            if (!scalar(type())) return {};
            emit("PUSH", {m.constants[b()].bits}); break;
        case O::LDI: emit("PUSH", {static_cast<Word>(inst.args[1]) & mask(type().arg)}); break;
        case O::ORD:
            if (a() != boolean) return {};
            emit("NOP"); break;
        case O::BNOT: emit("BNOT", {mask(type().arg)}); break;
        case O::SHL: emit("SHL", {mask(type().arg), type().arg}); break;
        case O::SHR:
            emit("SHR", {mask(type().arg), type().arg, b() ? Word{1} << (type().arg-1) : 0});
            break;
        case O::MUL:
            if (type().arg == 64 && b() != static_cast<Id>(Overflow::wrap)) return {};
            [[fallthrough]];
        case O::ADD: case O::SUB:
            emit(name(), {mask(type().arg), sign_bit(type()), b()}); break;
        case O::NEG: case O::ABS:
            emit("NEGATE", {mask(type().arg), sign_bit(type()), b(), inst.op == O::ABS}); break;
        case O::INC: case O::DEC:
            emit("OFFSET", {mask(type().arg), sign_bit(type()), b(), inst.op == O::INC ? 1 : ~Word{0}});
            break;
        case O::DIV: case O::REM:
            if (type().kind == Kind::uint && type().arg == 64) return {};
            emit("DIVREM", {mask(type().arg), sign_bit(type()), inst.op == O::REM}); break;
        case O::CMP:
            emit("CMP", {sign_bit(type()), sign_bit(type()) ? 0 : top_bit, b()}); break;
        case O::CONV: {
            const auto& to = m.types[b()];
            emit("CONV", {sign_bit(type()), mask(to.arg), sign_bit(to), arg(inst, 2)});
            break;
        }
        case O::CHK:
            emit("CHK", {sign_bit(type()), sign_bit(type()) ? 0 : top_bit,
                         m.constants[b()].bits, m.constants[arg(inst, 2)].bits});
            break;
        case O::UJP: emit("UJP", {offsets[a()]}); break;
        case O::FJP: emit("FJP", {offsets[a()], offsets[b()]}); break;
        case O::STP: case O::RET: emit(signature.results.empty() ? "RETURN0" : "RETURN1"); break;
        case O::TRAP: emit("TRAP", {a()}); break;
        case O::CAL: {
            const auto& sig = m.signatures[m.functions[a()].signature];
            if (sig.params.size() > max_call_args || sig.results.size() > 1 ||
                !scalar_types(m, sig.params) || !scalar_types(m, sig.results)) return {};
            const auto transition = "CALL" + std::to_string(sig.params.size()) +
                std::to_string(sig.results.size());
            emit(transition.c_str(), {a()});
            break;
        }
        default: return {};
        }
    }
    return lowered;
}
} // namespace

std::optional<std::vector<Value>> Interpreter::execute_machina(
    Id function, const std::vector<Value>& arguments, unsigned depth) {
    try {
        auto cached = machina_programs_.find(function);
        if (cached == machina_programs_.end())
            cached = machina_programs_.emplace(function, lower(m_, function)).first;
        if (!cached->second) return {};
        const auto& program = cached->second->code;
        const auto& machine = scalar_machine();
        machina::Runtime runtime(machine);
        auto& state = runtime.state();
        for (std::size_t i = 0; i < arguments.size(); ++i)
            state.slots[i] = arguments[i].bits;

        machina::interpret(machine, program, runtime, limits_.fuel - steps_,
            [&](const machina::State& current, const machina::Op& op) {
                require(steps_ < limits_.fuel, "instruction fuel exhausted");
                ++steps_;
                const auto& transition = machine.instructions[op.code];
                if (!transition.name.starts_with("CALL")) return;
                const auto id = static_cast<Id>(op.args.front());
                const auto& sig = m_.signatures[m_.functions[id].signature];
                const auto first = current.sp - sig.params.size();
                std::vector<Value> args;
                args.reserve(sig.params.size());
                for (std::size_t i = 0; i < sig.params.size(); ++i)
                    args.emplace_back(sig.params[i], current.stack[first + i]);
                auto result = execute(id, std::move(args), {}, depth + 1);
                if (!result.empty()) current.memory[0] = result.front().bits;
            });

        using machina::Status;
        if (state.status == Status::Halted) {
            const auto& sig = m_.signatures[m_.functions[function].signature];
            std::vector<Value> results;
            if (!sig.results.empty()) results.emplace_back(sig.results.front(), state.result);
            return results;
        }
        if (state.status == Status::Yielded) throw Error("instruction fuel exhausted");
        switch (state.error) {
        case machina::Error::ExplicitTrap:
            throw Error("explicit trap " + std::to_string(state.memory[0]));
        case machina::Error::DivideByZero: throw Error("division by zero");
        case machina::Error::Requirement: {
            const auto& name = machine.instructions[program.code[state.pc].code].name;
            if (name == "DIVREM") throw Error("signed division overflow");
            if (name == "CONV") throw Error("checked conversion overflow");
            if (name == "CHK") throw Error("range check failed");
            throw Error("checked integer overflow");
        }
        default: throw Error("Machina execution failed: " + runtime.describe());
        }
    } catch (const machina::Diagnostic& diagnostic) {
        throw Error(std::string("Machina: ") + diagnostic.what());
    }
}
} // namespace p8code
