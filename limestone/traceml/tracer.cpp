#include "tracer.hpp"

#include <limits>

namespace limestone::traceml::trace_ir {
namespace {

using cesk_theta::Opcode;
using cesk_theta::StepObservation;
using Code = Error::Code;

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

bool supported(Opcode opcode) {
  return arithmetic(opcode).has_value() || opcode == Opcode::Constant || opcode == Opcode::Load ||
         opcode == Opcode::Store || opcode == Opcode::Test || opcode == Opcode::Print ||
         opcode == Opcode::Drop || opcode == Opcode::Branch || opcode == Opcode::Jump;
}

bool raw(const StepObservation& step) {
  return !step.state || supports_state(*step.state);
}

bool loop_edge(const StepObservation& step) {
  return (step.instruction.opcode == Opcode::Branch || step.instruction.opcode == Opcode::Jump) &&
         step.successor <= step.pc;
}

[[noreturn]] void invalid(size_t pc, std::string_view reason, Code code = Code::InvalidArgument) {
  throw Error{code, "recorded CESK pc " + std::to_string(pc) + ": " + std::string(reason)};
}

void validate_edge(const StepObservation& step, size_t expected_pc) {
  const auto [opcode, operand, alternative] = step.instruction;
  if (step.pc != expected_pc || step.pc >= std::numeric_limits<int64_t>::max() ||
      step.successor > std::numeric_limits<int64_t>::max() ||
      (step.state && step.state->pc != step.successor))
    invalid(step.pc, "noncontiguous transition");
  if (!supported(opcode) || !raw(step))
    invalid(step.pc, "operation or state outside structured recording subset", Code::Unsupported);
  if (opcode == Opcode::Branch) {
    if (!step.guard || step.guard->kind != cesk_theta::GuardKind::Branch || step.guard->expected > 1 ||
        operand < 0 || alternative < 0)
      invalid(step.pc, "invalid branch observation");
    const auto target = step.guard->expected ? operand : alternative;
    if (static_cast<uint64_t>(target) != step.successor) invalid(step.pc, "incorrect branch successor");
    return;
  }
  if (step.guard || alternative != 0) invalid(step.pc, "unexpected guard or alternative");
  if (opcode == Opcode::Jump) {
    if (operand < 0 || static_cast<uint64_t>(operand) != step.successor)
      invalid(step.pc, "incorrect jump successor");
    return;
  }
  if (step.successor != step.pc + 1) invalid(step.pc, "incorrect fallthrough successor");
  if (opcode == Opcode::Load || opcode == Opcode::Store) {
    if (operand < 0) invalid(step.pc, "invalid lexical index");
  } else if (opcode != Opcode::Constant && operand != 0) {
    invalid(step.pc, "unexpected operand");
  }
}

void lower_step(Trace& trace, const StepObservation& step) {
  const auto opcode = step.instruction.opcode;
  const auto operand = step.instruction.operand;
  const auto emit = [&](Op op, std::vector<uint32_t> inputs = {}, int64_t imm = 0, uint32_t aux = 0) {
    uint32_t dst = 0;
    if (has_result(op)) {
      if (trace.next_vreg == std::numeric_limits<uint32_t>::max())
        invalid(step.pc, "too many vregs", Code::ResourceLimit);
      dst = trace.next_vreg++;
    }
    trace.code.push_back({op, dst, std::move(inputs), imm, 0.0, aux, step.pc});
    return dst;
  };

  if (const auto op = arithmetic(opcode)) {
    const auto count = opcode == Opcode::Neg || opcode == Opcode::CheckedNeg ? 1 : 2;
    std::vector<uint32_t> inputs{emit(Op::LoadOperand, {}, count - 1)};
    if (count == 2) inputs.push_back(emit(Op::LoadOperand));
    const auto result = emit(*op, std::move(inputs));
    emit(Op::ReplaceOperands, {result}, count);
  } else {
    switch (opcode) {
      case Opcode::Constant: emit(Op::PushOperand, {emit(Op::ConstInt, {}, operand)}); break;
      case Opcode::Load: emit(Op::PushOperand, {emit(Op::LoadLocal, {}, operand)}); break;
      case Opcode::Store:
        emit(Op::StoreLocal, {emit(Op::LoadOperand)}, operand);
        emit(Op::DropOperands, {}, 1);
        break;
      case Opcode::Test: case Opcode::Print:
        emit(opcode == Opcode::Test ? Op::SetFlag : Op::SetOutput, {emit(Op::LoadOperand)});
        emit(Op::DropOperands, {}, 1);
        break;
      case Opcode::Drop: emit(Op::DropOperands, {}, 1); break;
      case Opcode::Branch: {
        if (trace.guards.size() == std::numeric_limits<uint32_t>::max())
          invalid(step.pc, "too many guards", Code::ResourceLimit);
        const auto flag = emit(Op::LoadFlag);
        const auto id = static_cast<uint32_t>(trace.guards.size() + 1);
        trace.guards.push_back({id, trace.code.size(), step.pc, trace.header, {}});
        emit(Op::Guard, {flag}, static_cast<int64_t>(step.guard->expected), id);
        break;
      }
      case Opcode::Jump: break;
      default: invalid(step.pc, "unsupported opcode reached lowering", Code::Internal);
    }
  }
  emit(Op::Advance, {}, static_cast<int64_t>(step.successor));
}

} // namespace

Result<Trace> build_trace(uint32_t id, size_t header, std::span<const StepObservation> steps) {
  try {
    if (steps.empty() || steps.back().successor != header || !loop_edge(steps.back()))
      invalid(header, "path must close on a backward control edge");
    Trace trace;
    trace.id = id;
    trace.header = header;
    trace.recorded_steps = steps.size();
    size_t pc = header;
    for (size_t i = 0; i < steps.size(); ++i) {
      const auto& step = steps[i];
      validate_edge(step, pc);
      if (step.successor == header && i + 1 != steps.size())
        invalid(step.pc, "path closes before its final transition");
      lower_step(trace, step);
      pc = step.successor;
    }
    Inst finish;
    finish.op = Op::Finish;
    finish.pc = header;
    trace.code.push_back(std::move(finish));
    if (const auto checked = verify(trace); !checked) return Result<Trace>::err(checked.error());
    return Result<Trace>::ok(std::move(trace));
  } catch (const Error& error) {
    return Result<Trace>::err(error);
  } catch (const std::bad_alloc&) {
    return Result<Trace>::err({Code::ResourceLimit, "structured recording allocation failed"});
  }
}

TraceRecorder::TraceRecorder(RecorderOptions options) : options_(options) {}

void TraceRecorder::observe(const StepObservation& step) {
  if (!options_.hot_threshold || !options_.max_trace_length || !options_.max_headers ||
      traces_.size() >= options_.max_traces || traces_.size() >= std::numeric_limits<uint32_t>::max())
    return;
  if (recording_) {
    auto& active = *recording_;
    const bool compatible = supported(step.instruction.opcode) && raw(step) &&
                            active.visited.insert(step.pc).second;
    if (compatible) {
      // The observer's state borrow ends when observe returns. No red values
      // from it are needed to specialize this portable subset.
      auto transition = step;
      transition.state = nullptr;
      active.steps.push_back(transition);
      if (step.successor == active.header) {
        auto built = build_trace(static_cast<uint32_t>(traces_.size() + 1), active.header, active.steps);
        if (built) {
          optimize(built.value());
          traces_.push_back(std::move(built.value()));
          published_.insert(active.header);
          candidates_.erase(active.header);
          recording_.reset();
          return;
        }
      } else if (active.steps.size() < options_.max_trace_length &&
                 !active.visited.contains(step.successor)) {
        return;
      }
    }
    // Retry in case a later execution follows a supported (or shorter) path.
    // The capped retry delay remains bounded even at very hot unsupported sites.
    auto& candidate = candidates_.at(active.header);
    const auto max = std::numeric_limits<size_t>::max();
    const auto cap = std::max(options_.hot_threshold, size_t{1024});
    candidate.threshold = std::min(cap, candidate.threshold > max / 2 ? max : candidate.threshold * 2);
    candidate.hits = 0;
    ++abandoned_;
    recording_.reset();
  }
  if (!loop_edge(step) || !raw(step) || published_.contains(step.successor)) return;
  auto candidate = candidates_.find(step.successor);
  if (candidate == candidates_.end()) {
    if (candidates_.size() == options_.max_headers) {
      const auto oldest = std::min_element(candidates_.begin(), candidates_.end(),
        [](const auto& a, const auto& b) { return a.second.last_seen < b.second.last_seen; });
      candidates_.erase(oldest);
    }
    candidate = candidates_.emplace(step.successor, Candidate{0, options_.hot_threshold, 0}).first;
  }
  candidate->second.last_seen = ++arrivals_;
  if (++candidate->second.hits >= candidate->second.threshold)
    recording_.emplace(Recording{step.successor, {}, {}});
}

} // namespace limestone::traceml::trace_ir
