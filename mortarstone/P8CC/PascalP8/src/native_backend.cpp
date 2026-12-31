#include <pascalp8/native.hpp>

#include <p8code/object.hpp>
#include <Backend.h>

#include "../native/trap.h"

#include <array>
#include <deque>
#include <string_view>
#include <utility>

namespace pascalp8 {
namespace {

using p8code::Id;
using p8code::Kind;
using p8code::Opcode;
using p8code::Overflow;
using p8code::Predicate;
using p8code::Type;
using p8code::Word;
using p8code::require;
using Value = ArchMLValue;
using Values = std::vector<Value>;
constexpr Value absent = ARCHML_MIR_NONE;
// P8 scalar stack values are always carried in canonical low-width bit
// patterns. Only operations that interpret signedness extend the sign.
constexpr auto i64 = ARCHML_MIR_I64;
constexpr auto ptr = ARCHML_MIR_PTR;
constexpr auto unit = ARCHML_MIR_VOID;
constexpr char entry_symbol[] = "pascalp8_entry";
constexpr char trap_symbol[] = "pascalp8_native_trap";

bool is_signed(const Type& type) { return type.kind == Kind::sint; }

struct Block {
    Values params;
    std::vector<ArchMLMIRInst> instructions;
    ArchMLMIRTerm term{};
};

struct Function {
    std::vector<ArchMLMIRType> types;
    std::vector<ArchMLMIRLocal> locals;
    std::vector<Block> blocks;
    std::vector<ArchMLMIRBlock> views;
    // MIR borrows operand arrays; appending new arrays never moves old ones.
    std::deque<Values> operands;
    std::array<Id, PASCALP8_TRAP_COUNT> traps{};
    Id current = 0;

    explicit Function(std::size_t count) : blocks(count) {
        traps.fill(p8code::none);
    }

    Value value(ArchMLMIRType type = i64) {
        // The AMD64 provider has 4096 SSA homes per function.
        require(types.size() < 4096, "native SSA value limit (4096) exceeded");
        const auto id = static_cast<Value>(types.size());
        types.push_back(type);
        return id;
    }

    Id block() {
        require(blocks.size() < ARCHML_MIR_MAX_BLOCKS, "native block limit exceeded");
        const auto index = static_cast<Id>(blocks.size());
        blocks.emplace_back();
        return index;
    }

    const Value* borrow(const Values& args) {
        if (args.empty()) return nullptr;
        return operands.emplace_back(args).data();
    }

    void emit(ArchMLMIRInst inst) { blocks[current].instructions.push_back(inst); }

    Value op(ArchMLMIROpcode operation, Value a, Value b = absent,
             Word imm = 0, ArchMLMIRType type = i64) {
        const auto dst = value(type);
        emit({operation, dst, a, b, imm, nullptr, nullptr, 0});
        return dst;
    }

    Value constant(Word bits) { return op(ARCHML_MIR_CONST, absent, absent, bits); }

    Value narrow(Value x, const Type& type) {
        return type.arg == 64 ? x : op(ARCHML_MIR_ZEXT, x, absent, type.arg);
    }

    Value extend(Value x, const Type& type) {
        return !is_signed(type) || type.arg == 64 ? x : op(ARCHML_MIR_SEXT, x, absent, type.arg);
    }

    Value neg(Value x) { return op(ARCHML_MIR_SUB, constant(0), x); }
    Value invert(Value condition) { return op(ARCHML_MIR_XOR, condition, constant(1)); }
    Value negative(Value x) { return op(ARCHML_MIR_SLT, x, constant(0)); }

    Value select(Value condition, Value yes, Value no) {
        // All conditions are 0/1; its negation is either zero or all ones.
        const auto difference = op(ARCHML_MIR_XOR, yes, no);
        const auto delta = op(ARCHML_MIR_AND, neg(condition), difference);
        return op(ARCHML_MIR_XOR, no, delta);
    }

    void jump(Id target, const Values& args = {}) {
        blocks[current].term = {ARCHML_MIR_BR, absent, {target, borrow(args), args.size()}, {}};
    }

    void branch(Value condition, Id yes, Id no, const Values& yes_args = {}, const Values& no_args = {}) {
        blocks[current].term = {ARCHML_MIR_CBR, condition,
                                {yes, borrow(yes_args), yes_args.size()}, {no, borrow(no_args), no_args.size()}};
    }

    void ret(Value result = absent) { blocks[current].term = {ARCHML_MIR_RETURN, result, {}, {}}; }

    Value call(const char* symbol, const Values& args, bool result) {
        const auto dst = result ? value() : absent;
        emit({ARCHML_MIR_CALL, dst, absent, absent, 0, symbol, borrow(args), args.size()});
        return dst;
    }

    void trap(pascalp8_trap_kind kind, Word detail = 0) {
        call(trap_symbol, {constant(kind), constant(detail)}, false);
        // Also terminate if an embedding provides a faulty returning hook.
        blocks[current].term = {ARCHML_MIR_TRAP, absent, {}, {}};
    }

    void guard(Value bad, pascalp8_trap_kind kind) {
        const auto next = block();
        auto& failure = traps[kind];
        if (failure == p8code::none) {
            failure = block();
            const auto prior = std::exchange(current, failure);
            trap(kind);
            current = prior;
        }
        branch(bad, failure, next);
        current = next;
    }

    Value less(Value x, Value y, bool sign) {
        return op(sign ? ARCHML_MIR_SLT : ARCHML_MIR_ULT, x, y);
    }

    Value compare(const Type& type, Predicate predicate, Value x, Value y) {
        if (predicate == Predicate::eq || predicate == Predicate::ne) {
            const auto equal = op(ARCHML_MIR_EQ, x, y);
            return predicate == Predicate::eq ? equal : invert(equal);
        }
        const auto left = extend(x, type), right = extend(y, type);
        switch (predicate) {
        case Predicate::lt: return less(left, right, is_signed(type));
        case Predicate::le: return invert(less(right, left, is_signed(type)));
        case Predicate::gt: return less(right, left, is_signed(type));
        case Predicate::ge: return invert(less(left, right, is_signed(type)));
        default: throw p8code::Error("invalid native comparison");
        }
    }

    Value arithmetic(const Type& type, ArchMLMIROpcode operation, Overflow mode,
                     Value x, Value y) {
        const auto result = narrow(op(operation, x, y), type);
        if (mode == Overflow::wrap) return result;

        const auto high = Word{1} << (type.arg - 1);
        const auto max = p8code::mask(type.arg);
        Value bad, low;
        if (is_signed(type)) {
            const auto nx = negative(extend(x, type)), ny = negative(extend(y, type));
            const auto signs_differ = op(ARCHML_MIR_XOR, nx, ny);
            if (operation == ARCHML_MIR_MUL) {
                low = signs_differ;
                const auto ax = select(nx, narrow(neg(x), type), x);
                const auto ay = select(ny, narrow(neg(y), type), y);
                const auto limit = select(low, constant(high), constant(high - 1));
                // MIR unsigned division by zero is total and returns UINT64_MAX;
                // therefore a zero multiplier correctly never signals overflow.
                bad = less(op(ARCHML_MIR_DIV_U, limit, ay), ax, false);
            } else {
                low = nx;
                const auto nr = negative(extend(result, type));
                const auto possibly_overflow = operation == ARCHML_MIR_ADD
                    ? invert(signs_differ) : signs_differ;
                bad = op(ARCHML_MIR_AND, possibly_overflow, op(ARCHML_MIR_XOR, nx, nr));
            }
        } else {
            low = constant(operation == ARCHML_MIR_SUB);
            switch (operation) {
            case ARCHML_MIR_ADD: bad = less(op(ARCHML_MIR_SUB, constant(max), y), x, false); break;
            case ARCHML_MIR_SUB: bad = less(x, y, false); break;
            default: bad = less(op(ARCHML_MIR_DIV_U, constant(max), y), x, false); break;
            }
        }

        if (mode == Overflow::checked) {
            guard(bad, PASCALP8_TRAP_INTEGER_OVERFLOW);
            return result;
        }
        const auto lower = constant(is_signed(type) ? high : 0);
        const auto upper = constant(is_signed(type) ? high - 1 : max);
        return select(bad, select(low, lower, upper), result);
    }

    Value divide(const Type& type, bool remainder, Value x, Value y) {
        guard(op(ARCHML_MIR_EQ, y, constant(0)), PASCALP8_TRAP_DIVISION_BY_ZERO);
        if (is_signed(type)) {
            const auto min = constant(Word{1} << (type.arg - 1));
            const auto minus_one = constant(p8code::mask(type.arg));
            const auto bad = op(ARCHML_MIR_AND, op(ARCHML_MIR_EQ, x, min),
                                op(ARCHML_MIR_EQ, y, minus_one));
            guard(bad, PASCALP8_TRAP_DIVISION_OVERFLOW);
            return narrow(op(remainder ? ARCHML_MIR_REM_S : ARCHML_MIR_DIV_S,
                             extend(x, type), extend(y, type)), type);
        }
        return op(remainder ? ARCHML_MIR_REM_U : ARCHML_MIR_DIV_U, x, y);
    }

    Value shift(const Type& type, ArchMLMIROpcode operation, Value x, Value count) {
        const auto in_range = less(count, constant(type.arg), false);
        const auto zero = constant(0);
        const auto operand = operation == ARCHML_MIR_ASHR
            ? op(ARCHML_MIR_SEXT, x, absent, type.arg) : x;
        const auto fallback = operation == ARCHML_MIR_ASHR ? neg(negative(operand)) : zero;
        // P8 overshifts fill with zero or the top bit; MIR masks the count.
        return narrow(select(in_range, op(operation, operand, count), fallback), type);
    }

    Value convert(const Type& from, const Type& to, Overflow mode, Value x) {
        const auto wide = extend(x, from);
        const auto result = narrow(wide, to);
        if (mode == Overflow::wrap) return result;

        const auto high = Word{1} << (to.arg - 1);
        const auto low = is_signed(to) ? -high : 0;
        const auto upper = is_signed(to) ? high - 1 : p8code::mask(to.arg);
        const auto below = is_signed(from) ? less(wide, constant(low), true) : constant(0);
        const auto above = less(constant(upper), wide, is_signed(from) && is_signed(to));
        if (mode == Overflow::checked) {
            guard(op(ARCHML_MIR_OR, below, above), PASCALP8_TRAP_CONVERSION_OVERFLOW);
            return result;
        }
        // A negative signed source treated as unsigned may also compare above
        // the unsigned destination's maximum. The lower clamp takes precedence.
        return select(below, constant(low & p8code::mask(to.arg)),
                      select(above, constant(upper), result));
    }

    ArchMLMIRFunction view(const char* symbol, ArchMLMIRType result, std::size_t arity) {
        views.reserve(blocks.size());
        for (const auto& bb : blocks)
            views.push_back({bb.params.data(), bb.params.size(), bb.instructions.data(),
                             bb.instructions.size(), bb.term});
        return {symbol, result, types.data(), types.size(), arity, views.data(),
                views.size(), locals.data(), locals.size()};
    }
};

void scalar_type(const p8code::Module& module, Id id) {
    require(p8code::scalar(module.types[id]), "native profile requires scalar operand and storage types");
}

void lower_body(const p8code::Module& module, Id index, Function& mir,
                const std::vector<std::string>& symbols) {
    const auto& fn = module.functions[index];
    const auto& sig = module.signatures[fn.signature];
    const auto slots = p8code::frame_types(module, fn);

    for (auto type : sig.params) {
        scalar_type(module, type);
        mir.value();
    }
    for (auto type : sig.results) scalar_type(module, type);
    for (auto type : slots) scalar_type(module, type);
    // P8 verification proves initialization and move legality on every path.
    // TAK can read a slot without clearing bytes that cannot be observed again.
    mir.locals.resize(slots.size(), {8, 8});

    Values addresses;
    for (std::size_t slot = 0; slot < slots.size(); ++slot)
        addresses.push_back(mir.op(ARCHML_MIR_FRAME_ADDR, absent, absent, slot, ptr));
    auto store = [&](Value address, Value x) {
        mir.emit({ARCHML_MIR_STORE, absent, address, x, 0, nullptr, nullptr, 0});
    };
    auto load = [&](Value address) { return mir.op(ARCHML_MIR_LOAD, address); };
    for (Value param = 0; param < sig.params.size(); ++param) store(addresses[param], param);
    // The prologue cannot have incoming edges in MIR. P8 block zero can.
    mir.jump(1);

    for (Id b = 0; b < fn.blocks.size(); ++b) {
        auto& params = mir.blocks[b + 1].params;
        for (const auto& input : fn.blocks[b].input) {
            scalar_type(module, input.type);
            params.push_back(mir.value());
        }
    }

    using O = Opcode;
    for (Id b = 0; b < fn.blocks.size(); ++b) {
        mir.current = b + 1;
        auto stack = mir.blocks[mir.current].params;
        const auto pop = [&]() {
            const auto x = stack.back();
            stack.pop_back();
            return x;
        };
        const auto push = [&](Value x) { stack.push_back(x); };
        const auto& code = fn.blocks[b].code;
        for (std::size_t pc = 0; pc < code.size(); ++pc) {
            const auto& inst = code[pc];
            const auto a = [&] { return p8code::arg(inst, 0); };
            const auto s = [&] { return p8code::arg(inst, 1); };
            const auto& types = module.types;
            const auto mode = [&] { return p8code::overflow(s()); };
            const auto operate = [&](ArchMLMIROpcode op) {
                const auto y = pop(), x = pop();
                push(mir.op(op, x, y));
            };
            try {
                switch (inst.op) {
                case O::NOP: break;
                case O::LDC:
                    scalar_type(module, a());
                    push(mir.constant(module.constants[s()].bits));
                    break;
                case O::LDI: push(mir.constant(static_cast<Word>(inst.args[1]) & p8code::mask(types[a()].arg))); break;
                case O::DUP: case O::CLONE: push(stack.back()); break;
                case O::POP: case O::DROP: pop(); break;
                case O::SWAP: std::iter_swap(stack.end() - 2, stack.end() - 1); break;
                case O::ROT: std::rotate(stack.end() - 3, stack.end() - 2, stack.end()); break;
                case O::LOD: case O::TAK: push(load(addresses[s()])); break;
                case O::STR: store(addresses[s()], pop()); break;
                case O::REPL: {
                    const auto incoming = pop();
                    push(load(addresses[s()]));
                    store(addresses[s()], incoming);
                    break;
                }
                case O::LDA: push(addresses[s()]); break;
                case O::P_LOD: case O::P_TAK: push(load(pop())); break;
                case O::P_STR: case O::P_REPL: {
                    const auto incoming = pop(), address = pop();
                    if (inst.op == O::P_REPL) push(load(address));
                    store(address, incoming);
                    break;
                }
                case O::ADD: case O::SUB: case O::MUL: {
                    const auto y = pop(), x = pop();
                    const auto op = inst.op == O::ADD ? ARCHML_MIR_ADD
                        : inst.op == O::SUB ? ARCHML_MIR_SUB : ARCHML_MIR_MUL;
                    push(mir.arithmetic(types[a()], op, mode(), x, y));
                    break;
                }
                case O::NEG: case O::ABS: {
                    const auto x = pop();
                    if (inst.op == O::ABS && !is_signed(types[a()])) {
                        push(x);
                        break;
                    }
                    const auto result = mir.arithmetic(types[a()], ARCHML_MIR_SUB, mode(), mir.constant(0), x);
                    push(inst.op == O::ABS
                         ? mir.select(mir.negative(mir.extend(x, types[a()])), result, x) : result);
                    break;
                }
                case O::INC: case O::DEC: {
                    const auto op = inst.op == O::INC ? ARCHML_MIR_ADD : ARCHML_MIR_SUB;
                    push(mir.arithmetic(types[a()], op, mode(), pop(), mir.constant(1)));
                    break;
                }
                case O::DIV: case O::REM: {
                    const auto y = pop(), x = pop();
                    push(mir.divide(types[a()], inst.op == O::REM, x, y));
                    break;
                }
                case O::BAND: operate(ARCHML_MIR_AND); break;
                case O::BOR: operate(ARCHML_MIR_OR); break;
                case O::BXOR: operate(ARCHML_MIR_XOR); break;
                case O::BNOT: push(mir.op(ARCHML_MIR_XOR, pop(), mir.constant(p8code::mask(types[a()].arg)))); break;
                case O::SHL: case O::SHR: {
                    const auto count = pop(), x = pop();
                    const auto op = inst.op == O::SHL ? ARCHML_MIR_SHL
                        : s() ? ARCHML_MIR_ASHR : ARCHML_MIR_LSHR;
                    push(mir.shift(types[a()], op, x, count));
                    break;
                }
                case O::CMP: {
                    const auto y = pop(), x = pop();
                    push(mir.compare(types[a()], static_cast<Predicate>(s()), x, y));
                    break;
                }
                case O::CONV:
                    push(mir.convert(types[a()], types[s()], p8code::overflow(p8code::arg(inst, 2)), pop()));
                    break;
                case O::ORD:
                    require(a() == p8code::boolean, "native ORD supports boolean only");
                    break;
                case O::CHK: {
                    const auto x = pop();
                    const auto lower = mir.constant(module.constants[s()].bits);
                    const auto upper = mir.constant(module.constants[p8code::arg(inst, 2)].bits);
                    const auto below = mir.compare(types[a()], Predicate::lt, x, lower);
                    const auto above = mir.compare(types[a()], Predicate::lt, upper, x);
                    mir.guard(mir.op(ARCHML_MIR_OR, below, above), PASCALP8_TRAP_RANGE);
                    push(x);
                    break;
                }
                case O::UJP: mir.jump(a() + 1, stack); break;
                case O::FJP: mir.branch(pop(), s() + 1, a() + 1, stack, stack); break;
                case O::XJP: {
                    const auto x = pop();
                    const auto& table = fn.case_tables[a()];
                    for (std::size_t i = 0; i + 1 < table.size(); ++i) {
                        const auto next = mir.block();
                        const auto match = mir.op(ARCHML_MIR_EQ, x, mir.constant(i));
                        mir.branch(match, table[i] + 1, next, stack);
                        mir.current = next;
                    }
                    mir.jump(table.back() + 1, stack);
                    break;
                }
                case O::CAL: {
                    const auto& target = module.signatures[module.functions[a()].signature];
                    const auto first = stack.end() - static_cast<std::ptrdiff_t>(target.params.size());
                    const Values args(first, stack.end());
                    stack.erase(first, stack.end());
                    const auto result = mir.call(symbols[a()].c_str(), args, !target.results.empty());
                    if (result != absent) push(result);
                    break;
                }
                case O::RET: case O::STP: mir.ret(stack.empty() ? absent : pop()); break;
                case O::TRAP: mir.trap(PASCALP8_TRAP_EXPLICIT, a()); break;
                default: throw p8code::Error("unsupported native opcode " + std::string(p8code::lookup(inst.op)->name));
                }
            } catch (const p8code::Error& error) {
                throw p8code::Error("function " + std::to_string(index) + ", block " + std::to_string(b)
                                    + ", instruction " + std::to_string(pc) + ": " + error.what());
            }
        }
    }
}

void lower_entry(const p8code::Signature& sig, const p8code::Module& module,
                 Function& mir, const char* symbol) {
    Values args;
    for (std::size_t i = 0; i < sig.params.size(); ++i) args.push_back(mir.value());
    for (std::size_t i = 0; i < sig.params.size(); ++i) {
        const auto& type = module.types[sig.params[i]];
        if (type.arg < 64) {
            const auto valid = mir.op(ARCHML_MIR_EQ, args[i], mir.narrow(args[i], type));
            mir.guard(mir.invert(valid), PASCALP8_TRAP_ENTRY_ABI);
        }
    }
    const auto result = mir.call(symbol, args, !sig.results.empty());
    mir.ret(result == absent ? mir.constant(0) : result);
}

struct Artifact {
    ArchMLBackendArtifact data{};
    ~Artifact() { archml_backend_artifact_destroy(&data); }
};

} // namespace

std::string compile_native(std::span<const std::uint8_t> p8) {
    const auto module = p8code::load_verified(p8);
    const auto canonical = p8code::encode(module);
    require(std::ranges::equal(p8, canonical), "noncanonical P8 object encoding");
    require(module.required == 1, "native profile supports only the base P8 feature set");
    require(module.globals.empty() && module.tls.empty() && module.tasklocals.empty()
            && !p8code::extended_manifest(module), "native profile does not support storage or manifest extensions");
    require(std::string_view(archml_backend_target()) == "AMD64/SysVAMD64",
            "native P8 requires the generated ArchML AMD64/SysVAMD64 provider");

    std::vector<std::string> symbols;
    for (Id i = 0; i < module.functions.size(); ++i) {
        const auto& fn = module.functions[i];
        const auto& sig = module.signatures[fn.signature];
        require(fn.captures.empty() && !fn.async, "native profile requires synchronous functions without captures");
        require(sig.params.size() <= ARCHML_MIR_MAX_PARAMS && sig.results.size() <= 1,
                "native ABI supports at most 128 parameters and one result");
        require(fn.blocks.size() < ARCHML_MIR_MAX_BLOCKS, "native block limit exceeded");
        symbols.push_back("pascalp8_native_fn_" + std::to_string(i));
    }

    std::deque<Function> bodies;
    std::vector<ArchMLMIRFunction> functions;
    bool uses_trap = false;
    for (Id i = 0; i < module.functions.size(); ++i) {
        const auto& body = module.functions[i];
        const auto& sig = module.signatures[body.signature];
        auto& mir = bodies.emplace_back(body.blocks.size() + 1);
        lower_body(module, i, mir, symbols);
        functions.push_back(mir.view(symbols[i].c_str(), sig.results.empty() ? unit : i64, sig.params.size()));
    }
    const auto& sig = module.signatures[module.functions[module.entry].signature];
    auto& entry = bodies.emplace_back(1);
    lower_entry(sig, module, entry, symbols[module.entry].c_str());
    functions.push_back(entry.view(entry_symbol, i64, sig.params.size()));
    for (const auto& function : bodies)
        for (const auto& block : function.blocks) uses_trap |= block.term.kind == ARCHML_MIR_TRAP;

    const ArchMLMIRType trap_params[] = {i64, i64};
    const ArchMLMIRImport trap_import{trap_symbol, unit, trap_params, 2};
    const ArchMLMIRModule mir{ARCHML_MIR_SCHEMA_VERSION, functions.data(), functions.size(),
                             uses_trap ? &trap_import : nullptr, uses_trap ? 1u : 0u, nullptr, 0};
    Artifact assembly;
    ArchMLBackendDiagnostic diagnostic{};
    if (archml_backend_compile_ex(&mir, nullptr, ARCHML_BACKEND_PIC, &assembly.data, &diagnostic)
        != ARCHML_BACKEND_OK) {
        std::string where;
        if (diagnostic.function != SIZE_MAX) where += " function " + std::to_string(diagnostic.function);
        if (diagnostic.block != SIZE_MAX) where += " MIR block " + std::to_string(diagnostic.block);
        if (diagnostic.instruction != SIZE_MAX) where += " instruction " + std::to_string(diagnostic.instruction);
        throw p8code::Error("ArchML" + where + ": " + diagnostic.message);
    }
    return std::string(assembly.data.data, assembly.data.size);
}

} // namespace pascalp8
