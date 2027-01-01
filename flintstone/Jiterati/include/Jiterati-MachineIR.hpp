/** @file Jiterati-MachineIR.hpp
 *  @brief Target-independent machine lowering and backend data model.
 */
#ifndef JITERATI_MACHINE_IR_HPP_INCLUDED
#define JITERATI_MACHINE_IR_HPP_INCLUDED

#include "Jiterati.hpp"

#include <map>
#include <optional>

namespace jiterati {
namespace ir {
struct TACFunction;
struct TACModule;
}

/** Machine operand category. Virtual registers and parameters have separate
 *  index spaces. Block indices refer to MachineBlock::id. */
enum class MachineOperandKind { Invalid, VirtualRegister, Parameter, Immediate, Block, Symbol, Target };

struct MachineOperand {
    MachineOperandKind kind = MachineOperandKind::Invalid;
    std::uint32_t index = 0;
    Type type;
    Constant immediate;
    std::string text;
    bool is_def = false;

    /** Construct a target-specific operand, such as a condition code. */
    static MachineOperand target(std::string text) {
        return {MachineOperandKind::Target, 0, Type::void_ty(), {}, std::move(text)};
    }

    /** Key for the position assigned to a virtual register or a parameter. */
    auto key() const { return std::make_pair(kind, index); }
};

struct MachineInstruction {
    /** Generic opcode before selection; target mnemonic/pseudo-op after it. */
    std::string opcode;
    /** Core semantic opcode if one exists (TAC nop has no core equivalent). */
    std::optional<Opcode> operation;
    Type type;
    /** Definitions precede uses. A phi definition is followed by alternating
     *  predecessor-block and incoming-value operands. */
    std::vector<MachineOperand> operands;
    std::string comment;
    /** True for instructions that cannot be freely moved across other work. */
    bool has_side_effects = false;
    bool is_terminator = false;
    bool is_tail_call = false;
    std::size_t vector_width = 0;
};

struct MachineBlock {
    std::uint32_t id = 0;
    std::string label;
    std::vector<MachineInstruction> instructions;
    std::vector<std::uint32_t> successors;
};

struct MachineLocation {
    enum class Kind { Register, Stack, Local };
    Kind kind = Kind::Register;
    /** Target register/local spelling, optionally an assembly memory operand. */
    std::string name;
    /** Signed byte offset for stack locations. */
    std::int32_t stack_offset = 0;
    Type type;
};

struct MachineFunction {
    std::string name;
    Type return_type;
    std::vector<MachineOperand> parameters;
    /** The first block is the entry block. IDs need not follow layout order. */
    std::vector<MachineBlock> blocks;
    std::map<std::pair<MachineOperandKind, std::uint32_t>, MachineLocation> allocations;
    std::size_t stack_size = 0;

    /** Location assigned by the backend's register allocation stage. */
    MachineLocation const* location(MachineOperand const& operand) const {
        auto it = allocations.find(operand.key());
        return it == allocations.end() ? nullptr : &it->second;
    }
};

struct MachineModule {
    std::string name;
    std::vector<MachineFunction> functions;
};

/** Lower core IR to generic MachineIR without modifying the source. */
MachineFunction lower_to_machine_ir(Function const& function);
MachineModule lower_to_machine_ir(Module const& module);

/** Lower textual/TAC front-end IR to the same generic MachineIR. */
MachineFunction lower_to_machine_ir(ir::TACFunction const& function);
MachineModule lower_to_machine_ir(ir::TACModule const& module);

} // namespace jiterati

#endif // JITERATI_MACHINE_IR_HPP_INCLUDED
