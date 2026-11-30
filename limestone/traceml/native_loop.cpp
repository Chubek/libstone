#include "native_loop.hpp"

#include <limits>

namespace limestone::traceml::cesk_theta::detail {
namespace {

using trace_ir::Op;

std::optional<Op> arithmetic(Opcode opcode) {
  switch (opcode) {
    case Opcode::Add: return Op::Add;
    case Opcode::Sub: return Op::Sub;
    case Opcode::Mul: return Op::Mul;
    case Opcode::Div: return Op::Div;
    case Opcode::Mod: return Op::Mod;
    case Opcode::Neg: return Op::Neg;
    case Opcode::Eq: return Op::Eq;
    case Opcode::Ne: return Op::Ne;
    case Opcode::Lt: return Op::Lt;
    case Opcode::Le: return Op::Le;
    case Opcode::Gt: return Op::Gt;
    case Opcode::Ge: return Op::Ge;
    case Opcode::BitAnd: return Op::BitAnd;
    case Opcode::BitOr: return Op::BitOr;
    case Opcode::BitXor: return Op::BitXor;
    case Opcode::Shl: return Op::Shl;
    case Opcode::Shr: return Op::Shr;
    case Opcode::CheckedAdd: return Op::CheckedAdd;
    case Opcode::CheckedSub: return Op::CheckedSub;
    case Opcode::CheckedMul: return Op::CheckedMul;
    case Opcode::CheckedNeg: return Op::CheckedNeg;
    default: return std::nullopt;
  }
}

[[noreturn]] void unsupported(const char* message) {
  throw Error{Error::Code::Unsupported, message};
}

} // namespace

bool NativeLoop::supports(Opcode opcode) {
  switch (opcode) {
    case Opcode::Constant: case Opcode::Load: case Opcode::Store:
    case Opcode::Test: case Opcode::Print: case Opcode::Drop: case Opcode::Dup:
    case Opcode::Swap: case Opcode::Branch: case Opcode::Jump:
      return true;
    default: return arithmetic(opcode).has_value();
  }
}

Result<NativeLoop> NativeLoop::compile(size_t header, std::span<const TraceStep> steps, size_t depth) {
  try {
    if (steps.empty() || !jit::available(jit::Target::Amd64SysV))
      unsupported("AMD64 recorded trace execution is unavailable");
    // Both the spill frame and the speculative operand frame are bounded.
    constexpr size_t frame_limit = 8192;
    if (depth > frame_limit || steps.size() > frame_limit)
      unsupported("recorded trace frame exceeds the native limit");
    NativeLoop result;
    result.entry_depth_ = result.maximum_depth_ = depth;
    result.first_touched_ = depth;
    bool wrote_output = false;
    trace_ir::Trace ir;
    ir.header = header;
    const auto emit = [&](Op op, size_t pc, std::vector<uint32_t> inputs = {}, Cell imm = 0,
                          uint32_t guard = 0) {
      const auto dst = trace_ir::has_result(op) ? ir.next_vreg++ : 0;
      ir.code.push_back({op, dst, std::move(inputs), imm, 0.0, guard, pc});
      return dst;
    };
    const auto require = [&](size_t count) {
      if (count > depth) unsupported("recorded trace operand frame underflow");
    };
    for (size_t i = 0; i < steps.size(); ++i) {
      const auto& step = steps[i];
      const auto opcode = step.instruction.opcode;
      const auto operand = step.instruction.operand;
      const auto pc = step.pc;
      const auto pop = [&] {
        require(1);
        --depth;
        result.first_touched_ = std::min(result.first_touched_, depth);
        return emit(Op::LoadStack, pc, {}, static_cast<Cell>(depth));
      };
      const auto push = [&](uint32_t value) {
        if (depth == frame_limit) unsupported("recorded trace operand frame exceeds the native limit");
        emit(Op::StoreStack, pc, {value}, static_cast<Cell>(depth++));
        result.maximum_depth_ = std::max(result.maximum_depth_, depth);
      };
      if (const auto op = arithmetic(opcode)) {
        const auto rhs = pop();
        if (opcode == Opcode::Neg || opcode == Opcode::CheckedNeg) push(emit(*op, pc, {rhs}));
        else push(emit(*op, pc, {pop(), rhs}));
        continue;
      }
      switch (opcode) {
        case Opcode::Constant: push(emit(Op::ConstInt, pc, {}, operand)); break;
        case Opcode::Load:
        case Opcode::Store: {
          const auto index = static_cast<size_t>(operand);
          const auto found = std::find(result.locals_.begin(), result.locals_.end(), index);
          const auto slot = static_cast<Cell>(found - result.locals_.begin()) + 2;
          if (found == result.locals_.end()) result.locals_.push_back(index);
          if (opcode == Opcode::Load) push(emit(Op::LoadSlot, pc, {}, slot));
          else emit(Op::StoreSlot, pc, {pop()}, slot);
          break;
        }
        case Opcode::Test: {
          const auto value = pop();
          const auto zero = emit(Op::ConstInt, pc);
          emit(Op::StoreSlot, pc, {emit(Op::Ne, pc, {value, zero})}, 0);
          break;
        }
        case Opcode::Print:
          emit(Op::StoreSlot, pc, {pop()}, 1);
          wrote_output = true;
          break;
        case Opcode::Drop:
          require(1);
          result.first_touched_ = std::min(result.first_touched_, --depth);
          break;
        case Opcode::Dup: {
          require(1);
          result.first_touched_ = std::min(result.first_touched_, depth - 1);
          push(emit(Op::LoadStack, pc, {}, static_cast<Cell>(depth - 1)));
          break;
        }
        case Opcode::Swap: {
          const auto top = pop(), bottom = pop();
          push(top);
          push(bottom);
          break;
        }
        case Opcode::Branch: {
          const auto flag = emit(Op::LoadSlot, pc);
          const auto guard_id = static_cast<uint32_t>(result.guards_.size() + 1);
          ir.guards.push_back({guard_id, ir.code.size(), pc, header, {}});
          emit(Op::Guard, pc, {flag}, static_cast<Cell>(step.guard->expected), guard_id);
          result.guards_.push_back({depth, pc, i,
                                    Guard{GuardKind::Branch, 1 - step.guard->expected},
                                    wrote_output});
          break;
        }
        case Opcode::Jump: break;
        default: unsupported("recorded CESK instruction requires portable replay");
      }
    }
    result.completion_ = {depth, steps.back().successor, steps.size(), {}, wrote_output};
    emit(Op::Finish, result.completion_.pc);
    auto code = jit::compile(ir, jit::Target::Amd64SysV);
    if (!code) return Result<NativeLoop>::err(code.error());
    result.code_ = std::move(code.value());
    return Result<NativeLoop>::ok(std::move(result));
  } catch (const Error& error) {
    return Result<NativeLoop>::err(error);
  } catch (const std::bad_alloc&) {
    return Result<NativeLoop>::err({Error::Code::ResourceLimit, "native loop compilation allocation failed"});
  }
}

std::optional<NativeLoop::Exit> NativeLoop::run(MachineState& state, size_t stack_limit) const {
  try {
    const size_t base = state.continuations.empty() ? 0 : state.continuations.back().stack_base;
    if (base > state.stack.size() || state.stack.size() - base != entry_depth_ ||
        maximum_depth_ > state.stack.max_size() - base ||
        (stack_limit && (base > stack_limit || maximum_depth_ > stack_limit - base)) ||
        state.stack_tags.lower_bound(base + first_touched_) != state.stack_tags.end())
      return {};

    std::vector<size_t> addresses;
    std::vector<Cell> locals{state.flag, state.output};
    std::unordered_set<size_t> seen;
    for (const auto lexical : locals_) {
      if (lexical >= state.environment.size()) return {};
      const auto address = state.environment[state.environment.size() - lexical - 1];
      if (address >= state.store.size() || state.store_tags.contains(address) ||
          !seen.insert(address).second)
        return {};
      addresses.push_back(address);
      locals.push_back(state.store[address]);
    }
    std::vector<Cell> operands(maximum_depth_);
    std::copy(state.stack.begin() + base, state.stack.end(), operands.begin());
    jit::TraceContext context{locals.data(), locals.size(), operands.data(), operands.size()};
    const auto ran = jit::run(code_, context);
    // The guest prefix isn't visible yet. Replaying restores exact faults and
    // resource diagnostics, without duplicating any committed guest effects.
    if (!ran) return {};
    const auto& outcome = ran.value();
    const auto& boundary = outcome.kind == jit::OutcomeKind::GuardExit
      ? guards_.at(outcome.guard_id - 1) : completion_;
    state.stack.resize(base + boundary.depth);
    std::copy_n(operands.begin(), boundary.depth, state.stack.begin() + base);
    for (size_t i = 0; i < addresses.size(); ++i) state.store[addresses[i]] = locals[i + 2];
    state.flag = locals[0] != 0;
    if (boundary.wrote_output) {
      state.output = locals[1];
      state.output_kind = MachineState::ValueKind::Integer;
    }
    state.pc = boundary.pc;
    return Exit{boundary.committed, boundary.actual};
  } catch (const std::bad_alloc&) {
    return {};
  }
}

} // namespace limestone::traceml::cesk_theta::detail
