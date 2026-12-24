#ifndef JITERATI_BE_WASM_WASM_HPP_INCLUDED
#define JITERATI_BE_WASM_WASM_HPP_INCLUDED

#include "../../IR/IR.hpp"
#include "Jiterati-MachineIR.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace jiterati::be::wasm {

// WASM is a structured stack machine: there are no physical registers, so the
// "allocation" phase assigns each value to a local instead.  Values carry a
// value class rather than a register class.
enum class ValueClass { I32, I64, F32, F64, Void };

using WasmFunction = MachineFunction;
using WasmInst = MachineInstruction;
using WasmBlock = MachineBlock;

ValueClass value_class(ir::Type type);
ValueClass value_class(Type type);
char const* value_class_name(ValueClass cls);

WasmFunction select(ir::TACFunction const& function);
void select_instructions(MachineFunction& function);
void allocate_registers(WasmFunction& function);
bool peephole(WasmFunction& function);
std::string emit_module(std::vector<WasmFunction> const& functions);
std::string emit_assembly(WasmFunction const& function);

} // namespace jiterati::be::wasm

#endif // JITERATI_BE_WASM_WASM_HPP_INCLUDED
