#include "Emit.hpp"

#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>

namespace jiterati::be::wasm {
namespace {

std::string const_type(Type type) {
    return value_class_name(value_class(type));
}

std::string immediate_text(Constant const& value) {
    return std::visit([](auto item) -> std::string {
        using T = decltype(item);
        if constexpr (std::is_same_v<T, std::monostate>) {
            throw std::invalid_argument("WebAssembly: missing immediate");
        } else if constexpr (std::is_same_v<T, std::nullptr_t>) {
            return "0";
        } else if constexpr (std::is_floating_point_v<T>) {
            if (std::isnan(item)) return std::signbit(item) ? "-nan" : "nan";
            if (std::isinf(item)) return std::signbit(item) ? "-inf" : "inf";
            std::ostringstream text;
            text.imbue(std::locale::classic());
            text << std::setprecision(std::numeric_limits<T>::max_digits10) << item;
            return text.str();
        } else {
            return std::to_string(item);
        }
    }, value);
}

std::string quote(std::string_view text) {
    static constexpr char hex[] = "0123456789abcdef";
    std::string out = "\"";
    for (unsigned char c : text) {
        if (c >= ' ' && c <= '~' && c != '"' && c != '\\') {
            out += static_cast<char>(c);
        } else {
            out += '\\';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out + '"';
}

using FunctionNames = std::unordered_map<std::string, std::string>;

class Emitter {
public:
    Emitter(MachineFunction const& fn, FunctionNames const& names, std::ostream& out)
        : function_(fn), names_(names), out_(out) {
        for (auto const& block : function_.blocks) {
            if (!blocks_.emplace(block.id, &block).second) fail("duplicate block ID");
        }
    }

    void emit() {
        if (function_.blocks.empty()) fail("function has no entry block");
        out_ << "  (func " << names_.at(function_.name) << " (export " << quote(function_.name) << ')';
        for (auto const& parameter : function_.parameters) {
            out_ << " (param " << local(parameter) << ' ' << const_type(parameter.type) << ')';
        }
        if (!function_.return_type.is_void()) {
            out_ << " (result " << const_type(function_.return_type) << ')';
        }
        out_ << '\n';
        for (auto const& [key, location] : function_.allocations) {
            if (key.first == MachineOperandKind::VirtualRegister) {
                out_ << "    (local " << location.name << ' ' << const_type(location.type) << ")\n";
            }
        }
        for (auto const& block : function_.blocks) {
            for (auto const& inst : block.instructions) {
                if (inst.opcode == "phi") {
                    if (inst.operands.empty() || !inst.operands[0].is_def) fail("missing phi result");
                    out_ << "    (local " << phi_local(inst) << ' ' << const_type(inst.type) << ")\n";
                }
            }
        }
        out_ << "    (local $pc i32)\n"
             << "    (local.set $pc (i32.const " << function_.blocks.front().id << "))\n"
             << "    (loop $dispatch\n";
        for (auto const& block : function_.blocks) {
            if (block.instructions.empty() || !block.instructions.back().is_terminator) {
                fail("unterminated block " + block.label);
            }
            out_ << "      (if (i32.eq (local.get $pc) (i32.const " << block.id << ")) (then\n";
            for (auto const& inst : block.instructions) instruction(block.id, inst);
            out_ << "      ))\n";
        }
        out_ << "      unreachable\n    )\n    unreachable\n  )\n";
    }

private:
    [[noreturn]] void fail(std::string const& message) const {
        throw std::invalid_argument("WebAssembly " + function_.name + ": " + message);
    }

    std::string const& local(MachineOperand const& operand) const {
        auto* location = function_.location(operand);
        if (!location || location->kind != MachineLocation::Kind::Local ||
            location->name.empty() || location->name.front() != '$') {
            fail("unallocated local " + operand.text);
        }
        return location->name;
    }

    std::string value(MachineOperand const& operand) const {
        switch (operand.kind) {
        case MachineOperandKind::VirtualRegister:
        case MachineOperandKind::Parameter:
            return "(local.get " + local(operand) + ")";
        case MachineOperandKind::Immediate:
            return "(" + const_type(operand.type) + ".const " + immediate_text(operand.immediate) + ")";
        default:
            fail("invalid value operand " + operand.text);
        }
    }

    std::string phi_local(MachineInstruction const& inst) const {
        return "$phi" + std::to_string(inst.operands[0].index);
    }

    void transfer(std::uint32_t from, MachineOperand const& target) {
        auto dest = blocks_.find(target.index);
        if (target.kind != MachineOperandKind::Block || dest == blocks_.end()) fail("invalid branch target");
        std::vector<MachineInstruction const*> phis;
        for (auto const& phi : dest->second->instructions) {
            if (phi.opcode != "phi") continue;
            auto const& ops = phi.operands;
            if (ops.size() < 3 || ops.size() % 2 == 0) fail("invalid phi operands");
            auto input = ops.size();
            for (std::size_t i = 1; i < ops.size(); i += 2) {
                if (ops[i].kind == MachineOperandKind::Block && ops[i].index == from) input = i + 1;
            }
            if (input == ops.size()) fail("missing phi input for predecessor");
            out_ << "          (local.set " << phi_local(phi) << ' ' << value(ops[input]) << ")\n";
            phis.push_back(&phi);
        }
        for (auto const* phi : phis) {
            out_ << "          (local.set " << local(phi->operands.front())
                 << " (local.get " << phi_local(*phi) << "))\n";
        }
        out_ << "          (local.set $pc (i32.const " << target.index << "))\n"
             << "          (br $dispatch)\n";
    }

    std::string cast(std::string const& op, MachineOperand const& target, MachineOperand const& input) {
        if (!target.type.is_int() && !target.type.is_pointer()) fail("invalid cast result");
        if (!input.type.is_int() && !input.type.is_pointer()) fail("invalid cast operand");
        auto dst = const_type(target.type);
        auto src = const_type(input.type);
        auto operand = value(input);
        if (op == "integer.sext" && input.type == Type::i1()) {
            operand = "(i32.sub (i32.const 0) " + operand + ")";
        }
        if (dst == "i64" && src == "i32") {
            auto extend = op == "integer.sext" ? "i64.extend_i32_s" : "i64.extend_i32_u";
            return "(" + std::string(extend) + " " + operand + ")";
        }
        if (dst == "i32" && src == "i64") return "(i32.wrap_i64 " + operand + ")";
        return operand;
    }

    void instruction(std::uint32_t block, MachineInstruction const& inst) {
        auto const& ops = inst.operands;
        auto const& op = inst.opcode;
        if (op == "phi") return;
        if (op == "br") {
            transfer(block, ops.at(0));
            return;
        }
        if (op == "br_if") {
            out_ << "        (if " << value(ops.at(0)) << " (then\n";
            transfer(block, ops.at(1));
            out_ << "        ) (else\n";
            transfer(block, ops.at(2));
            out_ << "        ))\n";
            return;
        }
        if (op == "return") {
            out_ << "        (return";
            if (!ops.empty()) out_ << ' ' << value(ops[0]);
            out_ << ")\n";
            return;
        }
        if (op == "nop" || op == "unreachable") {
            out_ << "        " << op << '\n';
            return;
        }

        bool result = !ops.empty() && ops.front().is_def;
        std::string expr;
        if (op == "local.set") {
            expr = value(ops.at(1));
        } else if (op == "select") {
            expr = "(select " + value(ops.at(2)) + " " + value(ops.at(3)) + " " + value(ops.at(1)) + ")";
        } else if (op == "integer.neg" || op == "integer.not") {
            auto type = const_type(inst.type);
            auto operand = value(ops.at(1));
            expr = op == "integer.neg" ? "(" + type + ".sub (" + type + ".const 0) " + operand + ")"
                                       : "(" + type + ".xor " + operand + " (" + type + ".const -1))";
        } else if (op.rfind("integer.", 0) == 0) {
            expr = cast(op, ops.at(0), ops.at(1));
        } else if (op == "call") {
            if (ops.empty() || ops.back().kind != MachineOperandKind::Symbol) fail("missing callee");
            auto target = names_.find(ops.back().text);
            if (target == names_.end()) fail("undefined callee " + ops.back().text);
            expr = "(call " + target->second;
            for (std::size_t i = result ? 1 : 0; i + 1 < ops.size(); ++i) expr += " " + value(ops[i]);
            expr += ")";
        } else {
            if (!result) fail("missing destination for " + op);
            auto const& inputs = inst.operands;
            if (inst.operation == Opcode::Shl || inst.operation == Opcode::LShr || inst.operation == Opcode::AShr) {
                auto type = inputs.at(2).type;
                auto width = type == Type::i1() ? 1 : type.size() * 8;
                out_ << "        (if (" << const_type(type) << ".ge_u " << value(inputs[2])
                     << " (" << const_type(type) << ".const " << width << ")) (then unreachable))\n";
            }
            if (inst.operation == Opcode::SRem) {
                auto type = inputs.at(1).type;
                auto prefix = const_type(type);
                auto minimum = type == Type::i64() ? INT64_MIN : INT32_MIN;
                out_ << "        (if (i32.and (" << prefix << ".eq " << value(inputs[1])
                     << " (" << prefix << ".const " << minimum << ")) (" << prefix << ".eq " << value(inputs.at(2))
                     << " (" << prefix << ".const -1))) (then unreachable))\n";
            }
            expr = "(" + op;
            for (std::size_t i = 1; i < ops.size(); ++i) expr += " " + value(ops[i]);
            expr += ")";
        }
        if (result) {
            if (ops.front().type == Type::i1()) expr = "(i32.and " + expr + " (i32.const 1))";
            out_ << "        (local.set " << local(ops.front()) << ' ' << expr << ")\n";
        } else {
            out_ << "        " << expr << '\n';
        }
    }

    MachineFunction const& function_;
    FunctionNames const& names_;
    std::ostream& out_;
    std::unordered_map<std::uint32_t, MachineBlock const*> blocks_;
};

} // namespace

std::string emit_assembly(WasmFunction const& function) {
    FunctionNames names{{function.name, "$f0"}};
    std::ostringstream out;
    Emitter(function, names, out).emit();
    return out.str();
}

std::string emit_module(std::vector<WasmFunction> const& functions) {
    FunctionNames names;
    for (auto const& fn : functions) {
        if (!names.emplace(fn.name, "$f" + std::to_string(names.size())).second) {
            throw std::invalid_argument("WebAssembly: duplicate function " + fn.name);
        }
    }
    std::ostringstream out;
    out << "(module\n";
    for (auto const& fn : functions) Emitter(fn, names, out).emit();
    out << ")\n";
    return out.str();
}

} // namespace jiterati::be::wasm
