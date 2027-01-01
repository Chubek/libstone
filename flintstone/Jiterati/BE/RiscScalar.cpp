#include "RiscScalar.hpp"

#include <sstream>

namespace jiterati::be::risc {
namespace {

bool fits_scalar(Type type) {
    return type.is_void() || type == Type::i1() || type == Type::i32() ||
           type == Type::i64() || type.is_pointer();
}

bool wide(Type type) { return type == Type::i64() || type.is_pointer(); }

bool symbol(std::string const& name) {
    constexpr char first[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_.$";
    return !name.empty() && std::string_view(first).find(name[0]) != std::string_view::npos &&
           name.find_first_not_of(std::string(first) + "0123456789") == std::string::npos;
}

std::uint64_t integer(MachineOperand const& operand) {
    return std::visit([](auto value) -> std::uint64_t {
        if constexpr (std::is_integral_v<decltype(value)>) return static_cast<std::uint64_t>(value);
        if constexpr (std::is_same_v<decltype(value), std::nullptr_t>) return 0;
        throw std::invalid_argument("expected integer immediate");
    }, operand.immediate);
}

std::int64_t signed_word(std::uint64_t value) {
    if (value <= INT64_MAX) return static_cast<std::int64_t>(value);
    return -1 - static_cast<std::int64_t>(~value);
}

class Emitter {
public:
    Emitter(MachineFunction const& function, ISA isa) : fn_(function), arm_(isa == ISA::AArch64) {}

    std::string run() {
        if (!symbol(fn_.name) || !fits_scalar(fn_.return_type) || fn_.blocks.empty()) {
            fail("unsupported function signature or symbol");
        }
        if (fn_.parameters.size() > 8) fail("stack arguments are not supported");
        if (fn_.stack_size < 16 || fn_.stack_size > 2032 || fn_.stack_size % 16) fail("invalid frame size");
        for (auto const& block : fn_.blocks) {
            if (!blocks_.emplace(block.id, &block).second) fail("duplicate block ID");
        }

        out_ << ".text\n.p2align 2\n.globl " << fn_.name << '\n' << fn_.name << ":\n";
        out_ << (arm_ ? "  sub sp, sp, #" : "  addi sp, sp, -") << fn_.stack_size << '\n';
        stack_store(arm_ ? "x30" : "ra", 0);
        for (std::size_t i = 0; i < fn_.parameters.size(); ++i) save(fn_.parameters[i], argument(i));

        for (auto const& block : fn_.blocks) {
            if (block.instructions.empty() || !block.instructions.back().is_terminator) {
                fail("unterminated block " + block.label);
            }
            out_ << label(block.id) << ":\n";
            for (auto const& inst : block.instructions) instruction(block.id, inst);
        }
        return out_.str();
    }

private:
    [[noreturn]] void fail(std::string const& message) const {
        throw std::invalid_argument(std::string(arm_ ? "AArch64 " : "RV64 ") + fn_.name + ": " + message);
    }

    std::string label(std::uint32_t id) const { return ".Ljiterati_" + fn_.name + "_" + std::to_string(id); }
    std::string argument(std::size_t i) const { return (arm_ ? "x" : "a") + std::to_string(i); }

    std::string sized(std::string reg, Type type) const {
        if (arm_ && !wide(type)) reg[0] = 'w';
        return reg;
    }

    void line(std::string_view op, std::initializer_list<std::string> operands) {
        out_ << "  " << op;
        char const* separator = " ";
        for (auto const& operand : operands) {
            out_ << separator << operand;
            separator = ", ";
        }
        out_ << '\n';
    }

    std::string slot_address(std::size_t offset) const {
        return arm_ ? "[sp, #" + std::to_string(offset) + "]" : std::to_string(offset) + "(sp)";
    }

    std::size_t slot(MachineOperand const& operand) {
        auto* location = fn_.location(operand);
        if (!location || location->kind != MachineLocation::Kind::Stack || location->stack_offset < 8 ||
            static_cast<std::size_t>(location->stack_offset) > fn_.stack_size - 8 ||
            location->stack_offset % 8) fail("invalid stack location for " + operand.text);
        return static_cast<std::size_t>(location->stack_offset);
    }

    void stack_store(std::string const& reg, std::size_t offset) {
        line(arm_ ? "str" : "sd", {reg, slot_address(offset)});
    }
    void stack_load(std::string const& reg, std::size_t offset) {
        line(arm_ ? "ldr" : "ld", {reg, slot_address(offset)});
    }

    void imm(std::uint64_t bits, std::string const& reg, Type type) {
        if (type == Type::i1()) bits &= 1;
        if (type == Type::i32()) {
            bits &= UINT32_MAX;
            if (!arm_ && (bits & (std::uint64_t{1} << 31))) bits |= ~std::uint64_t{UINT32_MAX};
        }
        if (!arm_) {
            line("li", {reg, std::to_string(signed_word(bits))});
            return;
        }
        auto number = "#" + std::to_string(bits & 0xffff);
        line("movz", {reg, number});
        for (unsigned shift = 16; shift < 64; shift += 16) {
            auto chunk = (bits >> shift) & 0xffff;
            if (chunk) line("movk", {reg, "#" + std::to_string(chunk), "lsl #" + std::to_string(shift)});
        }
    }

    void load(MachineOperand const& operand, std::string const& reg) {
        if (!fits_scalar(operand.type) || operand.type.is_void()) fail("unsupported operand type");
        if (operand.kind == MachineOperandKind::Immediate) imm(integer(operand), reg, operand.type);
        else stack_load(reg, slot(operand));
    }

    void save(MachineOperand const& operand, std::string const& reg) {
        if (!fits_scalar(operand.type) || operand.type.is_void()) fail("unsupported result type");
        if (operand.type == Type::i1()) {
            auto narrowed = sized(reg, operand.type);
            line(arm_ ? "and" : "andi", {narrowed, narrowed, arm_ ? "#1" : "1"});
        } else if (operand.type == Type::i32()) {
            if (arm_) line("mov", {sized(reg, operand.type), sized(reg, operand.type)});
            else line("addiw", {reg, reg, "0"});
        }
        stack_store(reg, slot(operand));
    }

    void edge(std::uint32_t from, MachineOperand const& target) {
        auto found = blocks_.find(target.index);
        if (target.kind != MachineOperandKind::Block || found == blocks_.end()) fail("invalid branch target");
        std::vector<MachineOperand const*> phis;
        for (auto const& inst : found->second->instructions) {
            if (inst.opcode != "phi") continue;
            auto const& ops = inst.operands;
            MachineOperand const* input = nullptr;
            if (ops.size() < 3 || ops.size() % 2 == 0) fail("invalid phi operands");
            for (std::size_t i = 1; i < ops.size(); i += 2) {
                if (ops[i].kind == MachineOperandKind::Block && ops[i].index == from) input = &ops[i + 1];
            }
            if (!input) fail("missing phi input");
            load(*input, r0_);
            stack_store(r0_, fn_.stack_size - 8 * (phis.size() + 1));
            phis.push_back(&ops.front());
        }
        for (std::size_t i = 0; i < phis.size(); ++i) {
            stack_load(r0_, fn_.stack_size - 8 * (i + 1));
            save(*phis[i], r0_);
        }
        line(arm_ ? "b" : "j", {label(target.index)});
    }

    void comparison(std::string const& op, Type type) {
        if (arm_) {
            line("cmp", {sized(r1_, type), sized(r2_, type)});
            line("cset", {sized(r0_, Type::i1()), op.substr(5)});
            return;
        }
        if (op == "seq" || op == "sne") {
            line("xor", {r0_, r1_, r2_});
            line(op == "seq" ? "seqz" : "snez", {r0_, r0_});
            return;
        }
        bool unsigned_order = op == "sltu" || op.front() == 'u';
        bool swap = op == "sgt" || op == "ugt" || op == "sle" || op == "ule";
        line(unsigned_order ? "sltu" : "slt", {r0_, swap ? r2_ : r1_, swap ? r1_ : r2_});
        if (op == "sle" || op == "ule" || op == "sge" || op == "uge") line("xori", {r0_, r0_, "1"});
    }

    void trap() {
        if (arm_) line("brk", {"#0"});
        else line("unimp", {});
    }

    void guard_arithmetic(Opcode op, Type type) {
        auto a = sized(r1_, type);
        auto b = sized(r2_, type);
        auto width = wide(type) ? 64 : type == Type::i1() ? 1 : 32;
        if (op == Opcode::Shl || op == Opcode::LShr || op == Opcode::AShr) {
            if (arm_) {
                line("cmp", {b, "#" + std::to_string(width)});
                line("b.lo", {"1f"});
            } else {
                line("sltiu", {r3_, b, std::to_string(width)});
                line("bnez", {r3_, "1f"});
            }
            trap();
            out_ << "1:\n";
        }
        bool signed_division = op == Opcode::SDiv || op == Opcode::SRem;
        if (signed_division || op == Opcode::UDiv || op == Opcode::URem) {
            line(arm_ ? "cbnz" : "bnez", {b, "1f"});
            trap();
            out_ << "1:\n";
        }
        if (signed_division) {
            auto limit = sized(r3_, type);
            auto skip_if_different = [&](std::string const& reg) {
                if (arm_) {
                    line("cmp", {reg, limit});
                    line("b.ne", {"1f"});
                } else {
                    line("bne", {reg, limit, "1f"});
                }
            };
            imm(UINT64_MAX, r3_, type);
            skip_if_different(b);
            imm(std::uint64_t{1} << (width - 1), r3_, type);
            skip_if_different(a);
            trap();
            out_ << "1:\n";
        }
    }

    void arithmetic(MachineInstruction const& inst) {
        auto const& op = inst.opcode;
        auto const& dest = inst.operands.at(0);
        auto const& left = inst.operands.at(1);
        bool unary = inst.operands.size() == 2;
        auto type = left.type;
        auto a = sized(r1_, type);
        auto b = sized(r2_, type);
        auto d = sized(r0_, dest.type);
        load(left, r1_);
        if (!unary) load(inst.operands.at(2), r2_);
        if (op == "mov" || op == "mv" || op == "li") {
            save(dest, r1_);
            return;
        }
        if (op == "zext" || op == "sext" || op == "trunc") {
            if (op == "sext" && type == Type::i1()) {
                line("neg", {r1_, r1_});
            } else if (wide(dest.type) && type == Type::i32()) {
                if (op == "sext" && arm_) line("sxtw", {r1_, a});
                if (op == "zext" && !arm_) {
                    line("slli", {r1_, r1_, "32"});
                    line("srli", {r1_, r1_, "32"});
                }
            }
            save(dest, r1_);
            return;
        }
        if (type == Type::i1() &&
            (op == "cset.lt" || op == "cset.le" || op == "cset.gt" || op == "cset.ge" ||
             op == "slt" || op == "sle" || op == "sgt" || op == "sge" ||
             op == "sdiv" || op == "srem" || op == "div" || op == "rem" || op == "asr" || op == "sra")) {
            fail("signed arithmetic on i1 requires legalization");
        }
        if (inst.operation) guard_arithmetic(*inst.operation, type);
        if (inst.operation && *inst.operation >= Opcode::ICmpEq && *inst.operation <= Opcode::ICmpUGe) {
            comparison(op, type);
        } else if (op == "srem" || op == "urem") {
            line(op == "srem" ? "sdiv" : "udiv", {d, a, b});
            line("msub", {d, d, b, a});
        } else {
            std::string mnemonic = op;
            if (!arm_ && type == Type::i32() &&
                (op == "add" || op == "sub" || op == "mul" || op == "div" || op == "divu" ||
                 op == "rem" || op == "remu" || op == "sll" || op == "srl" || op == "sra" || op == "neg")) {
                mnemonic += 'w';
            }
            if (unary) line(mnemonic, {d, a});
            else line(mnemonic, {d, a, b});
        }
        save(dest, r0_);
    }

    void memory(MachineInstruction const& inst) {
        bool read = inst.opcode == "load";
        auto const& address = inst.operands.at(read ? 1 : 0);
        auto const& value = inst.operands.at(read ? 0 : 1);
        if (!address.type.is_pointer() || !fits_scalar(value.type) || value.type.is_void()) {
            fail("unsupported load or store type");
        }
        load(address, r1_);
        auto reg = sized(r0_, value.type);
        if (!read) load(value, r0_);
        std::string op;
        if (arm_) {
            op = read ? "ldr" : "str";
            if (value.type == Type::i1()) op += 'b';
        } else if (wide(value.type)) {
            op = read ? "ld" : "sd";
        } else if (value.type == Type::i32()) {
            op = read ? "lw" : "sw";
        } else {
            op = read ? "lbu" : "sb";
        }
        line(op, {reg, arm_ ? "[" + r1_ + "]" : "0(" + r1_ + ")"});
        if (read) save(value, r0_);
    }

    void instruction(std::uint32_t block, MachineInstruction const& inst) {
        auto const& op = inst.opcode;
        auto const& ops = inst.operands;
        if (op == "phi") return;
        if (op == "ret") {
            if (!ops.empty()) load(ops.at(0), argument(0));
            stack_load(arm_ ? "x30" : "ra", 0);
            out_ << (arm_ ? "  add sp, sp, #" : "  addi sp, sp, ") << fn_.stack_size << "\n  ret\n";
        } else if (op == "b" || op == "j") {
            edge(block, ops.at(0));
        } else if (op == "cbnz" || op == "bnez") {
            load(ops.at(0), r0_);
            line(arm_ ? "cbz" : "beqz", {r0_, "1f"});
            edge(block, ops.at(1));
            out_ << "1:\n";
            edge(block, ops.at(2));
        } else if (op == "call") {
            if (ops.empty() || ops.back().kind != MachineOperandKind::Symbol || !symbol(ops.back().text)) {
                fail("unsupported call target");
            }
            std::size_t first = ops.front().is_def ? 1 : 0;
            if (ops.size() - first - 1 > 8) fail("stack call arguments are not supported");
            for (std::size_t i = first; i + 1 < ops.size(); ++i) load(ops[i], argument(i - first));
            line(arm_ ? "bl" : "call", {ops.back().text});
            if (first) save(ops.front(), argument(0));
        } else if (op == "select" || op == "csel") {
            load(ops.at(1), r0_);
            load(ops.at(2), r1_);
            load(ops.at(3), r2_);
            if (arm_) {
                auto result_type = ops.at(0).type;
                line("cmp", {r0_, "#0"});
                line("csel", {sized(r2_, result_type), sized(r1_, result_type), sized(r2_, result_type), "ne"});
            } else {
                line("beqz", {r0_, "1f"});
                line("mv", {r2_, r1_});
                out_ << "1:\n";
            }
            save(ops.at(0), r2_);
        } else if (op == "load" || op == "store") {
            memory(inst);
        } else if (op == "nop") {
            line("nop", {});
        } else if (op == "unreachable") {
            trap();
        } else if (!ops.empty() && ops.front().is_def && (ops.size() == 2 || ops.size() == 3)) {
            arithmetic(inst);
        } else {
            fail("unsupported selected instruction " + op);
        }
    }

    MachineFunction const& fn_;
    bool arm_;
    std::string r0_ = arm_ ? "x9" : "t0";
    std::string r1_ = arm_ ? "x10" : "t1";
    std::string r2_ = arm_ ? "x11" : "t2";
    std::string r3_ = arm_ ? "x12" : "t3";
    std::ostringstream out_;
    std::unordered_map<std::uint32_t, MachineBlock const*> blocks_;
};

} // namespace

void allocate(MachineFunction& function) {
    std::size_t next = 8; // Return address at slot zero.
    std::size_t phi_slots = 0;
    auto place = [&](MachineOperand const& operand) {
        if ((operand.kind == MachineOperandKind::Parameter || operand.kind == MachineOperandKind::VirtualRegister) &&
            !function.location(operand)) {
            function.allocations.emplace(operand.key(), MachineLocation{
                MachineLocation::Kind::Stack, {}, static_cast<std::int32_t>(next), operand.type});
            next += 8;
        }
    };
    for (auto const& parameter : function.parameters) place(parameter);
    for (auto const& block : function.blocks) {
        std::size_t phis = 0;
        for (auto const& inst : block.instructions) {
            for (auto const& operand : inst.operands) place(operand);
            if (inst.opcode == "phi") ++phis;
        }
        phi_slots = std::max(phi_slots, phis);
    }
    function.stack_size = (next + 8 * phi_slots + 15) & ~std::size_t{15};
}

std::string emit(MachineFunction const& function, ISA isa) { return Emitter(function, isa).run(); }

} // namespace jiterati::be::risc
