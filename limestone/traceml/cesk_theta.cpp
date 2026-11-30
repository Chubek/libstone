#include "cesk_theta.hpp"
#include "integer_ops.h"

#include <algorithm>
#include <bit>
#include <limits>
#include <map>

namespace limestone::traceml::cesk_theta {
class Suspension {
public:
  std::shared_ptr<const Program> tape;
  MachineState state;
};

namespace {
using Kind = MachineState::ValueKind;
using Tags = MachineState::Tags;
using HeapObject = MachineState::HeapObject;

struct Value {
  Cell cell;
  Kind kind = Kind::Integer;
  bool operator==(const Value&) const = default;
};

Value value_at(const std::vector<Cell>& cells, const Tags& tags, size_t index) {
  const auto tag = tags.find(index);
  return {cells[index], tag == tags.end() ? Kind::Integer : tag->second};
}

void set_value(std::vector<Cell>& cells, Tags& tags, size_t index, Value value) {
  cells[index] = value.cell;
  if (value.kind == Kind::Integer) tags.erase(index);
  else tags.insert_or_assign(index, value.kind);
}

void truncate(MachineState& state, size_t size) {
  state.stack.resize(size);
  state.stack_tags.erase(state.stack_tags.lower_bound(size), state.stack_tags.end());
}

[[noreturn]] void fail(size_t pc, const char* message, Error::Code code = Error::Code::InvalidArgument) {
  throw Error{code, "CESK-Theta pc " + std::to_string(pc) + ": " + message};
}

constexpr bool is_apply(Opcode op) {
  return op == Opcode::Apply0 || op == Opcode::Apply1 || op == Opcode::Apply2 || op == Opcode::Apply3 ||
         (op >= Opcode::TailApply0 && op <= Opcode::TailApply3);
}

constexpr bool is_barrier(Opcode op) {
  return op == Opcode::CallForeign || op == Opcode::Throw || op == Opcode::Suspend;
}

constexpr bool is_loop_edge(Opcode op, size_t from, size_t to) {
  return (op == Opcode::Jump || op == Opcode::Branch) && to <= from;
}

constexpr std::optional<GuardKind> guard_kind(Opcode op) {
  if (op == Opcode::Branch) return GuardKind::Branch;
  if (is_apply(op)) return GuardKind::CallTarget;
  if (op == Opcode::Return) return GuardKind::ReturnTarget;
  return std::nullopt;
}

void verify_tape(std::span<const Instruction> tape, size_t lexical_limit, size_t foreign_count) {
  if (tape.empty()) fail(0, "empty instruction tape");
  for (size_t pc = 0; pc < tape.size(); ++pc) {
    const auto [op, operand, alternative] = tape[pc];
    const auto target = [&](Cell value) {
      if (value < 0 || static_cast<uint64_t>(value) >= tape.size())
        fail(pc, "control target outside instruction tape");
    };
    if (op > Opcode::TailApply3)
      fail(pc, "unknown opcode");
    if (op != Opcode::Branch && alternative != 0)
      fail(pc, "unexpected alternative operand");
    switch (op) {
      case Opcode::Branch: target(alternative); [[fallthrough]];
      case Opcode::Jump:
      case Opcode::Lambda: target(operand); break;
      case Opcode::Constant: break;
      case Opcode::Load:
      case Opcode::Store:
        if (operand < 0 || static_cast<uint64_t>(operand) > std::numeric_limits<size_t>::max() ||
            (lexical_limit && static_cast<uint64_t>(operand) >= lexical_limit))
          fail(pc, "invalid lexical index");
        break;
      case Opcode::MakeTuple:
      case Opcode::TupleGet:
      case Opcode::MakeRecord:
      case Opcode::RecordGet:
        if (operand < 0 || static_cast<uint64_t>(operand) > std::numeric_limits<size_t>::max())
          fail(pc, "invalid aggregate operand");
        break;
      case Opcode::MakeVariant: break;
      case Opcode::CallForeign:
        if (operand < 0 || static_cast<uint64_t>(operand) >= foreign_count)
          fail(pc, "invalid foreign operation index");
        break;
      case Opcode::Suspend:
        if (operand < 0 || operand > static_cast<Cell>(SuspendReason::ForeignCall))
          fail(pc, "invalid suspension reason");
        break;
      default:
        if (operand != 0) fail(pc, "unexpected instruction operand");
    }
  }
}

size_t stack_inputs(const MachineState& state) {
  return state.stack.size() -
    (state.continuations.empty() ? 0 : state.continuations.back().stack_base);
}

void require_inputs(const MachineState& state, size_t count) {
  if (stack_inputs(state) < count) fail(state.pc, "operand stack underflow");
}

size_t store_address(const MachineState& state, size_t index) {
  if (index >= state.environment.size()) fail(state.pc, "unbound lexical index");
  // Only Apply creates bindings; Restore and Lambda only copy those addresses.
  return state.environment[state.environment.size() - 1 - index];
}

struct StorageLimit {
  const char* message;
  bool collectible = false;
};

void check_limit(size_t size, size_t growth, size_t limit, const char* message,
                 bool collectible = false) {
  if (limit && (size > limit || growth > limit - size)) throw StorageLimit{message, collectible};
}

void push(MachineState& state, Value value, size_t stack_limit) {
  check_limit(state.stack.size(), 1, stack_limit, "operand stack limit reached");
  state.stack.push_back(value.cell);
  if (value.kind != Kind::Integer) state.stack_tags.emplace(state.stack.size() - 1, value.kind);
}

Value stack_at(const MachineState& state, size_t index) {
  return value_at(state.stack, state.stack_tags, index);
}

Cell as_integer(const MachineState& state, Value value) {
  if (value.kind != Kind::Integer) fail(state.pc, "expected integer operand");
  return value.cell;
}

struct Transition {
  size_t successor;
  std::optional<Guard> observed = std::nullopt;
  bool side_exit = false;
  std::optional<SuspendReason> suspended = std::nullopt;
};

using Handler = Transition (*)(MachineState&, const Instruction&, const TraceStep*, const ExecutionOptions&);

// One semantic kernel for both tiers. Each Op is specialized once by C++; the
// interpreter selects it from the tape opcode, replay uses prebound handlers.
// A replay guard MUST be checked before any effect of that guest instruction.
template<Opcode Op>
Transition transition(MachineState& state, const Instruction& ins, const TraceStep* replay,
                      const ExecutionOptions& options) {
  const auto& limits = options.limits;
  const auto next = state.pc + 1;
  auto edge = [replay](size_t successor, Guard observed) -> Transition {
    if (!replay) return {successor, observed};
    if (replay->guard->expected != observed.expected) return {successor, observed, true};
    return {replay->successor, observed};
  };
  if constexpr (Op == Opcode::Constant) {
    push(state, {ins.operand}, limits.stack);
  } else if constexpr (Op == Opcode::Load) {
    const auto address = store_address(state, static_cast<size_t>(ins.operand));
    push(state, value_at(state.store, state.store_tags, address), limits.stack);
  } else if constexpr (Op == Opcode::Store) {
    require_inputs(state, 1);
    set_value(state.store, state.store_tags, store_address(state, static_cast<size_t>(ins.operand)),
              stack_at(state, state.stack.size() - 1));
    truncate(state, state.stack.size() - 1);
  } else if constexpr (Op == Opcode::Lambda) {
    check_limit(state.closures.size(), 1, limits.closures, "closure limit reached", true);
    push(state, {static_cast<Cell>(state.closures.size()),
                 state.typed_closures ? Kind::Closure : Kind::Integer}, limits.stack);
    state.closures.push_back({static_cast<size_t>(ins.operand), state.environment});
  } else if constexpr (is_apply(Op)) {
    constexpr bool tail = Op >= Opcode::TailApply0;
    constexpr size_t count = tail ? static_cast<unsigned>(Op) - static_cast<unsigned>(Opcode::TailApply0) :
      Op == Opcode::Apply0 ? 0 : static_cast<unsigned>(Op) - static_cast<unsigned>(Opcode::Apply1) + 1;
    if constexpr (tail) {
      if (state.continuations.empty()) fail(state.pc, "tail call without a continuation");
    }
    require_inputs(state, count + 1);
    const auto [handle, kind] = stack_at(state, state.stack.size() - 1);
    if (kind != (state.typed_closures ? Kind::Closure : Kind::Integer) ||
        handle < 0 || static_cast<uint64_t>(handle) >= state.closures.size())
      fail(state.pc, "invalid closure handle");
    const auto& closure = state.closures[static_cast<size_t>(handle)];
    const auto path = edge(closure.entry_pc, {GuardKind::CallTarget, closure.entry_pc});
    if (path.side_exit) return path;
    check_limit(state.store.size(), count, limits.store, "store limit reached", true);
    if constexpr (!tail)
      check_limit(state.continuations.size(), 1, limits.continuations, "continuation limit reached");
    check_limit(closure.environment.size(), count, limits.environment, "environment limit reached");

    const auto base = state.stack.size() - count - 1;
    const auto first_address = state.store.size();
    auto captured = closure.environment;
    // Push in reverse argument order so argument 0 is the newest binding.
    for (size_t i = count; i > 0; --i) captured.push_back(first_address + i - 1);
    for (size_t i = 0; i < count; ++i) {
      const auto value = stack_at(state, base + i);
      if (value.kind != Kind::Integer) state.store_tags.emplace(state.store.size(), value.kind);
      state.store.push_back(value.cell);
    }
    if constexpr (!tail)
      state.continuations.push_back({next, base, std::move(state.environment)});
    state.environment = std::move(captured);
    truncate(state, tail ? state.continuations.back().stack_base : base);
    return path;
  } else if constexpr (Op == Opcode::Return) {
    if (state.continuations.empty()) fail(state.pc, "return without a continuation");
    require_inputs(state, 1);
    auto& frame = state.continuations.back();
    const auto path = edge(frame.return_pc, {GuardKind::ReturnTarget, frame.return_pc});
    if (path.side_exit) return path;
    const auto value = stack_at(state, state.stack.size() - 1);
    truncate(state, frame.stack_base + 1);
    set_value(state.stack, state.stack_tags, frame.stack_base, value);
    state.environment = std::move(frame.environment);
    state.continuations.pop_back();
    return path;
  } else if constexpr (Op == Opcode::Swap) {
    require_inputs(state, 2);
    const auto lhs = state.stack.size() - 2, rhs = lhs + 1;
    const auto a = stack_at(state, lhs), b = stack_at(state, rhs);
    set_value(state.stack, state.stack_tags, lhs, b);
    set_value(state.stack, state.stack_tags, rhs, a);
  } else if constexpr (Op == Opcode::Test || Op == Opcode::Print || Op == Opcode::Neg ||
                       Op == Opcode::CheckedNeg || Op == Opcode::Drop || Op == Opcode::Throw) {
    require_inputs(state, 1);
    const auto value = stack_at(state, state.stack.size() - 1);
    if constexpr (Op == Opcode::Neg) {
      state.stack.back() = std::bit_cast<Cell>(uint64_t{0} - static_cast<uint64_t>(as_integer(state, value)));
    } else if constexpr (Op == Opcode::CheckedNeg) {
      if (traceml_integer_op(TRACEML_NEG, as_integer(state, value), 0, &state.stack.back()) != TRACEML_OK)
        fail(state.pc, "signed integer overflow");
    } else {
      if constexpr (Op == Opcode::Test) state.flag = as_integer(state, value) != 0;
      if constexpr (Op == Opcode::Print) {
        state.output = value.cell;
        state.output_kind = value.kind;
      }
      if constexpr (Op == Opcode::Throw) {
        state.exception = value.cell;
        state.exception_kind = value.kind;
      }
      truncate(state, state.stack.size() - 1);
      if constexpr (Op == Opcode::Throw) return {next, {}, false, SuspendReason::GuestException};
    }
  } else if constexpr (Op == Opcode::Suspend) {
    return {next, {}, false, static_cast<SuspendReason>(ins.operand)};
  } else if constexpr (Op == Opcode::MakeTuple || Op == Opcode::MakeRecord || Op == Opcode::MakeVariant) {
    constexpr auto kind = Op == Opcode::MakeTuple ? HeapObject::Kind::Tuple :
      Op == Opcode::MakeRecord ? HeapObject::Kind::Record : HeapObject::Kind::Variant;
    const size_t count = Op == Opcode::MakeVariant ? 1 : static_cast<size_t>(ins.operand);
    require_inputs(state, count);
    check_limit(state.heap.size(), 1, limits.heap, "heap limit reached", true);
    const auto base = state.stack.size() - count;
    check_limit(base, 1, limits.stack, "operand stack limit reached");
    HeapObject object;
    object.kind = kind;
    if constexpr (Op == Opcode::MakeVariant) object.tag = ins.operand;
    object.fields.assign(state.stack.begin() + base, state.stack.end());
    for (auto it = state.stack_tags.lower_bound(base); it != state.stack_tags.end(); ++it)
      object.field_tags.emplace(it->first - base, it->second);
    const auto handle = static_cast<Cell>(state.heap.size());
    state.heap.push_back(std::move(object));
    truncate(state, base);
    push(state, {handle, Kind::Heap}, limits.stack);
  } else if constexpr (Op == Opcode::TupleGet || Op == Opcode::RecordGet ||
                       Op == Opcode::VariantTag || Op == Opcode::VariantValue) {
    constexpr auto kind = Op == Opcode::TupleGet ? HeapObject::Kind::Tuple :
      Op == Opcode::RecordGet ? HeapObject::Kind::Record : HeapObject::Kind::Variant;
    require_inputs(state, 1);
    const auto top = state.stack.size() - 1;
    const auto handle = stack_at(state, top);
    if (handle.kind != Kind::Heap || handle.cell < 0 || static_cast<uint64_t>(handle.cell) >= state.heap.size())
      fail(state.pc, "invalid aggregate reference");
    const auto& object = state.heap[static_cast<size_t>(handle.cell)];
    if (object.kind != kind) fail(state.pc, "wrong aggregate kind");
    if constexpr (Op == Opcode::VariantTag) {
      set_value(state.stack, state.stack_tags, top, {object.tag});
    } else {
      const size_t index = Op == Opcode::VariantValue ? 0 : static_cast<size_t>(ins.operand);
      if (index >= object.fields.size()) fail(state.pc, "aggregate index out of range");
      set_value(state.stack, state.stack_tags, top, value_at(object.fields, object.field_tags, index));
    }
  } else if constexpr (Op == Opcode::CallForeign) {
    const auto& foreign = options.foreigns[static_cast<size_t>(ins.operand)];
    require_inputs(state, foreign.arity);
    const auto base = state.stack.size() - foreign.arity;
    check_limit(base, 1, limits.stack, "operand stack limit reached");
    if (state.stack_tags.lower_bound(base) != state.stack_tags.end())
      fail(state.pc, "foreign operation requires integer arguments");
    if (!foreign.apply) fail(state.pc, "missing foreign operation callback");
    // Reserve before invoking the effectful callback; commit requires only
    // shrinking the stack or pushing one integer into existing storage.
    if (base == state.stack.size() && base == state.stack.capacity()) {
      if (base == state.stack.max_size()) fail(state.pc, "operand stack exhausted", Error::Code::ResourceLimit);
      state.stack.reserve(base + 1);
    }
    std::optional<Result<Cell>> returned;
    try {
      returned.emplace(foreign.apply(std::span<const Cell>(state.stack).subspan(base), state));
    } catch (const ExecutionOptions::GuestThrow& raised) {
      if (!foreign.may_throw) fail(state.pc, "undeclared foreign guest exception", Error::Code::Internal);
      state.exception = raised.value;
      state.exception_kind = Kind::Integer;
      truncate(state, base);
      return {next, {}, false, SuspendReason::GuestException};
    } catch (...) {
      fail(state.pc, "foreign operation callback threw", Error::Code::Internal);
    }
    if (!*returned) {
      const auto& error = returned->error();
      throw Error{error.code, "CESK-Theta pc " + std::to_string(state.pc) +
        ": foreign operation " + foreign.name + ": " + error.message};
    }
    truncate(state, base);
    push(state, {returned->value()}, limits.stack);
  } else if constexpr (Op == Opcode::Branch) {
    return edge(static_cast<size_t>(state.flag ? ins.operand : ins.alternative),
                {GuardKind::Branch, static_cast<size_t>(state.flag)});
  } else if constexpr (Op == Opcode::Jump) {
    return {replay ? replay->successor : static_cast<size_t>(ins.operand)};
  } else if constexpr (Op == Opcode::Stop) {
    return {next};
  } else {
    require_inputs(state, 2);
    const auto lhs = state.stack.size() - 2;
    Cell result = 0;
    if constexpr (Op == Opcode::Eq || Op == Opcode::Ne) {
      result = (stack_at(state, lhs) == stack_at(state, lhs + 1)) == (Op == Opcode::Eq);
    } else {
      const auto a = as_integer(state, stack_at(state, lhs)), b = as_integer(state, stack_at(state, lhs + 1));
      const auto ua = static_cast<uint64_t>(a), ub = static_cast<uint64_t>(b);
      if constexpr (Op == Opcode::Add) result = std::bit_cast<Cell>(ua + ub);
      else if constexpr (Op == Opcode::Sub) result = std::bit_cast<Cell>(ua - ub);
      else if constexpr (Op == Opcode::Mul) result = std::bit_cast<Cell>(ua * ub);
      else if constexpr (Op == Opcode::Div || Op == Opcode::Mod) {
        if (b == 0 || (a == std::numeric_limits<Cell>::min() && b == -1))
          fail(state.pc, Op == Opcode::Div ? "invalid signed division" : "invalid signed remainder");
        result = Op == Opcode::Div ? a / b : a % b;
      } else if constexpr (Op == Opcode::Lt) result = a < b;
      else if constexpr (Op == Opcode::Le) result = a <= b;
      else if constexpr (Op == Opcode::Gt) result = a > b;
      else if constexpr (Op == Opcode::Ge) result = a >= b;
      else if constexpr (Op == Opcode::BitAnd) result = std::bit_cast<Cell>(ua & ub);
      else if constexpr (Op == Opcode::BitOr) result = std::bit_cast<Cell>(ua | ub);
      else if constexpr (Op == Opcode::BitXor) result = std::bit_cast<Cell>(ua ^ ub);
      else if constexpr (Op == Opcode::Shl || Op == Opcode::Shr) {
        if (ub >= 64) fail(state.pc, "invalid shift count");
        result = Op == Opcode::Shl ? std::bit_cast<Cell>(ua << ub) : a >> ub;
      } else if constexpr (Op == Opcode::CheckedAdd || Op == Opcode::CheckedSub || Op == Opcode::CheckedMul) {
        constexpr auto checked = Op == Opcode::CheckedAdd ? TRACEML_ADD :
          Op == Opcode::CheckedSub ? TRACEML_SUB : TRACEML_MUL;
        if (traceml_integer_op(checked, a, b, &result) != TRACEML_OK)
          fail(state.pc, "signed integer overflow");
      }
    }
    truncate(state, lhs + 1);
    set_value(state.stack, state.stack_tags, lhs, {result});
  }
  return {replay ? replay->successor : next};
}

Handler dispatch(Opcode opcode) {
  switch (opcode) {
#define CESK_HANDLER(op) case Opcode::op: return transition<Opcode::op>
    CESK_HANDLER(Constant); CESK_HANDLER(Load); CESK_HANDLER(Store); CESK_HANDLER(Lambda);
    CESK_HANDLER(Apply1); CESK_HANDLER(Apply2); CESK_HANDLER(Apply3); CESK_HANDLER(Return);
    CESK_HANDLER(Test); CESK_HANDLER(Branch); CESK_HANDLER(Jump);
    CESK_HANDLER(Add); CESK_HANDLER(Sub); CESK_HANDLER(Mul); CESK_HANDLER(Div); CESK_HANDLER(Neg);
    CESK_HANDLER(Eq); CESK_HANDLER(Ne); CESK_HANDLER(Lt); CESK_HANDLER(Le);
    CESK_HANDLER(Gt); CESK_HANDLER(Ge); CESK_HANDLER(Print); CESK_HANDLER(Stop);
    CESK_HANDLER(Mod); CESK_HANDLER(BitAnd); CESK_HANDLER(BitOr); CESK_HANDLER(BitXor);
    CESK_HANDLER(Shl); CESK_HANDLER(Shr);
    CESK_HANDLER(MakeTuple); CESK_HANDLER(TupleGet); CESK_HANDLER(MakeRecord); CESK_HANDLER(RecordGet);
    CESK_HANDLER(MakeVariant); CESK_HANDLER(VariantTag); CESK_HANDLER(VariantValue);
    CESK_HANDLER(CallForeign); CESK_HANDLER(Throw); CESK_HANDLER(Suspend);
    CESK_HANDLER(Apply0); CESK_HANDLER(Swap); CESK_HANDLER(Drop);
    CESK_HANDLER(CheckedAdd); CESK_HANDLER(CheckedSub); CESK_HANDLER(CheckedMul); CESK_HANDLER(CheckedNeg);
    CESK_HANDLER(TailApply0); CESK_HANDLER(TailApply1); CESK_HANDLER(TailApply2); CESK_HANDLER(TailApply3);
#undef CESK_HANDLER
  }
  throw Error{Error::Code::Internal, "CESK-Theta opcode was not verified"};
}

// Compile a closed recorded path to a predecoded array of handlers. Guards
// are mandatory for exactly the control transfers that depend on red state.
// Keep verification here so a recorder bug cannot install a partial trace.
std::vector<Handler> compile_loop(const LoopTrace& trace, std::span<const Instruction> tape) {
  std::vector<Handler> code;
  code.reserve(trace.steps.size());
  size_t pc = trace.header;
  for (const auto& step : trace.steps) {
    const auto op = step.instruction.opcode;
    const auto kind = guard_kind(op);
    if (pc >= tape.size() || step.pc != pc || step.instruction != tape[pc] ||
        step.successor >= tape.size() || op == Opcode::Stop || is_barrier(op) ||
        kind != (step.guard ? std::optional{step.guard->kind} : std::nullopt))
      fail(pc, "invalid recorded trace control edge", Error::Code::Internal);
    size_t expected = pc + 1;
    if (op == Opcode::Jump) expected = static_cast<size_t>(step.instruction.operand);
    if (op == Opcode::Branch) {
      if (step.guard->expected > 1) fail(pc, "invalid branch guard", Error::Code::Internal);
      expected = static_cast<size_t>(
        step.guard->expected ? step.instruction.operand : step.instruction.alternative);
    } else if (kind) {
      expected = step.guard->expected;
    }
    if (step.successor != expected)
      fail(pc, "invalid recorded trace successor", Error::Code::Internal);
    pc = step.successor;
    code.push_back(dispatch(op));
  }
  if (code.empty() || pc != trace.header)
    fail(trace.header, "trace does not close at its header", Error::Code::Internal);
  return code;
}

struct Header {
  size_t hits = 0;
  std::optional<size_t> trace_index;
  bool attempted = false;
};

size_t compact(MachineState& state) {
  if (!state.typed_closures)
    fail(state.pc, "reclamation requires typed closures", Error::Code::Unsupported);
  enum class Table { Store, Closure, Heap };
  constexpr size_t dead = std::numeric_limits<size_t>::max();
  std::vector<size_t> stores(state.store.size(), dead), closures(state.closures.size(), dead),
                      heaps(state.heap.size(), dead);
  std::vector<std::pair<Table, size_t>> pending;
  const auto mark = [&](Table table, std::vector<size_t>& live, size_t index) {
    if (index >= live.size()) fail(state.pc, "invalid reference in machine state");
    if (live[index] == dead) {
      live[index] = 0;
      pending.emplace_back(table, index);
    }
  };
  const auto mark_index = [&](Table table, std::vector<size_t>& live, Cell cell) {
    if (cell < 0 || static_cast<uint64_t>(cell) >= live.size())
      fail(state.pc, "invalid reference in machine state");
    mark(table, live, static_cast<size_t>(cell));
  };
  const auto mark_value = [&](Value value) {
    switch (value.kind) {
      case Kind::Integer: break;
      case Kind::Closure: mark_index(Table::Closure, closures, value.cell); break;
      case Kind::Heap: mark_index(Table::Heap, heaps, value.cell); break;
      default: fail(state.pc, "invalid value kind in machine state");
    }
  };
  const auto mark_tagged = [&](const std::vector<Cell>& cells, const Tags& tags) {
    for (const auto& [index, kind] : tags) {
      if (index >= cells.size()) fail(state.pc, "invalid tag index in machine state");
      mark_value({cells[index], kind});
    }
  };
  const auto mark_environment = [&](const std::vector<size_t>& environment) {
    for (const auto index : environment) mark(Table::Store, stores, index);
  };
  mark_tagged(state.stack, state.stack_tags);
  mark_environment(state.environment);
  for (const auto& frame : state.continuations) mark_environment(frame.environment);
  mark_value({state.output, state.output_kind});
  if (state.exception) mark_value({*state.exception, state.exception_kind});
  while (!pending.empty()) {
    const auto [table, index] = pending.back();
    pending.pop_back();
    switch (table) {
      case Table::Store: mark_value(value_at(state.store, state.store_tags, index)); break;
      case Table::Closure: mark_environment(state.closures[index].environment); break;
      case Table::Heap: mark_tagged(state.heap[index].fields, state.heap[index].field_tags); break;
    }
  }

  const auto assign_indices = [dead](std::vector<size_t>& live) {
    size_t size = 0;
    for (auto& index : live)
      if (index != dead) index = size++;
    return live.size() - size;
  };
  const auto reclaimed = assign_indices(stores) + assign_indices(closures) + assign_indices(heaps);
  if (!reclaimed) return 0;
  const auto remap_cell = [&](Cell& cell, Kind kind) {
    if (kind == Kind::Heap) cell = static_cast<Cell>(heaps[static_cast<size_t>(cell)]);
    if (kind == Kind::Closure) cell = static_cast<Cell>(closures[static_cast<size_t>(cell)]);
  };
  const auto remap_tagged = [&](std::vector<Cell>& cells, const Tags& tags) {
    for (const auto& [index, kind] : tags) remap_cell(cells[index], kind);
  };
  const auto remap_environment = [&](std::vector<size_t>& environment) {
    for (auto& index : environment) index = stores[index];
  };
  // Prepare the only allocating part of the commit before changing state.
  Tags remapped_store_tags;
  for (const auto& [index, kind] : state.store_tags) {
    if (index >= stores.size()) fail(state.pc, "invalid store tag index in machine state");
    if (stores[index] != dead) remapped_store_tags.emplace(stores[index], kind);
  }
  for (size_t i = 0; i < stores.size(); ++i) {
    if (stores[i] == dead) continue;
    auto [cell, kind] = value_at(state.store, state.store_tags, i);
    remap_cell(cell, kind);
    state.store[stores[i]] = cell;
  }
  state.store.resize(state.store.size() - std::count(stores.begin(), stores.end(), dead));
  state.store_tags.swap(remapped_store_tags);
  const auto sweep = [dead](auto& objects, const auto& indices, auto remap) {
    size_t size = 0;
    for (size_t i = 0; i < indices.size(); ++i) {
      if (indices[i] == dead) continue;
      remap(objects[i]);
      if (i != size) objects[size] = std::move(objects[i]);
      ++size;
    }
    objects.resize(size);
  };
  sweep(state.closures, closures, [&](auto& closure) { remap_environment(closure.environment); });
  sweep(state.heap, heaps, [&](auto& heap) { remap_tagged(heap.fields, heap.field_tags); });
  remap_environment(state.environment);
  for (auto& frame : state.continuations) remap_environment(frame.environment);
  remap_tagged(state.stack, state.stack_tags);
  remap_cell(state.output, state.output_kind);
  if (state.exception) remap_cell(*state.exception, state.exception_kind);
  return reclaimed;
}

void verify_storage(const MachineState& state, const ExecutionOptions& options) {
  if (options.collect_on_pressure && (!state.typed_closures || !options.foreigns.empty()))
    fail(state.pc, "reclamation requires typed closures and no foreign callbacks", Error::Code::Unsupported);
  const auto& lim = options.limits;
  try {
    check_limit(state.stack.size(), 0, lim.stack, "initial stack exceeds limit");
    check_limit(state.store.size(), 0, lim.store, "initial store exceeds limit");
    check_limit(state.continuations.size(), 0, lim.continuations, "initial continuations exceed limit");
    check_limit(state.closures.size(), 0, lim.closures, "initial closures exceed limit");
    check_limit(state.heap.size(), 0, lim.heap, "initial heap exceeds limit");
    check_limit(state.environment.size(), 0, lim.environment, "initial environment exceeds limit");
    for (const auto& frame : state.continuations)
      check_limit(frame.environment.size(), 0, lim.environment, "saved environment exceeds limit");
    for (const auto& closure : state.closures)
      check_limit(closure.environment.size(), 0, lim.environment, "captured environment exceeds limit");
  } catch (const StorageLimit& limit) {
    fail(state.pc, limit.message, Error::Code::ResourceLimit);
  }
}

ExecutionResult run(std::shared_ptr<const Program> code, MachineState initial,
                    const ExecutionOptions& options) {
  const auto& tape = *code;
  ExecutionResult result;
  result.state = std::move(initial);
  auto& state = result.state;
  verify_storage(state, options);

  const bool tracing = options.hot_threshold && options.max_trace_length && options.max_traces;
  std::map<size_t, Header> headers;
  std::optional<LoopTrace> recording;
  std::vector<std::vector<Handler>> cache; // Parallel to result.traces.
  std::optional<size_t> active_trace;
  size_t cursor = 0;

  const auto suspend = [&](SuspendReason reason, bool resumable = true) {
    result.suspended = reason;
    if (recording) ++result.abandoned_recordings;
    if (resumable) result.checkpoint = std::make_shared<const Suspension>(Suspension{code, state});
  };
  const auto commit = [&](size_t pc, const Instruction& ins, const Transition& outcome, bool traced) {
    state.pc = outcome.successor;
    ++result.steps;
    ++(traced ? result.traced_steps : result.interpreted_steps);
    if (options.step_observer) {
      try {
        options.step_observer({pc, state.pc, ins, outcome.observed, &state, traced});
      } catch (...) {
        fail(pc, "step observer threw", Error::Code::Internal);
      }
    }
  };
  const auto step = [&](Handler handler, const Instruction& ins, const TraceStep* replay) {
    try {
      return handler(state, ins, replay, options);
    } catch (const StorageLimit& limit) {
      if (limit.collectible && options.collect_on_pressure) {
        ++result.collections;
        result.reclaimed_cells += compact(state);
        try {
          return handler(state, ins, replay, options);
        } catch (const StorageLimit& retried) {
          fail(state.pc, retried.message, Error::Code::ResourceLimit);
        }
      }
      fail(state.pc, limit.message, Error::Code::ResourceLimit);
    }
  };

  for (;;) {
    const auto pc = state.pc;
    if (options.suspend_after_steps && result.steps == options.suspend_after_steps) {
      suspend(SuspendReason::Budget);
      return result;
    }
    if (pc >= tape.size()) fail(pc, "fell off instruction tape without Stop");
    if (result.steps == options.step_limit)
      fail(pc, "execution step limit reached", Error::Code::ResourceLimit);
    if (options.cancelled && options.cancelled()) {
      if (options.suspend_on_cancellation) {
        suspend(SuspendReason::Cancellation);
        return result;
      }
      fail(pc, "execution cancelled", Error::Code::Interrupted);
    }

    if (!active_trace && !recording && tracing) {
      if (const auto it = headers.find(pc); it != headers.end() && it->second.trace_index) {
        active_trace = it->second.trace_index;
        cursor = 0;
        ++result.trace_entries;
      }
    }
    if (active_trace) {
      const auto index = *active_trace;
      const auto& recorded = result.traces[index].steps[cursor];
      const auto outcome = step(cache[index][cursor], recorded.instruction, &recorded);
      if (!outcome.side_exit) {
        commit(pc, recorded.instruction, outcome, true);
        if (++cursor == cache[index].size()) {
          ++result.completed_trace_iterations;
          active_trace.reset();
        }
        continue;
      }
      result.side_exits.push_back({index, pc, result.steps, *recorded.guard, outcome.observed->expected});
      active_trace.reset();
      // The guard did not commit this instruction. Fall through to the
      // interpreter once at the same pc, without rechecking the guest budget.
    }

    const auto& ins = tape[pc];
    const auto outcome = step(dispatch(ins.opcode), ins, nullptr);
    commit(pc, ins, outcome, false);
    if (outcome.suspended) {
      suspend(*outcome.suspended, *outcome.suspended != SuspendReason::GuestException);
      return result;
    }
    if (ins.opcode == Opcode::Stop) {
      if (recording) ++result.abandoned_recordings;
      return result;
    }

    if (recording && is_barrier(ins.opcode)) {
      ++result.abandoned_recordings;
      recording.reset();
    } else if (recording) {
      recording->steps.push_back({pc, state.pc, ins, outcome.observed});
      if (state.pc == recording->header) {
        cache.push_back(compile_loop(*recording, tape));
        headers.at(recording->header).trace_index = result.traces.size();
        result.traces.push_back(std::move(*recording));
        recording.reset();
      } else if (recording->steps.size() == options.max_trace_length) {
        ++result.abandoned_recordings;
        recording.reset();
      }
    } else if (tracing && cache.size() < options.max_traces &&
               is_loop_edge(ins.opcode, pc, state.pc)) {
      auto& header = headers[state.pc];
      // Each header gets one recording attempt. A path that cannot close
      // within the budget remains interpreted rather than repeatedly retracing.
      if (!header.attempted && ++header.hits == options.hot_threshold) {
        header.attempted = true;
        recording = LoopTrace{state.pc, {}};
      }
    }
  }
}

template<class T, class Fn>
Result<T> checked(Fn&& fn) {
  try {
    return Result<T>::ok(fn());
  } catch (const Error& error) {
    return Result<T>::err(error);
  } catch (const std::bad_alloc&) {
    return Result<T>::err({Error::Code::ResourceLimit, "CESK-Theta allocation failed"});
  } catch (const std::length_error&) {
    return Result<T>::err({Error::Code::ResourceLimit, "CESK-Theta container limit reached"});
  } catch (const std::exception& error) {
    return Result<T>::err({Error::Code::Internal,
      std::string("CESK-Theta execution: ") + error.what()});
  } catch (...) {
    return Result<T>::err({Error::Code::Internal, "CESK-Theta execution exception"});
  }
}
} // namespace

Result<int> verify(std::span<const Instruction> tape) {
  return checked<int>([&] {
    verify_tape(tape, ExecutionOptions::Limits{}.environment, 0);
    return 0;
  });
}

Result<int> verify_extended(std::span<const Instruction> tape, size_t foreign_count) {
  return checked<int>([&] {
    verify_tape(tape, 0, foreign_count);
    return 0;
  });
}

Result<size_t> collect(MachineState& state, const ExecutionOptions&) {
  return checked<size_t>([&] { return compact(state); });
}

Result<ExecutionResult> execute(const Program& tape, std::span<const Cell> input,
                                const ExecutionOptions& options) {
  return checked<ExecutionResult>([&] {
    // A synchronous callback cannot invalidate a running tape or policy by
    // editing the caller's copies.
    auto code = std::make_shared<const Program>(tape);
    const auto policy = options;
    verify_tape(*code, policy.limits.environment, policy.foreigns.size());
    MachineState state;
    state.typed_closures = policy.typed_closures;
    if (policy.limits.stack && input.size() > policy.limits.stack)
      fail(0, "initial stack exceeds limit", Error::Code::ResourceLimit);
    state.stack.assign(input.begin(), input.end());
    return run(std::move(code), std::move(state), policy);
  });
}

Result<ExecutionResult> resume(const ExecutionResult& previous, const ExecutionOptions& options) {
  return checked<ExecutionResult>([&] {
    const auto checkpoint = previous.checkpoint;
    if (!checkpoint) fail(previous.state.pc, "execution has no resumable checkpoint");
    const auto policy = options;
    verify_tape(*checkpoint->tape, policy.limits.environment, policy.foreigns.size());
    return run(checkpoint->tape, checkpoint->state, policy);
  });
}

} // namespace limestone::traceml::cesk_theta
