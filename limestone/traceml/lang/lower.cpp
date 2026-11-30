#include "lower.hpp"

#include <charconv>

namespace limestone::traceml::lang {
namespace {
namespace tl = tracelambda;
using cesk_theta::Cell;
using cesk_theta::Opcode;
using tl::NodeId;

class Emitter {
  const tl::Module& module_;
  // Every function receives one argument thunk. Strict functions force it
  // at entry and overwrite their own fresh binding; lazy lookups re-enter
  // the thunk. Thunks capture the caller environment and take no arguments.
  using Scope = std::vector<tl::Evaluation>;
  enum class BlockKind { Thunk, Function };
  struct PendingBlock {
    size_t reference;
    NodeId origin;
    NodeId body;
    BlockKind kind;
    Scope scope;
  };
  std::vector<PendingBlock> blocks_;

  Cell pc() const { return static_cast<Cell>(tape.size()); }

  size_t emit(NodeId origin, Opcode op, Cell operand = 0) {
    const size_t index = tape.size();
    tape.push_back({op, operand});
    map.push_back({origin, module_.nodes[origin].location});
    return index;
  }

  void closure(NodeId origin, NodeId body, BlockKind kind, const Scope& scope) {
    const size_t reference = emit(origin, Opcode::Lambda);
    blocks_.push_back({reference, origin, body, kind, scope});
  }

  void conditional(NodeId id, const Scope& scope) {
    const auto& operands = module_.nodes[id].operands;
    expression(operands[0], scope);
    emit(id, Opcode::Test);
    const size_t branch = emit(id, Opcode::Branch);

    tape[branch].operand = pc();
    expression(operands[1], scope);
    const size_t join = emit(id, Opcode::Jump);

    tape[branch].alternative = pc();
    expression(operands[2], scope);
    tape[join].operand = pc();
  }

  void expression(NodeId id, const Scope& scope) {
    const auto& node = module_.nodes[id];
    const auto& operands = node.operands;
    switch (node.op) {
      case tl::Op::Integer:
        emit(id, Opcode::Constant, node.integer);
        return;
      case tl::Op::Variable:
        emit(id, Opcode::Load, static_cast<Cell>(node.lexical_index));
        if (scope[scope.size() - 1 - node.lexical_index] == tl::Evaluation::ByName)
          emit(id, Opcode::Apply0);
        return;
      case tl::Op::Lambda:
        closure(id, operands[0], BlockKind::Function, scope);
        return;
      case tl::Op::Apply:
        expression(operands[0], scope);
        closure(operands[1], operands[1], BlockKind::Thunk, scope);
        emit(id, Opcode::Swap);
        emit(id, Opcode::Apply1);
        return;
      case tl::Op::If:
        conditional(id, scope);
        return;
      case tl::Op::Sequence:
        sequence(operands, scope);
        return;
      default:
        break;
    }
    for (const auto operand : operands) expression(operand, scope);
    switch (node.op) {
      case tl::Op::AddChecked: emit(id, Opcode::CheckedAdd); return;
      case tl::Op::SubChecked: emit(id, Opcode::CheckedSub); return;
      case tl::Op::MulChecked: emit(id, Opcode::CheckedMul); return;
      case tl::Op::NegChecked: emit(id, Opcode::CheckedNeg); return;
      case tl::Op::Equal: emit(id, Opcode::Eq); return;
      case tl::Op::Less: emit(id, Opcode::Lt); return;
      default: throw Error{Error::Code::Internal, "unhandled verified TraceLambda operation"};
    }
  }

  void sequence(std::span<const NodeId> forms, const Scope& scope) {
    for (size_t i = 0; i < forms.size(); ++i) {
      expression(forms[i], scope);
      if (i + 1 != forms.size()) emit(forms[i], Opcode::Drop);
    }
  }

public:
  cesk_theta::Program tape;
  std::vector<TapeOrigin> map;

  explicit Emitter(const tl::Module& module) : module_(module) {}

  void run() {
    const NodeId final_form = module_.forms.back();
    sequence(module_.forms, {});
    emit(final_form, Opcode::Stop);
    for (size_t i = 0; i < blocks_.size(); ++i) {
      auto block = std::move(blocks_[i]);
      tape[block.reference].operand = pc();
      if (block.kind == BlockKind::Function) {
        const auto strategy = module_.nodes[block.origin].evaluation;
        block.scope.push_back(strategy);
        if (strategy == tl::Evaluation::Strict) {
          emit(block.origin, Opcode::Load, 0);
          emit(block.origin, Opcode::Apply0);
          emit(block.origin, Opcode::Store, 0);
        }
      }
      expression(block.body, block.scope);
      emit(block.origin, Opcode::Return);
    }
  }
};

std::string location_prefix(tl::SourceLocation location) {
  return "TraceML " + std::to_string(location.line) + ":" +
         std::to_string(location.column) + ": ";
}

Error with_location(Error error, std::span<const TapeOrigin> origins) {
  constexpr std::string_view prefix = "CESK-Theta pc ";
  if (!error.message.starts_with(prefix)) return error;
  const auto* end = error.message.data() + error.message.size();
  size_t pc = 0;
  const auto [after, status] = std::from_chars(error.message.data() + prefix.size(), end, pc);
  if (status == std::errc{} && after != end && *after == ':' && pc < origins.size())
    error.message.insert(0, location_prefix(origins[pc].location));
  return error;
}
} // namespace

Result<LoweredTape> lower_to_cesk(const tracelambda::Module& module) {
  if (const auto valid = tracelambda::verify(module); !valid)
    return Result<LoweredTape>::err(valid.error());
  const auto& final = module.nodes[module.forms.back()];
  if (final.type != tracelambda::integer_type)
    return Result<LoweredTape>::err({Error::Code::Unsupported,
      location_prefix(final.location) + "CESK entry point requires an integer result"});
  try {
    Emitter emitter(module);
    emitter.run();
    if (const auto valid = cesk_theta::verify_extended(emitter.tape, 0); !valid)
      return Result<LoweredTape>::err(with_location(valid.error(), emitter.map));
    return Result<LoweredTape>::ok(LoweredTape(std::move(emitter.tape), std::move(emitter.map)));
  } catch (const Error& error) {
    return Result<LoweredTape>::err(error);
  } catch (const std::bad_alloc&) {
    return Result<LoweredTape>::err({Error::Code::ResourceLimit, "TraceLambda lowering allocation failed"});
  }
}

Result<cesk_theta::ExecutionResult> execute(const LoweredTape& program,
                                           const cesk_theta::ExecutionOptions& options) {
  using Result = limestone::Result<cesk_theta::ExecutionResult>;
  try {
    auto typed = options;
    typed.typed_closures = true;
    auto result = cesk_theta::execute(program.tape(), {}, typed);
    if (!result) return Result::err(with_location(result.error(), program.source_map()));
    const auto& state = result.value().state;
    if (!result.value().suspended &&
        (state.stack.size() != 1 || !state.stack_tags.empty() || !state.continuations.empty()))
      return Result::err({Error::Code::Internal, "TraceLambda tape violated its integer exit invariant"});
    return result;
  } catch (const std::bad_alloc&) {
    return Result::err({Error::Code::ResourceLimit, "TraceML execution allocation failed"});
  }
}

} // namespace limestone::traceml::lang
