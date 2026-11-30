#include "trace_ir.hpp"

#include "cesk_theta.hpp"
#include "integer_ops.h"

#include <bit>
#include <limits>
#include <locale>
#include <sstream>

namespace limestone::traceml::trace_ir {
namespace {

using Code = Error::Code;
using Cell = cesk_theta::Cell;

constexpr const char* names[]{
  "nop", "const_int", "const_bool", "const_float", "copy",
  "add", "sub", "mul", "div", "mod", "neg", "eq", "ne", "lt", "le", "gt", "ge",
  "and", "or", "not", "bit_and", "bit_or", "bit_xor", "shl", "shr",
  "load_slot", "store_slot", "load_stack", "store_stack", "guard", "guard_true",
  "guard_type", "call", "jump", "return", "exit", "load_operand", "push_operand",
  "drop_operands", "load_local", "store_local", "load_flag", "set_flag",
  "set_output", "advance", "finish", "replace_operands",
  "checked_add", "checked_sub", "checked_mul", "checked_neg",
};
static_assert(std::size(names) == static_cast<size_t>(Op::CheckedNeg) + 1);

constexpr bool is_guard(Op op) { return op == Op::Guard || op == Op::GuardTrue; }
constexpr bool is_exit(Op op) { return is_guard(op) || op == Op::Exit; }

uint32_t exit_id(const Inst& inst) {
  return inst.op == Op::Exit ? static_cast<uint32_t>(inst.imm) : inst.aux;
}

bool is_checked(Op op) { return op >= Op::CheckedAdd && op <= Op::CheckedNeg; }
bool is_arithmetic(Op op) { return (op >= Op::Add && op <= Op::Shr) || is_checked(op); }

bool is_total(Op op) {
  return op == Op::Nop || op == Op::ConstInt || op == Op::ConstBool || op == Op::Copy ||
         (is_arithmetic(op) && !is_checked(op) &&
          op != Op::Div && op != Op::Mod && op != Op::Shl && op != Op::Shr);
}

size_t arity(Op op) {
  if (is_arithmetic(op)) return op == Op::Neg || op == Op::Not || op == Op::CheckedNeg ? 1 : 2;
  switch (op) {
    case Op::Copy: case Op::StoreSlot: case Op::StoreStack: case Op::Guard:
    case Op::GuardTrue: case Op::Return: case Op::PushOperand: case Op::StoreLocal:
    case Op::SetFlag: case Op::SetOutput: case Op::ReplaceOperands:
      return 1;
    default:
      return 0;
  }
}

[[noreturn]] void fail(Code code, size_t index, std::string_view reason) {
  throw Error{code, "trace instruction " + std::to_string(index) + ": " + std::string(reason)};
}

bool fits_index(Cell value) {
  return value >= 0 && static_cast<uint64_t>(value) <= std::numeric_limits<size_t>::max();
}

void check_immediate(const Inst& inst, size_t i) {
  switch (inst.op) {
    case Op::ConstInt: case Op::ConstBool: case Op::Guard:
      break;
    case Op::Call: case Op::Exit:
      if (inst.imm < (inst.op == Op::Exit ? 1 : 0) ||
          static_cast<uint64_t>(inst.imm) > std::numeric_limits<uint32_t>::max())
        fail(Code::InvalidArgument, i, "invalid foreign or exit id");
      break;
    case Op::Jump:
      if (!fits_index(inst.imm) || static_cast<size_t>(inst.imm) > i)
        fail(Code::InvalidArgument, i, "jump target outside trace");
      break;
    case Op::ReplaceOperands:
      if (inst.imm == 0) fail(Code::InvalidArgument, i, "cannot replace zero operands");
      [[fallthrough]];
    case Op::LoadSlot: case Op::StoreSlot: case Op::LoadStack: case Op::StoreStack:
    case Op::LoadOperand: case Op::DropOperands: case Op::LoadLocal:
    case Op::StoreLocal: case Op::Advance:
      if (!fits_index(inst.imm)) fail(Code::InvalidArgument, i, "invalid index or count");
      break;
    default:
      if (inst.imm != 0) fail(Code::InvalidArgument, i, "unexpected immediate");
  }
}

using GuardMap = std::unordered_map<uint32_t, const GuardInfo*>;

void verify_recorded_pc(const Trace& trace, const GuardMap& guards) {
  if (trace.code.back().op != Op::Finish)
    fail(Code::InvalidArgument, trace.code.size() - 1, "recorded trace must end in finish");
  size_t pc = trace.header, commits = 0;
  for (size_t i = 0; i + 1 < trace.code.size(); ++i) {
    const auto& inst = trace.code[i];
    if (inst.pc != pc || commits == trace.recorded_steps)
      fail(Code::InvalidArgument, i, "recorded instruction outside its guest transition");
    if (is_guard(inst.op)) {
      const auto& guard = *guards.at(exit_id(inst));
      if (guard.resume_pc != pc || guard.header != trace.header)
        fail(Code::InvalidArgument, i, "recorded guard does not resume at its guest instruction");
    }
    if (inst.op == Op::Advance) {
      ++commits;
      pc = static_cast<size_t>(inst.imm);
      if ((pc == trace.header) != (commits == trace.recorded_steps))
        fail(Code::InvalidArgument, i, "recorded trace closes at an unexpected transition");
    }
  }
  if (commits != trace.recorded_steps || trace.code.back().pc != trace.header)
    fail(Code::InvalidArgument, trace.code.size() - 1, "recorded trace did not return to its header");
}

GuardMap verify_code(const Trace& trace) {
  if (trace.code.empty() || !is_terminator(trace.code.back().op))
    fail(Code::InvalidArgument, trace.code.size(), "trace must end with a terminator");
  if (trace.next_vreg == 0) fail(Code::InvalidArgument, 0, "invalid next vreg");
  GuardMap guards;
  for (const auto& guard : trace.guards) {
    if (guard.id == 0 || !guards.emplace(guard.id, &guard).second)
      fail(Code::InvalidArgument, guard.code_index, "zero or duplicate guard id");
    if (guard.code_index >= trace.code.size())
      fail(Code::InvalidArgument, guard.code_index, "guard owner outside trace");
    const auto& owner = trace.code[guard.code_index];
    if (!is_exit(owner.op) || exit_id(owner) != guard.id)
      fail(Code::InvalidArgument, guard.code_index, "guard metadata does not match its owner");
    std::unordered_set<uint32_t> stores, stack;
    for (const auto& binding : guard.deopt) {
      if ((!binding.is_store && !binding.is_stack) ||
          (binding.is_store && !stores.insert(binding.store_slot).second) ||
          (binding.is_stack && !stack.insert(binding.stack_slot).second))
        fail(Code::InvalidArgument, guard.code_index, "invalid or duplicate recovery destination");
    }
  }

  std::unordered_set<uint32_t> definitions;
  for (size_t i = 0; i < trace.code.size(); ++i) {
    const auto& inst = trace.code[i];
    if (static_cast<size_t>(inst.op) >= std::size(names))
      fail(Code::InvalidArgument, i, "unknown opcode");
    if (inst.op == Op::ConstFloat || inst.op == Op::GuardType)
      fail(Code::Unsupported, i, "opcode requires typed cells");
    if (is_terminator(inst.op) && i + 1 != trace.code.size())
      fail(Code::InvalidArgument, i, "terminator before end of trace");
    if (inst.op != Op::Call && inst.inputs.size() != arity(inst.op))
      fail(Code::InvalidArgument, i, "incorrect input count");
    if (!is_guard(inst.op) && inst.aux != 0)
      fail(Code::InvalidArgument, i, "unexpected auxiliary operand");
    if (inst.fimm != 0.0)
      fail(Code::InvalidArgument, i, "unexpected floating-point operand");
    check_immediate(inst, i);
    for (const auto input : inst.inputs)
      if (!definitions.contains(input)) fail(Code::InvalidArgument, i, "undefined input vreg");
    if (is_exit(inst.op)) {
      const auto it = guards.find(exit_id(inst));
      if (it == guards.end() || (is_guard(inst.op) && it->second->code_index != i))
        fail(Code::InvalidArgument, i, "missing or shared guard metadata");
      for (const auto& binding : it->second->deopt)
        if (!definitions.contains(binding.vreg))
          fail(Code::InvalidArgument, i, "undefined recovery vreg");
    }
    if (has_result(inst.op)) {
      if (inst.dst == 0 || inst.dst >= trace.next_vreg || !definitions.insert(inst.dst).second)
        fail(Code::InvalidArgument, i, "invalid or redefined result vreg");
    } else if (inst.dst != 0) {
      fail(Code::InvalidArgument, i, "result on void operation");
    }
    if (inst.skipped_before == std::numeric_limits<size_t>::max())
      fail(Code::InvalidArgument, i, "instruction cost overflow");
  }
  if (trace.recorded_steps) verify_recorded_pc(trace, guards);
  return guards;
}

// Shared between execution and constant folding. nullopt means a guest trap,
// so an invalid constant expression stays in the executable trace.
std::optional<Cell> evaluate(Op op, Cell a, Cell b) {
  const auto ua = static_cast<uint64_t>(a), ub = static_cast<uint64_t>(b);
  switch (op) {
    case Op::CheckedAdd: case Op::CheckedSub: case Op::CheckedMul: case Op::CheckedNeg: {
      constexpr uint32_t operations[]{TRACEML_ADD, TRACEML_SUB, TRACEML_MUL, TRACEML_NEG};
      Cell result;
      const auto index = static_cast<unsigned>(op) - static_cast<unsigned>(Op::CheckedAdd);
      if (traceml_integer_op(operations[index], a, b, &result) != TRACEML_OK) return {};
      return result;
    }
    case Op::Add: return std::bit_cast<Cell>(ua + ub);
    case Op::Sub: return std::bit_cast<Cell>(ua - ub);
    case Op::Mul: return std::bit_cast<Cell>(ua * ub);
    case Op::Neg: return std::bit_cast<Cell>(uint64_t{0} - ua);
    case Op::Div: case Op::Mod:
      if (b == 0 || (a == std::numeric_limits<Cell>::min() && b == -1)) return std::nullopt;
      return op == Op::Div ? a / b : a % b;
    case Op::Eq: return a == b;
    case Op::Ne: return a != b;
    case Op::Lt: return a < b;
    case Op::Le: return a <= b;
    case Op::Gt: return a > b;
    case Op::Ge: return a >= b;
    case Op::And: return a != 0 && b != 0;
    case Op::Or: return a != 0 || b != 0;
    case Op::Not: return a == 0;
    case Op::BitAnd: return std::bit_cast<Cell>(ua & ub);
    case Op::BitOr: return std::bit_cast<Cell>(ua | ub);
    case Op::BitXor: return std::bit_cast<Cell>(ua ^ ub);
    case Op::Shl: case Op::Shr:
      if (b < 0 || b >= 64) return std::nullopt;
      return op == Op::Shl ? std::bit_cast<Cell>(ua << b) : a >> b;
    default:
      throw Error{Code::Internal, "non-arithmetic operation in trace arithmetic evaluator"};
  }
}

bool guard_passes(const Inst& inst, Cell value) {
  return inst.op == Op::GuardTrue ? value != 0 : value == inst.imm;
}

size_t operand_count(const cesk_theta::MachineState& state, size_t index) {
  const size_t base = state.continuations.empty() ? 0 : state.continuations.back().stack_base;
  if (base > state.stack.size()) fail(Code::Conflict, index, "invalid continuation stack base");
  return state.stack.size() - base;
}

Cell& checked_slot(std::vector<Cell>& slots, size_t slot, size_t index) {
  if (slot >= slots.size()) fail(Code::Conflict, index, "red state slot outside bounds");
  return slots[slot];
}

Cell& local(cesk_theta::MachineState& state, size_t lexical, size_t index) {
  if (lexical >= state.environment.size()) fail(Code::InvalidArgument, index, "unbound lexical index");
  return checked_slot(state.store, state.environment[state.environment.size() - lexical - 1], index);
}

using Values = std::unordered_map<uint32_t, Cell>;

void recover(const GuardInfo& guard, const Values& values, cesk_theta::MachineState& state, size_t i) {
  for (const auto& binding : guard.deopt) {
    if ((binding.is_store && binding.store_slot >= state.store.size()) ||
        (binding.is_stack && binding.stack_slot >= state.stack.size()))
      fail(Code::Conflict, i, "recovery slot outside bounds");
  }
  for (const auto& binding : guard.deopt) {
    const auto value = values.at(binding.vreg);
    if (binding.is_store) state.store[binding.store_slot] = value;
    if (binding.is_stack) state.stack[binding.stack_slot] = value;
  }
  state.pc = guard.resume_pc;
}

TraceRun execute_code(const Trace& trace, cesk_theta::MachineState& state, const TraceRuntime& runtime) {
  const auto guards = verify_code(trace);
  if (!supports_state(state)) fail(Code::Unsupported, 0, "trace requires raw CESK state");
  if (trace.recorded_steps && state.pc != trace.header)
    fail(Code::Conflict, 0, "recorded trace was entered away from its header");
  if (!runtime.call && std::any_of(trace.code.begin(), trace.code.end(), [](const Inst& inst) {
        return inst.op == Op::Call;
      }))
    fail(Code::Unsupported, 0, "trace requires a foreign dispatcher");

  Values values;
  TraceRun result;
  for (size_t i = 0;;) {
    const auto& inst = trace.code[i];
    if (trace.recorded_steps && (i == 0 || trace.code[i - 1].op == Op::Advance)) {
      // Never interrupt a lowered guest transition between its first effect
      // and the Advance that commits its successor.
      auto remaining = runtime.step_limit - result.steps;
      for (size_t end = i; end < trace.code.size(); ++end) {
        const auto& part = trace.code[end];
        const auto part_cost = part.skipped_before + 1;
        if (part_cost > remaining) fail(Code::ResourceLimit, i, "trace instruction budget exhausted");
        remaining -= part_cost;
        if (part.op == Op::Advance) break;
      }
    }
    const size_t cost = inst.skipped_before + 1;
    if (cost > runtime.step_limit - result.steps)
      fail(Code::ResourceLimit, i, "trace instruction budget exhausted");
    result.steps += cost;
    const auto input = [&](size_t n) { return values.at(inst.inputs[n]); };
    const auto put = [&](Cell value) { values.insert_or_assign(inst.dst, value); };
    const auto slot = static_cast<size_t>(inst.imm);

    if (is_arithmetic(inst.op)) {
      const auto value = evaluate(inst.op, input(0), inst.inputs.size() == 2 ? input(1) : 0);
      if (!value) fail(Code::InvalidArgument, i, is_checked(inst.op)
                        ? "signed integer overflow" : "invalid division, remainder or shift");
      put(*value);
    } else if (is_exit(inst.op)) {
      if (inst.op == Op::Exit || !guard_passes(inst, input(0))) {
        const auto& guard = *guards.at(exit_id(inst));
        recover(guard, values, state, i);
        result.kind = RunKind::GuardExit;
        result.guard_id = guard.id;
        result.resume_pc = guard.resume_pc;
        return result;
      }
    } else {
      switch (inst.op) {
        case Op::Nop: break;
        case Op::ConstInt: put(inst.imm); break;
        case Op::ConstBool: put(inst.imm != 0); break;
        case Op::Copy: put(input(0)); break;
        case Op::LoadSlot: put(checked_slot(state.store, slot, i)); break;
        case Op::StoreSlot: checked_slot(state.store, slot, i) = input(0); break;
        case Op::LoadStack: put(checked_slot(state.stack, slot, i)); break;
        case Op::StoreStack: checked_slot(state.stack, slot, i) = input(0); break;
        case Op::Call: {
          std::vector<Cell> args;
          args.reserve(inst.inputs.size());
          for (const auto reg : inst.inputs) args.push_back(values.at(reg));
          const auto called = runtime.call(static_cast<uint32_t>(inst.imm), args);
          if (!called) throw called.error();
          put(called.value());
          break;
        }
        case Op::Jump: i = slot; continue;
        case Op::Return: result.result = input(0); return result;
        case Op::Finish: return result;
        case Op::LoadOperand:
          if (slot >= operand_count(state, i)) fail(Code::InvalidArgument, i, "operand stack underflow");
          put(state.stack[state.stack.size() - slot - 1]);
          break;
        case Op::PushOperand:
          if (runtime.stack_limit && state.stack.size() >= runtime.stack_limit)
            fail(Code::ResourceLimit, i, "operand stack limit reached");
          state.stack.push_back(input(0));
          break;
        case Op::DropOperands: case Op::ReplaceOperands:
          if (slot > operand_count(state, i)) fail(Code::InvalidArgument, i, "operand stack underflow");
          if (inst.op == Op::ReplaceOperands) state.stack[state.stack.size() - slot] = input(0);
          state.stack.resize(state.stack.size() - slot + (inst.op == Op::ReplaceOperands));
          break;
        case Op::LoadLocal: put(local(state, slot, i)); break;
        case Op::StoreLocal: local(state, slot, i) = input(0); break;
        case Op::LoadFlag: put(state.flag); break;
        case Op::SetFlag: state.flag = input(0) != 0; break;
        case Op::SetOutput: state.output = input(0); break;
        case Op::Advance: state.pc = slot; break;
        default: fail(Code::Internal, i, "verified opcode lacks an executor");
      }
    }
    ++i;
  }
}

} // namespace

const char* op_name(Op op) {
  const size_t index = static_cast<size_t>(op);
  return index < std::size(names) ? names[index] : "unknown";
}

bool is_terminator(Op op) {
  return op == Op::Jump || op == Op::Return || op == Op::Exit || op == Op::Finish;
}

bool has_result(Op op) {
  return is_checked(op) || (op >= Op::ConstInt && op <= Op::LoadSlot) || op == Op::LoadStack ||
         op == Op::Call || op == Op::LoadOperand || op == Op::LoadLocal || op == Op::LoadFlag;
}

bool supports_state(const cesk_theta::MachineState& state) {
  return !state.typed_closures && state.heap.empty() && !state.exception &&
         state.stack_tags.empty() && state.store_tags.empty() &&
         state.output_kind == cesk_theta::MachineState::ValueKind::Integer;
}

Result<int> verify(const Trace& trace) {
  try {
    verify_code(trace);
    return Result<int>::ok(0);
  } catch (const Error& error) {
    return Result<int>::err(error);
  } catch (const std::bad_alloc&) {
    return Result<int>::err({Code::ResourceLimit, "trace verifier allocation failed"});
  }
}

std::string print(const Trace& trace) {
  std::ostringstream out;
  out.imbue(std::locale::classic());
  out << "trace " << trace.id << " header=" << trace.header << " next_vreg=" << trace.next_vreg
      << " recorded_steps=" << trace.recorded_steps << '\n';
  for (size_t i = 0; i < trace.code.size(); ++i) {
    const auto& inst = trace.code[i];
    out << "  " << i << ": ";
    if (inst.dst) out << '%' << inst.dst << " = ";
    out << op_name(inst.op);
    for (const auto input : inst.inputs) out << " %" << input;
    switch (inst.op) {
      case Op::ConstInt: case Op::ConstBool: case Op::LoadSlot: case Op::StoreSlot:
      case Op::LoadStack: case Op::StoreStack: case Op::Guard: case Op::Call:
      case Op::Jump: case Op::Exit: case Op::LoadOperand: case Op::DropOperands:
      case Op::LoadLocal: case Op::StoreLocal: case Op::Advance: case Op::ReplaceOperands:
        out << " imm=" << inst.imm;
        break;
      default:
        if (inst.imm) out << " imm=" << inst.imm;
    }
    if (inst.fimm != 0.0) out << " float=" << std::hexfloat << inst.fimm << std::defaultfloat;
    if (is_guard(inst.op) || inst.aux) out << " guard=" << inst.aux;
    out << " pc=" << inst.pc;
    if (inst.line || inst.column || inst.offset)
      out << " source=" << inst.line << ':' << inst.column << '@' << inst.offset;
    if (inst.skipped_before) out << " skipped=" << inst.skipped_before;
    out << '\n';
  }
  for (const auto& guard : trace.guards) {
    out << "  guard " << guard.id << " at=" << guard.code_index << " resume=" << guard.resume_pc
        << " header=" << guard.header << '\n';
    for (const auto& binding : guard.deopt) {
      out << "    %" << binding.vreg;
      if (binding.is_store) out << " -> store[" << binding.store_slot << ']';
      if (binding.is_stack) out << " -> stack[" << binding.stack_slot << ']';
      out << '\n';
    }
  }
  return out.str();
}

OptimizationReport optimize(Trace& trace) {
  if (!verify(trace) || trace.code.back().op == Op::Jump) return {};

  // Work on a copy so the original remains valid on a failed final verification
  // or when a combined instruction cost cannot be represented.
  Trace optimized = trace;
  OptimizationReport report;
  std::unordered_map<uint32_t, uint32_t> copies;
  Values constants;
  std::unordered_set<uint32_t> removed_guards;
  std::vector<bool> remove(optimized.code.size());
  const auto exit_alias = optimized.code.back().op == Op::Exit
    ? exit_id(optimized.code.back()) : 0;
  const auto replace_copy = [&](uint32_t& reg) {
    if (const auto it = copies.find(reg); it != copies.end()) {
      reg = it->second;
      ++report.copies_propagated;
    }
  };
  for (size_t i = 0; i < optimized.code.size(); ++i) {
    auto& inst = optimized.code[i];
    for (auto& input : inst.inputs) replace_copy(input);
    if (inst.op == Op::Copy) {
      copies.emplace(inst.dst, inst.inputs[0]);
    } else if (inst.op == Op::ConstInt || inst.op == Op::ConstBool) {
      constants.emplace(inst.dst, inst.op == Op::ConstBool ? Cell{inst.imm != 0} : inst.imm);
    } else if (is_arithmetic(inst.op) &&
               std::all_of(inst.inputs.begin(), inst.inputs.end(),
                           [&](uint32_t reg) { return constants.contains(reg); })) {
      const auto value = evaluate(inst.op, constants.at(inst.inputs[0]),
                                  inst.inputs.size() == 2 ? constants.at(inst.inputs[1]) : 0);
      if (!value) continue;
      inst.op = Op::ConstInt;
      inst.imm = *value;
      inst.inputs.clear();
      constants.emplace(inst.dst, *value);
      ++report.constants_folded;
    } else if (is_guard(inst.op) && inst.aux != exit_alias) {
      const auto known = constants.find(inst.inputs[0]);
      if (known != constants.end() && guard_passes(inst, known->second)) {
        remove[i] = true;
        removed_guards.insert(inst.aux);
        ++report.redundant_guards;
      }
    }
  }
  std::erase_if(optimized.guards, [&](const GuardInfo& guard) {
    return removed_guards.contains(guard.id);
  });
  std::unordered_set<uint32_t> live;
  for (auto& guard : optimized.guards) {
    for (auto& binding : guard.deopt) {
      replace_copy(binding.vreg);
      live.insert(binding.vreg);
    }
  }
  for (size_t i = optimized.code.size(); i-- > 0;) {
    const auto& inst = optimized.code[i];
    if (remove[i]) continue;
    if (is_total(inst.op) && !live.contains(inst.dst)) {
      remove[i] = true;
      ++report.dead_operations;
      continue;
    }
    live.insert(inst.inputs.begin(), inst.inputs.end());
  }

  std::vector<size_t> new_indices(optimized.code.size());
  std::vector<Inst> code;
  code.reserve(optimized.code.size());
  size_t skipped = 0;
  const auto max = std::numeric_limits<size_t>::max();
  for (size_t i = 0; i < optimized.code.size(); ++i) {
    auto& inst = optimized.code[i];
    if (skipped > max - inst.skipped_before - 1) return {};
    if (remove[i]) {
      skipped += inst.skipped_before + 1;
      continue;
    }
    inst.skipped_before += skipped;
    skipped = 0;
    new_indices[i] = code.size();
    code.push_back(std::move(inst));
  }
  for (auto& guard : optimized.guards) guard.code_index = new_indices[guard.code_index];
  optimized.code = std::move(code);
  if (!verify(optimized)) return {};
  trace = std::move(optimized);
  return report;
}

Result<TraceRun> run(const Trace& trace, cesk_theta::MachineState& state, const TraceRuntime& runtime) {
  try {
    if (runtime.call) {
      // Do not borrow caller-owned trace or policy across a foreign callback.
      const auto code = trace;
      const auto policy = runtime;
      return Result<TraceRun>::ok(execute_code(code, state, policy));
    }
    return Result<TraceRun>::ok(execute_code(trace, state, runtime));
  } catch (const Error& error) {
    return Result<TraceRun>::err(error);
  } catch (const std::bad_alloc&) {
    return Result<TraceRun>::err({Code::ResourceLimit, "trace execution allocation failed"});
  } catch (const std::exception& error) {
    return Result<TraceRun>::err({Code::Internal, std::string("trace execution: ") + error.what()});
  } catch (...) {
    return Result<TraceRun>::err({Code::Internal, "trace execution exception"});
  }
}

} // namespace limestone::traceml::trace_ir
