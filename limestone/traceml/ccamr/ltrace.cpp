#include "ltrace.hpp"

#include <limits>

namespace limestone::traceml::ltrace {
namespace {
using Op = cesk_theta::Opcode;
using Code = Error::Code;

Result<int> invalid(std::string message) {
  return Result<int>::err({Code::InvalidArgument, std::move(message)});
}

struct Shape {
  size_t need = 0, push = 0;
};

std::optional<Shape> shape(Op op) {
  switch (op) {
    case Op::Constant: case Op::Load: return Shape{0, 1};
    case Op::Store: case Op::Drop: case Op::Test: return Shape{1, 0};
    case Op::Bind: return Shape{1, 0};
    case Op::Neg: return Shape{1, 1};
    case Op::Dup: return Shape{1, 2};
    case Op::Add: case Op::Sub: case Op::Mul:
    case Op::BitAnd: case Op::BitOr: case Op::BitXor:
    case Op::Eq: case Op::Ne: case Op::Lt: case Op::Le: case Op::Gt: case Op::Ge:
      return Shape{2, 1};
    case Op::Jump: case Op::Branch: case Op::Stop: return Shape{0, 0};
    default: return std::nullopt;
  }
}
} // namespace

const char* opcode_name(Op op) noexcept {
#define LTRACE_OP(x) case Op::x: return #x
  switch (op) {
    LTRACE_OP(Constant); LTRACE_OP(Load); LTRACE_OP(Store); LTRACE_OP(Lambda);
    LTRACE_OP(Apply1); LTRACE_OP(Apply2); LTRACE_OP(Apply3); LTRACE_OP(Return);
    LTRACE_OP(Test); LTRACE_OP(Branch); LTRACE_OP(Jump); LTRACE_OP(Add);
    LTRACE_OP(Sub); LTRACE_OP(Mul); LTRACE_OP(Div); LTRACE_OP(Neg);
    LTRACE_OP(Eq); LTRACE_OP(Ne); LTRACE_OP(Lt); LTRACE_OP(Le); LTRACE_OP(Gt);
    LTRACE_OP(Ge); LTRACE_OP(Print); LTRACE_OP(Stop); LTRACE_OP(Mod);
    LTRACE_OP(BitAnd); LTRACE_OP(BitOr); LTRACE_OP(BitXor); LTRACE_OP(Shl);
    LTRACE_OP(Shr); LTRACE_OP(MakeTuple); LTRACE_OP(TupleGet); LTRACE_OP(MakeRecord);
    LTRACE_OP(RecordGet); LTRACE_OP(MakeVariant); LTRACE_OP(VariantTag);
    LTRACE_OP(VariantValue); LTRACE_OP(CallForeign); LTRACE_OP(Throw);
    LTRACE_OP(Suspend); LTRACE_OP(Apply0); LTRACE_OP(Swap); LTRACE_OP(Drop);
    LTRACE_OP(CheckedAdd); LTRACE_OP(CheckedSub); LTRACE_OP(CheckedMul); LTRACE_OP(CheckedNeg);
    LTRACE_OP(TailApply0); LTRACE_OP(TailApply1); LTRACE_OP(TailApply2); LTRACE_OP(TailApply3);
    LTRACE_OP(BoxFloat); LTRACE_OP(FAdd); LTRACE_OP(FSub); LTRACE_OP(FMul);
    LTRACE_OP(FDiv); LTRACE_OP(FNeg); LTRACE_OP(FEq); LTRACE_OP(FLt); LTRACE_OP(FLe);
    LTRACE_OP(FGt); LTRACE_OP(FGe); LTRACE_OP(Bind); LTRACE_OP(Unbind); LTRACE_OP(Dup);
  }
#undef LTRACE_OP
  return "?";
}

Result<Analysis> analyze(std::span<const cesk_theta::Instruction> tape) {
  if (auto v = cesk_theta::verify_extended(tape, 0); !v)
    return Result<Analysis>::err(v.error());
  Analysis a;
  for (size_t pc = 0; pc < tape.size(); ++pc) {
    const auto& i = tape[pc];
    if (i.opcode == Op::Constant) ++a.constants;
    if (i.opcode == Op::Load) ++a.loads;
    if (i.opcode == Op::Store) ++a.stores;
    if (i.opcode == Op::Branch) {
      ++a.branches;
      a.backward_edges += static_cast<size_t>(i.alternative) <= pc;
    }
    if (i.opcode == Op::Branch || i.opcode == Op::Jump)
      a.backward_edges += static_cast<size_t>(i.operand) <= pc;
  }
  return Result<Analysis>::ok(a);
}

Result<int> validate(const ccamr_frontend::Module& m) {
  if (auto v = cesk_theta::verify_extended(m.tape, 0); !v) return v;
  if (m.source.size() != m.tape.size()) return invalid("trace source map has wrong size");
  const auto labels_ok = [&](const auto& pcs) {
    return std::is_sorted(pcs.begin(), pcs.end()) &&
      std::adjacent_find(pcs.begin(), pcs.end()) == pcs.end() &&
      (pcs.empty() || pcs.back() < m.tape.size());
  };
  if (!labels_ok(m.merge_points) || !labels_ok(m.explicit_guards))
    return invalid("invalid merge or guard source map");
  for (auto guard : m.explicit_guards)
    if (m.tape[guard].opcode != Op::Branch) return invalid("guard does not annotate a branch");
  std::unordered_set<std::string> names;
  size_t red = 0;
  for (const auto& p : m.parameters) {
    if (!names.insert(p.name).second) return invalid("duplicate parameter metadata");
    if (p.role == ccamr_frontend::Role::Red) {
      if (m.specialization.contains(p.name)) return invalid("red parameter in specialization");
      ++red;
    } else if (p.role == ccamr_frontend::Role::Green || p.role == ccamr_frontend::Role::Blue) {
      if (!m.specialization.contains(p.name)) return invalid("missing specialization parameter");
    } else {
      return invalid("invalid parameter role");
    }
  }
  if (m.specialization.size() != names.size() - red || red > m.slots)
    return invalid("inconsistent specialization or slot count");

  for (size_t pc = 0; pc < m.tape.size(); ++pc) {
    const auto& i = m.tape[pc];
    if (!shape(i.opcode)) return invalid("opcode outside CCAMR scalar frontend subset");
    if ((i.opcode == Op::Store || i.opcode == Op::Load) && static_cast<size_t>(i.operand) >= m.slots)
      return invalid("lexical index outside module slot layout");
  }

  // Verify the canonical allocation prefix, then verify reachable stack
  // heights. Fixed lexical cells mean loop bodies do not allocate storage.
  size_t entry = 0;
  for (size_t slot = 0; slot < m.slots; ++slot) {
    if (slot >= red && (entry >= m.tape.size() || m.tape[entry++] != cesk_theta::Instruction{Op::Constant}))
      return invalid("invalid local allocation prologue");
    if (entry >= m.tape.size() || m.tape[entry++] != cesk_theta::Instruction{Op::Bind})
      return invalid("invalid lexical binding prologue");
  }
  if (entry >= m.tape.size()) return invalid("missing translated entry body");
  for (size_t pc = entry; pc < m.tape.size(); ++pc) {
    const auto& i = m.tape[pc];
    if (i.opcode == Op::Bind) return invalid("unexpected allocation inside scalar frontend body");
    if (((i.opcode == Op::Branch || i.opcode == Op::Jump) && static_cast<size_t>(i.operand) < entry) ||
        (i.opcode == Op::Branch && static_cast<size_t>(i.alternative) < entry))
      return invalid("branch enters the allocation prologue");
  }
  for (auto pc : m.merge_points) if (pc < entry) return invalid("merge point in allocation prologue");

  std::vector<std::optional<size_t>> depths(m.tape.size());
  std::vector<size_t> pending{entry};
  depths[entry] = 0;
  while (!pending.empty()) {
    const auto pc = pending.back();
    pending.pop_back();
    const auto [op, target, alternate] = m.tape[pc];
    const auto ins = *shape(op);
    const auto depth = *depths[pc];
    if (op == Op::Stop) {
      if (depth != 1) return invalid("scalar entry must return one stack value");
      continue;
    }
    if (depth < ins.need) return invalid("stack underflow in scalar entry");
    const auto after = depth - ins.need + ins.push;
    const auto edge = [&](size_t next) {
      if (next >= m.tape.size()) return false;
      if (depths[next]) return *depths[next] == after;
      depths[next] = after;
      pending.push_back(next);
      return true;
    };
    if (op == Op::Branch) {
      if (!edge(static_cast<size_t>(target)) || !edge(static_cast<size_t>(alternate)))
        return invalid("inconsistent operand stack at branch");
    } else if (!edge(op == Op::Jump ? static_cast<size_t>(target) : pc + 1)) {
      return invalid("inconsistent operand stack or fallthrough outside scalar entry");
    }
  }
  return Result<int>::ok(0);
}

Result<Rewrite> rewrite(const trace_ir::Trace& input) {
  if (auto v = trace_ir::verify(input); !v) return Result<Rewrite>::err(v.error());
  Rewrite result{input, {}};
  result.report = trace_ir::optimize(result.trace);
  if (auto v = trace_ir::verify(result.trace); !v) return Result<Rewrite>::err(v.error());
  return Result<Rewrite>::ok(std::move(result));
}

Result<trace_ir::Trace> structured(const ccamr_frontend::Module& module,
                                 const cesk_theta::LoopTrace& path, uint32_t id) {
  using R = Result<trace_ir::Trace>;
  if (auto v = validate(module); !v) return R::err(v.error());
  if (!std::binary_search(module.merge_points.begin(), module.merge_points.end(), path.header))
    return R::err({Code::InvalidArgument, "trace starts outside a marked CCAMR merge point"});
  std::vector<cesk_theta::StepObservation> steps;
  steps.reserve(path.steps.size());
  for (const auto& step : path.steps) {
    if (step.pc >= module.tape.size() || step.instruction != module.tape[step.pc])
      return R::err({Code::InvalidArgument, "recorded instruction differs from source module"});
    steps.push_back({step.pc, step.successor, step.instruction, step.guard, nullptr, false});
  }
  auto result = trace_ir::build_trace(id, path.header, steps);
  if (!result) return result;
  const auto clip = [](size_t v) { return static_cast<uint32_t>(
    std::min(v, static_cast<size_t>(std::numeric_limits<uint32_t>::max()))); };
  for (auto& i : result.value().code) {
    const auto& source = module.source[i.pc];
    i.line = clip(source.line);
    i.column = clip(source.column);
    i.offset = clip(source.offset);
  }
  return result;
}

Result<cesk_theta::ExecutionResult> resume(const ccamr_frontend::Module& m,
                                         const cesk_theta::ExecutionResult& past,
                                         cesk_theta::ExecutionOptions options) {
  using R = Result<cesk_theta::ExecutionResult>;
  if (auto v = validate(m); !v) return R::err(v.error());
  options.trace_header = [merges = m.merge_points, prior = std::move(options.trace_header)](size_t pc) {
    return std::binary_search(merges.begin(), merges.end(), pc) && (!prior || prior(pc));
  };
  return cesk_theta::resume(past, options);
}

} // namespace limestone::traceml::ltrace
