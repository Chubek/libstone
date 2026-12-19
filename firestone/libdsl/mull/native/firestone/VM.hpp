#pragma once
#include "Front.hpp"
#include "../../../../libvm/Disassembler.hpp"
#include "../../../../libvm/StackVM.hpp"

namespace mull::fs {
// A closed expression compiler. No imports, host calls, or branches.
inline firestone::vm::Module compileInteger(const Value &source) {
  namespace vm = firestone::vm;
  auto root = tree(source);
  auto report = firestone::front::verify(root, {128, 4096});
  if (!report.ok()) throw Error(report.errors.front().message);
  vm::Module module;
  vm::Function fn;
  fn.name = "main";
  fn.model = vm::VMModel::Stack;
  fn.signature = {{}, vm::ValueKind::Integer};
  auto emit = [&](auto &self, const firestone::front::Node &node) -> void {
    if (node.kind == "int") {
      vm::Instruction inst;
      inst.opcode = vm::Opcode::Constant;
      inst.index = module.constants.add(vm::Value(vm::BigInt(node.text)));
      fn.code.emit(inst);
      return;
    }
    vm::Opcode opcode;
    if (node.kind == "add") opcode = vm::Opcode::Add;
    else if (node.kind == "sub") opcode = vm::Opcode::Sub;
    else if (node.kind == "mul") opcode = vm::Opcode::Mul;
    else throw Error("unsupported integer expression: " + node.kind);
    for (const auto &operand : node.children) self(self, operand);
    fn.code.emit(opcode);
  };
  emit(emit, root);
  vm::Instruction ret;
  ret.opcode = vm::Opcode::Return;
  ret.argument_count = 1;
  fn.code.emit(ret);
  module.add_function(std::move(fn));
  auto errors = module.verify();
  if (!errors.empty()) throw Error(errors.front().message);
  return module;
}

inline Value::Object vmLibrary() {
  Value::Object lib;
  lib["Disassemble"] = function("VM:Disassemble", [](const Value::List &a) {
    arity(a, 1);
    return Value(firestone::vm::disassemble(compileInteger(a[0])));
  });
  lib["Run"] = function("VM:Run", [](const Value::List &a) {
    arity(a, 1);
    namespace vm = firestone::vm;
    vm::Environment env;
    auto result = vm::StackVM{}.run(compileInteger(a[0]), 0, {}, env, {4097, 1, 256});
    if (result.stop != vm::ExecutionStop::Returned || !result.state.result)
      throw Error("integer program did not return");
    return output(dsl::native::Codec<vm::BigInt>::write(vm::require_integer(*result.state.result)));
  });
  return lib;
}
} // namespace mull::fs
