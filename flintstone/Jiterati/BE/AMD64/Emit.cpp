#include "Emit.hpp"

#include <limits>
#include <sstream>

namespace jiterati::be::amd64 {
namespace {

// Hardware encoding, independent of the order of the public Reg enum.
enum Gpr : std::uint8_t { A, C, D, B, SP, BP, SI, DI, R8, R9, R10, R11 };

Gpr encoded_register(std::string const& name) {
    static constexpr std::string_view names[] = {"rax", "rcx", "rdx", "rbx", "rsp", "rbp",
                                                "rsi", "rdi", "r8", "r9", "r10", "r11"};
    for (std::size_t i = 0; i < std::size(names); ++i)
        if (names[i] == name) return static_cast<Gpr>(i);
    throw std::runtime_error("amd64: unsupported register " + name);
}

char const* reg(Gpr r, unsigned width) {
    static constexpr char const* names[][12] = {
        {"al", "cl", "dl", "bl", "spl", "bpl", "sil", "dil", "r8b", "r9b", "r10b", "r11b"},
        {"ax", "cx", "dx", "bx", "sp", "bp", "si", "di", "r8w", "r9w", "r10w", "r11w"},
        {"eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi", "r8d", "r9d", "r10d", "r11d"},
        {"rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi", "r8", "r9", "r10", "r11"}
    };
    return names[width == 64 ? 3 : width == 32 ? 2 : width == 16 ? 1 : 0][r];
}

unsigned bits(Type type) {
    if (type == Type::ptr()) return 64;
    if (type.is_int()) return type == Type::i1() ? 1 : static_cast<unsigned>(type.size() * 8);
    throw std::runtime_error("amd64: unsupported scalar type " + type.to_string());
}

std::uint64_t integer_constant(Constant const& value) {
    return std::visit([](auto value) -> std::uint64_t {
        using T = decltype(value);
        if constexpr (std::is_integral_v<T>) return static_cast<std::uint64_t>(value);
        else if constexpr (std::is_same_v<T, std::nullptr_t>) return 0;
        else throw std::runtime_error("amd64: expected a defined integer or pointer constant");
    }, value);
}

struct BinaryOpcode {
    std::string_view name;
    std::uint8_t opcode;
};

struct Condition {
    std::string_view name;
    std::uint8_t opcode;
    bool signed_compare = false;
};

constexpr BinaryOpcode binary_ops[] = {
    {"add", 0x01}, {"sub", 0x29}, {"imul", 0xaf}, {"and", 0x21}, {"or", 0x09}, {"xor", 0x31}
};
constexpr Condition conditions[] = {
    {"sete", 0x94}, {"setne", 0x95}, {"setl", 0x9c, true}, {"setle", 0x9e, true},
    {"setg", 0x9f, true}, {"setge", 0x9d, true},
    {"setb", 0x92}, {"setbe", 0x96}, {"seta", 0x97}, {"setae", 0x93}
};

template<typename Entry, std::size_t N>
Entry const* lookup(Entry const (&table)[N], std::string_view name) {
    for (auto const& entry : table)
        if (entry.name == name) return &entry;
    return nullptr;
}

class Encoder {
public:
    Encoder(MachineFunction const& fn, std::size_t function_index, std::ostream* assembly = nullptr)
        : function_(fn), label_prefix_(".Ljit" + std::to_string(function_index) + "_"), assembly_(assembly) {}

    std::vector<std::uint8_t> run() {
        if (function_.blocks.empty()) fail("function requires an entry block");
        if (!function_.return_type.is_void()) bits(function_.return_type);
        for (auto const& [key, location] : function_.allocations) {
            if (location.kind == MachineLocation::Kind::Stack && location.stack_offset < 0) {
                phi_base_ = std::max(phi_base_, static_cast<std::size_t>(-std::int64_t(location.stack_offset)));
            }
        }
        for (auto const& block : function_.blocks) {
            for (auto const& inst : block.instructions) {
                if (inst.opcode == "phi") phis_[block.id].push_back(&inst);
            }
        }
        if (assembly_) *assembly_ << "global " << function_.name << "\n" << function_.name << ":\n";
        prologue();
        for (auto const& block : function_.blocks) {
            if (!labels_.try_emplace(block.id, code_.size()).second) fail("duplicate basic block id");
            if (assembly_) *assembly_ << label(block.id) << ":\n";
            bool terminated = false;
            for (auto const& inst : block.instructions) {
                if (terminated) fail("instruction follows a terminator");
                emit(block.id, inst);
                terminated = inst.opcode == "ret" || inst.opcode == "jmp" ||
                             inst.opcode == "condbr" || inst.opcode == "ud2";
            }
            if (!terminated) fail("basic block has no supported terminator");
        }
        for (auto const& fixup : fixups_) {
            auto it = labels_.find(fixup.block);
            if (it == labels_.end()) fail("branch targets an unknown basic block");
            patch_jump(fixup.offset, it->second);
        }
        return std::move(code_);
    }

private:
    struct Fixup { std::size_t offset; std::uint32_t block; };
    MachineFunction const& function_;
    std::string label_prefix_;
    std::ostream* assembly_;
    std::vector<std::uint8_t> code_;
    std::map<std::uint32_t, std::size_t> labels_;
    std::vector<Fixup> fixups_;
    std::unordered_map<std::uint32_t, std::vector<MachineInstruction const*>> phis_;
    std::size_t phi_base_ = 0;

    [[noreturn]] void fail(std::string const& reason) const {
        throw std::runtime_error("amd64: " + function_.name + ": " + reason);
    }

    void text(std::string_view op, std::string_view first = {}, std::string_view second = {}) {
        if (!assembly_) return;
        *assembly_ << "  " << op;
        if (!first.empty()) *assembly_ << " " << first;
        if (!second.empty()) *assembly_ << ", " << second;
        *assembly_ << "\n";
    }

    void byte(std::uint8_t value) { code_.push_back(value); }
    void immediate(std::uint64_t value, unsigned size) {
        for (unsigned i = 0; i < size; ++i) byte(static_cast<std::uint8_t>(value >> (i * 8)));
    }

    void rex(bool wide, Gpr src, Gpr dst, bool force = false) {
        unsigned prefix = 0x40 | (wide ? 8 : 0) | (src >= R8 ? 4 : 0) | (dst >= R8 ? 1 : 0);
        if (prefix != 0x40 || force) byte(static_cast<std::uint8_t>(prefix));
    }

    void modrm(unsigned mod, unsigned r, unsigned m) {
        byte(static_cast<std::uint8_t>((mod << 6) | ((r & 7) << 3) | (m & 7)));
    }

    void two_registers(std::string_view op, std::uint8_t encoding, Gpr dst, Gpr src, unsigned width) {
        bool multiply = encoding == 0xaf;
        rex(width == 64, multiply ? dst : src, multiply ? src : dst);
        if (multiply) byte(0x0f);
        byte(encoding);
        modrm(3, multiply ? dst : src, multiply ? src : dst);
        text(op, reg(dst, width), reg(src, width));
    }

    static std::string stack_operand(std::int32_t offset) {
        return "qword ptr [rbp " + std::string(offset < 0 ? "- " : "+ ") +
               std::to_string(offset < 0 ? -static_cast<std::int64_t>(offset) : offset) + "]";
    }

    void stack_move(Gpr r, std::int32_t offset, bool load) {
        rex(true, r, BP);
        byte(load ? 0x8b : 0x89);
        modrm(2, r, BP);
        immediate(static_cast<std::uint32_t>(offset), 4);
        if (load) text("mov", reg(r, 64), stack_operand(offset));
        else text("mov", stack_operand(offset), reg(r, 64));
    }

    void prologue() {
        auto args = native_integer_args();
        if (function_.parameters.size() > args.size()) fail("stack arguments are unsupported");
        if (function_.stack_size) {
            if (function_.stack_size > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()))
                fail("stack frame is too large");
            byte(0x55);
            text("push", "rbp");
            two_registers("mov", 0x89, BP, SP, 64);
            byte(0x48); byte(0x81); byte(0xec);
            immediate(function_.stack_size, 4);
            text("sub", "rsp", std::to_string(function_.stack_size));
        }
        for (auto const& param : function_.parameters) {
            bits(param.type);
            auto incoming = encoded_register(reg_name(args.at(param.index)));
            auto const& location = allocation(param);
            if (location.kind == MachineLocation::Kind::Stack)
                stack_move(incoming, location.stack_offset, false);
            else if (location.kind != MachineLocation::Kind::Register || encoded_register(location.name) != incoming)
                fail("parameter assignment does not preserve the ABI argument register");
        }
    }

    MachineLocation const& allocation(MachineOperand const& operand) {
        auto* location = function_.location(operand);
        if (!location) fail("missing allocation for " + operand.text);
        if (location->kind == MachineLocation::Kind::Stack &&
            (location->stack_offset > -8 ||
             static_cast<std::uint64_t>(-static_cast<std::int64_t>(location->stack_offset)) > function_.stack_size))
            fail("stack assignment outside the frame for " + operand.text);
        return *location;
    }

    void normalize(Gpr r, unsigned width, bool sign_extend = false) {
        if (width == 1) {
            rex(false, A, r);
            byte(0x83);
            modrm(3, 4, r);
            byte(1);
            text("and", reg(r, 32), "1");
            if (sign_extend) {
                rex(false, A, r);
                byte(0xf7);
                modrm(3, 3, r);
                text("neg", reg(r, 32));
            }
        } else if (width == 8 || width == 16) {
            rex(false, r, r, width == 8 && r >= SP);
            byte(0x0f);
            byte(static_cast<std::uint8_t>((sign_extend ? 0xbe : 0xb6) + (width == 16 ? 1 : 0)));
            modrm(3, r, r);
            text(sign_extend ? "movsx" : "movzx", reg(r, 32), reg(r, width));
        }
    }

    void load(MachineOperand const& value, Gpr destination) {
        unsigned width = bits(value.type);
        if (value.kind == MachineOperandKind::Immediate) {
            auto data = integer_constant(value.immediate);
            rex(width == 64, A, destination);
            byte(static_cast<std::uint8_t>(0xb8 | (destination & 7)));
            immediate(data, width == 64 ? 8 : 4);
            text("mov", reg(destination, width == 64 ? 64 : 32),
                 std::to_string(width == 64 ? data : static_cast<std::uint32_t>(data)));
        } else {
            auto const& location = allocation(value);
            if (location.kind == MachineLocation::Kind::Stack) {
                stack_move(destination, location.stack_offset, true);
            } else if (location.kind == MachineLocation::Kind::Register) {
                Gpr source = encoded_register(location.name);
                if (source != destination)
                    two_registers("mov", 0x89, destination, source, width == 64 ? 64 : 32);
            } else {
                fail("unsupported operand location");
            }
        }
        normalize(destination, width);
    }

    void save(MachineOperand const& destination, Gpr source) {
        unsigned width = bits(destination.type);
        normalize(source, width);
        auto const& location = allocation(destination);
        if (location.kind == MachineLocation::Kind::Stack) {
            stack_move(source, location.stack_offset, false);
        } else if (location.kind == MachineLocation::Kind::Register) {
            Gpr target = encoded_register(location.name);
            if (target == B || target == SP || target == BP)
                fail("result assigned to a reserved or nonvolatile register");
            if (target != source)
                two_registers("mov", 0x89, target, source, width == 64 ? 64 : 32);
        } else {
            fail("unsupported result location");
        }
    }

    std::string label(std::uint32_t id) const { return label_prefix_ + std::to_string(id); }

    void jump(MachineOperand const& target, bool conditional) {
        if (target.kind != MachineOperandKind::Block) fail("expected a branch label");
        if (conditional) { byte(0x0f); byte(0x85); }
        else byte(0xe9);
        fixups_.push_back({code_.size(), target.index});
        immediate(0, 4);
        text(conditional ? "jne" : "jmp", label(target.index));
    }

    void patch_jump(std::size_t offset, std::size_t target) {
        auto delta = static_cast<std::int64_t>(target) - static_cast<std::int64_t>(offset + 4);
        if (delta < std::numeric_limits<std::int32_t>::min() ||
            delta > std::numeric_limits<std::int32_t>::max()) fail("branch exceeds rel32 range");
        for (unsigned byte = 0; byte < 4; ++byte)
            code_[offset + byte] = static_cast<std::uint8_t>(static_cast<std::uint32_t>(delta) >> (byte * 8));
    }

    void edge(std::uint32_t source, MachineOperand const& target) {
        auto it = phis_.find(target.index);
        if (it != phis_.end()) {
            auto const& phis = it->second;
            if (phi_base_ > function_.stack_size || phis.size() > (function_.stack_size - phi_base_) / 8) {
                fail("missing parallel-copy workspace for phi nodes");
            }
            auto offset = [&](std::size_t i) { return -static_cast<std::int32_t>(phi_base_ + (i + 1) * 8); };
            for (std::size_t i = 0; i < phis.size(); ++i) {
                auto const& ops = phis[i]->operands;
                if (ops.size() < 3 || ops.size() % 2 == 0 || !ops.front().is_def) fail("invalid phi operands");
                MachineOperand const* input = nullptr;
                for (std::size_t p = 1; p < ops.size(); p += 2) {
                    if (ops[p].kind == MachineOperandKind::Block && ops[p].index == source) input = &ops[p + 1];
                }
                if (!input) fail("missing phi input for predecessor");
                load(*input, A);
                stack_move(A, offset(i), false);
            }
            for (std::size_t i = 0; i < phis.size(); ++i) {
                stack_move(A, offset(i), true);
                save(phis[i]->operands.front(), A);
            }
        }
        jump(target, false);
    }

    void require_operands(MachineInstruction const& inst, std::size_t count, bool has_result = false) {
        if (inst.operands.size() != count ||
            (count && inst.operands.front().is_def != has_result))
            fail("invalid operands for " + inst.opcode);
    }

    void binary(MachineInstruction const& inst, BinaryOpcode const& operation) {
        require_operands(inst, 3, true);
        auto const& operands = inst.operands;
        load(operands[1], A);
        unsigned width = bits(inst.type) == 64 ? 64 : 32;
        auto* rhs_location = function_.location(operands[2]);
        Gpr source = C;
        if (!function_.stack_size && rhs_location && rhs_location->kind == MachineLocation::Kind::Register) {
            source = encoded_register(rhs_location->name);
            if (source == A && operands[1].key() != operands[2].key())
                fail("frameless binary operation clobbers its right operand");
        } else {
            load(operands[2], C);
        }
        two_registers(operation.name, operation.opcode, A, source, width);
        save(operands[0], A);
    }

    void compare(MachineInstruction const& inst, Condition const& condition) {
        require_operands(inst, 3, true);
        auto const& operands = inst.operands;
        unsigned width = bits(operands[1].type);
        load(operands[1], A);
        load(operands[2], C);
        if (condition.signed_compare && width < 32) {
            normalize(A, width, true);
            normalize(C, width, true);
        }
        two_registers("cmp", 0x39, A, C, width == 64 ? 64 : 32);
        byte(0x0f); byte(condition.opcode); byte(0xc0);
        text(condition.name, "al");
        byte(0x0f); byte(0xb6); byte(0xc0);
        text("movzx", "eax", "al");
        save(operands[0], A);
    }

    void conversion(MachineInstruction const& inst) {
        require_operands(inst, 2, true);
        auto const& operands = inst.operands;
        unsigned source_width = bits(operands[1].type);
        load(operands[1], A);
        if (inst.opcode == "sext" && source_width <= 32) {
            normalize(A, source_width, true);
            if (bits(operands[0].type) == 64) {
                byte(0x48); byte(0x63); byte(0xc0);
                text("movsxd", "rax", "eax");
            }
        } else if (source_width == 32 || bits(operands[0].type) <= 32) {
            byte(0x89); byte(0xc0); // A 32-bit write clears the upper half.
            text("mov", "eax", "eax");
        }
        save(operands[0], A);
    }

    void memory(MachineInstruction const& inst, bool read) {
        require_operands(inst, 2, read);
        auto const& value = inst.operands[read ? 0 : 1];
        auto const& address = inst.operands[read ? 1 : 0];
        unsigned width = bits(value.type);
        if (width == 1) width = 8;
        load(address, A);
        if (read) {
            if (width <= 16) {
                byte(0x0f); byte(width == 8 ? 0xb6 : 0xb7); byte(0x00);
                text("movzx", "eax", width == 8 ? "byte ptr [rax]" : "word ptr [rax]");
            } else {
                if (width == 64) byte(0x48);
                byte(0x8b); byte(0x00);
                text("mov", reg(A, width), "[rax]");
            }
            save(value, A);
        } else {
            load(value, C);
            if (width == 16) byte(0x66);
            if (width == 64) byte(0x48);
            byte(width == 8 ? 0x88 : 0x89); byte(0x08);
            text("mov", "[rax]", reg(C, width));
        }
    }

    void divide(MachineInstruction const& inst) {
        require_operands(inst, 3, true);
        auto const& operands = inst.operands;
        bool signed_division = inst.opcode == "idiv" || inst.opcode == "idiv.rem";
        unsigned width = bits(inst.type);
        load(operands[1], A);
        load(operands[2], C);
        if (signed_division && width < 32) {
            normalize(A, width, true);
            normalize(C, width, true);
        }
        if (signed_division) {
            if (width == 64) byte(0x48);
            byte(0x99);
            text(width == 64 ? "cqo" : "cdq");
        } else {
            two_registers("xor", 0x31, D, D, 32);
        }
        if (width == 64) byte(0x48);
        byte(0xf7); modrm(3, signed_division ? 7 : 6, C);
        text(signed_division ? "idiv" : "div", reg(C, width == 64 ? 64 : 32));
        save(operands[0], inst.opcode == "idiv.rem" || inst.opcode == "div.rem" ? D : A);
    }

    void select_value(MachineInstruction const& inst) {
        require_operands(inst, 4, true);
        auto const& operands = inst.operands;
        load(operands[1], D);
        load(operands[2], C);
        load(operands[3], A);
        two_registers("test", 0x85, D, D, bits(operands[1].type) == 64 ? 64 : 32);
        unsigned width = bits(inst.type) == 64 ? 64 : 32;
        if (width == 64) byte(0x48);
        byte(0x0f); byte(0x45); byte(0xc1);
        text("cmovne", reg(A, width), reg(C, width));
        save(operands[0], A);
    }

    void call(MachineInstruction const& inst) {
        auto const& operands = inst.operands;
        if (operands.empty() || operands.back().kind != MachineOperandKind::Symbol || operands.back().text.empty())
            fail("call requires a symbol operand");
        if (!assembly_) fail("call requires assembly/linker symbol resolution");

        auto args = native_integer_args();
        bool returns_value = operands.front().is_def;
        std::size_t index = returns_value ? 1 : 0;
        if (operands.size() - index - 1 > args.size()) fail("stack call arguments are unsupported");
        for (std::size_t i = 0; index + i + 1 < operands.size(); ++i)
            load(operands[index + i], encoded_register(reg_name(args[i])));
        byte(0xe8);
        immediate(0, 4); // The assembler/linker resolves the call.
        text("call", operands.back().text);
        if (returns_value) save(operands[0], A);
    }

    void emit(std::uint32_t block, MachineInstruction const& inst) {
        auto const& op = inst.opcode;
        auto const& operands = inst.operands;
        if (assembly_ && !inst.comment.empty()) *assembly_ << "  ; " << inst.comment << "\n";
        if (auto* operation = lookup(binary_ops, op)) {
            binary(inst, *operation);
        } else if (auto* condition = lookup(conditions, op)) {
            compare(inst, *condition);
        } else if (op == "mov" || op == "zext" || op == "sext" || op == "trunc" ||
                   op == "inttoptr" || op == "ptrtoint") {
            conversion(inst);
        } else if (op == "load" || op == "store") {
            memory(inst, op == "load");
        } else if (op == "idiv" || op == "div" || op == "idiv.rem" || op == "div.rem") {
            divide(inst);
        } else if (op == "select") {
            select_value(inst);
        } else if (op == "call") {
            call(inst);
        } else if (op == "neg" || op == "not") {
            require_operands(inst, 2, true);
            load(operands[1], A);
            unsigned width = bits(inst.type) == 64 ? 64 : 32;
            if (width == 64) byte(0x48);
            byte(0xf7); modrm(3, op == "neg" ? 3 : 2, A);
            text(op, reg(A, width));
            save(operands[0], A);
        } else if (op == "shl" || op == "shr" || op == "sar") {
            require_operands(inst, 3, true);
            load(operands[1], A);
            load(operands[2], C);
            unsigned width = bits(inst.type);
            if (width == 64) byte(0x48);
            byte(0x83); modrm(3, 7, C); byte(static_cast<std::uint8_t>(width));
            text("cmp", reg(C, width == 64 ? 64 : 32), std::to_string(width));
            byte(0x72); byte(2); // jb over ud2
            byte(0x0f); byte(0x0b);
            text("jb", "1f");
            text("ud2");
            if (assembly_) *assembly_ << "1:\n";
            if (op == "sar" && width < 32) normalize(A, width, true);
            if (width == 64) byte(0x48);
            byte(0xd3); modrm(3, op == "shl" ? 4 : op == "shr" ? 5 : 7, A);
            text(op, reg(A, width == 64 ? 64 : 32), "cl");
            save(operands[0], A);
        } else if (op == "ret") {
            require_operands(inst, function_.return_type.is_void() ? 0 : 1);
            if (!operands.empty()) load(operands[0], A);
            if (function_.stack_size) {
                byte(0xc9);
                text("leave");
            }
            byte(0xc3);
            text("ret");
        } else if (op == "jmp") {
            require_operands(inst, 1);
            edge(block, operands[0]);
        } else if (op == "condbr") {
            require_operands(inst, 3);
            load(operands[0], A);
            two_registers("test", 0x85, A, A, bits(operands[0].type) == 64 ? 64 : 32);
            if (phis_.count(operands[1].index) || phis_.count(operands[2].index)) {
                auto name = label(block) + "_false_edge";
                byte(0x0f); byte(0x84);
                auto fixup = code_.size();
                immediate(0, 4);
                text("je", name);
                edge(block, operands[1]);
                patch_jump(fixup, code_.size());
                if (assembly_) *assembly_ << name << ":\n";
                edge(block, operands[2]);
            } else {
                jump(operands[1], true);
                jump(operands[2], false);
            }
        } else if (op == "phi") {
            // Copies execute on incoming edges.
        } else if (op == "nop" || op == "ud2") {
            if (op == "nop") byte(0x90);
            else { byte(0x0f); byte(0x0b); }
            text(op);
        } else {
            fail("unsupported selected instruction " + op);
        }
    }
};

} // namespace

std::vector<std::uint8_t> emit_code(MachineFunction const& function) {
    return Encoder(function, 0).run();
}

std::string emit_assembly(MachineFunction const& function) {
    std::ostringstream out;
    Encoder(function, 0, &out).run();
    return out.str();
}

std::string emit_module(MachineModule const& module) {
    std::ostringstream out;
    out << "; AMD64 assembly generated from Jiterati MachineIR\n";
    for (std::size_t i = 0; i < module.functions.size(); ++i)
        Encoder(module.functions[i], i, &out).run();
    return out.str();
}

} // namespace jiterati::be::amd64
