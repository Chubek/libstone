#include "lower.hpp"

#include <bit>
#include <charconv>
#include <map>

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

  void binding(NodeId id, const Scope& scope) {
    const auto& node = module_.nodes[id];
    // The binder holds an already evaluated value, so it is strict. A
    // recursive binder is in scope inside its own value.
    auto inner = scope;
    inner.push_back(tl::Evaluation::Strict);
    if (node.op == tl::Op::LetRec) {
      // Reserve the cell first so that the value's closure captures it, then
      // store the value into that same cell.
      emit(id, Opcode::Constant, 0);
      emit(id, Opcode::Bind);
      expression(node.operands[0], inner);
      emit(id, Opcode::Store, 0);
    } else {
      expression(node.operands[0], scope);
      emit(id, Opcode::Bind);
    }
    expression(node.operands[1], inner);
    emit(id, Opcode::Unbind);
  }

  void variant(NodeId id, const Scope& scope) {
    const auto& node = module_.nodes[id];
    if (node.operands.empty()) emit(id, Opcode::Constant, 0);
    else expression(node.operands[0], scope);
    emit(id, Opcode::MakeVariant, static_cast<Cell>(node.index));
  }

  void record(NodeId id, const Scope& scope) {
    const auto& node = module_.nodes[id];
    const auto& labels = module_.types[node.type].labels;
    for (const auto operand : node.operands) expression(operand, scope);
    if (node.labels != labels) {
      // Evaluate all fields in source order before binding temporary slots.
      // Pop in reverse so that lexical slot zero is the first source field.
      for (size_t i = 0; i < labels.size(); ++i) emit(id, Opcode::Bind);
      for (const auto& label : labels) {
        const auto field = std::find(node.labels.begin(), node.labels.end(), label);
        emit(id, Opcode::Load, static_cast<Cell>(field - node.labels.begin()));
      }
      for (size_t i = 0; i < labels.size(); ++i) emit(id, Opcode::Unbind);
    }
    emit(id, Opcode::MakeRecord, static_cast<Cell>(labels.size()));
  }

  // Exhaustive match over a union. The scrutinee handle stays on the operand
  // stack across arms; each arm duplicates it, reads the tag, and only the
  // selected arm consumes it to reach the payload.
  void match(NodeId id, const Scope& scope) {
    const auto& node = module_.nodes[id];
    const auto& tags = module_.types[module_.nodes[node.operands[0]].type].labels;
    expression(node.operands[0], scope);
    std::vector<size_t> joins;
    for (size_t arm = 0; arm < node.labels.size(); ++arm) {
      emit(id, Opcode::Dup);
      emit(id, Opcode::VariantTag);
      const auto tag = std::find(tags.begin(), tags.end(), node.labels[arm]);
      emit(id, Opcode::Constant, static_cast<Cell>(tag - tags.begin()));
      emit(id, Opcode::Eq);
      emit(id, Opcode::Test);
      const size_t branch = emit(id, Opcode::Branch);
      tape[branch].operand = pc(); // Selected arm starts here.
      // Selected arm: consume the handle into its payload, then bind it.
      emit(id, Opcode::VariantValue);
      emit(id, Opcode::Bind);
      auto inner = scope;
      inner.push_back(tl::Evaluation::Strict);
      expression(node.operands[arm + 1], inner);
      emit(id, Opcode::Unbind);
      joins.push_back(emit(id, Opcode::Jump));
      tape[branch].alternative = pc();
    }
    // Unreachable for a verified exhaustive match; keep a defined trap.
    emit(id, Opcode::Drop);
    emit(id, Opcode::Constant, 0);
    emit(id, Opcode::Throw);
    const auto end = pc();
    for (const auto join : joins) tape[join].operand = end;
  }

  void expression(NodeId id, const Scope& scope) {
    const auto& node = module_.nodes[id];
    const auto& operands = node.operands;
    switch (node.op) {
      case tl::Op::Integer:
        emit(id, Opcode::Constant, node.integer);
        return;
      case tl::Op::Bool:
        emit(id, Opcode::Constant, node.boolean ? 1 : 0);
        return;
      case tl::Op::Unit:
        emit(id, Opcode::Constant, 0);
        return;
      case tl::Op::Float:
        emit(id, Opcode::Constant, std::bit_cast<Cell>(node.real));
        emit(id, Opcode::BoxFloat);
        return;
      case tl::Op::Variable:
        if (node.lexical_index >= scope.size())
          throw Error{Error::Code::Internal, "lowering lost a lexical binding"};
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
      case tl::Op::Let:
      case tl::Op::LetRec:
        binding(id, scope);
        return;
      case tl::Op::Set:
        expression(operands[0], scope);
        emit(id, Opcode::Dup);
        emit(id, Opcode::Store, static_cast<Cell>(node.lexical_index));
        return;
      case tl::Op::Tuple:
        for (const auto operand : operands) expression(operand, scope);
        emit(id, Opcode::MakeTuple, static_cast<Cell>(operands.size()));
        return;
      case tl::Op::Record:
        record(id, scope);
        return;
      case tl::Op::Variant:
        variant(id, scope);
        return;
      case tl::Op::Match:
        match(id, scope);
        return;
      case tl::Op::TupleGet:
        expression(operands[0], scope);
        emit(id, Opcode::TupleGet, static_cast<Cell>(node.index));
        return;
      case tl::Op::RecordGet:
        expression(operands[0], scope);
        emit(id, Opcode::RecordGet, static_cast<Cell>(node.index));
        return;
      case tl::Op::Not:
        expression(operands[0], scope);
        emit(id, Opcode::Constant, 0);
        emit(id, Opcode::Eq);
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
      case tl::Op::Mod: emit(id, Opcode::Mod); return;
      case tl::Op::BitAnd: emit(id, Opcode::BitAnd); return;
      case tl::Op::BitOr: emit(id, Opcode::BitOr); return;
      case tl::Op::BitXor: emit(id, Opcode::BitXor); return;
      case tl::Op::Shl: emit(id, Opcode::Shl); return;
      case tl::Op::Shr: emit(id, Opcode::Shr); return;
      case tl::Op::Equal: emit(id, Opcode::Eq); return;
      case tl::Op::Less: emit(id, Opcode::Lt); return;
      case tl::Op::LessEqual: emit(id, Opcode::Le); return;
      case tl::Op::Greater: emit(id, Opcode::Gt); return;
      case tl::Op::GreaterEqual: emit(id, Opcode::Ge); return;
      case tl::Op::AddFloat: emit(id, Opcode::FAdd); return;
      case tl::Op::SubFloat: emit(id, Opcode::FSub); return;
      case tl::Op::MulFloat: emit(id, Opcode::FMul); return;
      case tl::Op::DivFloat: emit(id, Opcode::FDiv); return;
      case tl::Op::NegFloat: emit(id, Opcode::FNeg); return;
      case tl::Op::EqFloat: emit(id, Opcode::FEq); return;
      case tl::Op::LtFloat: emit(id, Opcode::FLt); return;
      case tl::Op::LeFloat: emit(id, Opcode::FLe); return;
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
  if (module.forms.empty())
    return Result<LoweredTape>::err({Error::Code::InvalidArgument,
                                     "TraceLambda module has no entry form"});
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
        (state.stack.size() != 1 || !state.continuations.empty()))
      return Result::err({Error::Code::Internal, "TraceLambda tape violated its exit invariant"});
    return result;
  } catch (const std::bad_alloc&) {
    return Result::err({Error::Code::ResourceLimit, "TraceML execution allocation failed"});
  }
}

namespace {
// Structural translation from the TraceLambda type table to the shared value
// model. Records and unions keep their nominal name and labels.
Result<lang::TypeRef> lang_type(const tracelambda::Module& module, tracelambda::TypeId id,
                                std::unordered_map<tracelambda::TypeId, lang::TypeRef>& memo,
                                size_t depth = 0) {
  if (depth > 64)
    return Result<lang::TypeRef>::err({Error::Code::ResourceLimit, "type nesting limit"});
  if (const auto found = memo.find(id); found != memo.end())
    return Result<lang::TypeRef>::ok(found->second);
  if (id >= module.types.size())
    return Result<lang::TypeRef>::err({Error::Code::Internal, "unknown result type"});
  const auto& node = module.types[id];
  lang::TypeRef result;
  switch (node.kind) {
    case tracelambda::TypeKind::Integer: result = lang::int_type(); break;
    case tracelambda::TypeKind::Bool: result = lang::bool_type(); break;
    case tracelambda::TypeKind::Float: result = lang::float_type(); break;
    case tracelambda::TypeKind::Unit: result = lang::void_type(); break;
    case tracelambda::TypeKind::Function: result = lang::function_type(); break;
    case tracelambda::TypeKind::Tuple:
    case tracelambda::TypeKind::Record:
    case tracelambda::TypeKind::Union: {
      std::vector<lang::TypeRef> fields;
      fields.reserve(node.fields.size());
      for (const auto field : node.fields) {
        auto translated = lang_type(module, field, memo, depth + 1);
        if (!translated) return translated;
        fields.push_back(translated.value());
      }
      Result<lang::TypeRef> made = node.kind == tracelambda::TypeKind::Tuple
        ? lang::tuple_type(std::move(fields))
        : node.kind == tracelambda::TypeKind::Record
          ? lang::record_type(node.name, node.labels, std::move(fields))
          : lang::union_type(node.name, node.labels, std::move(fields));
      if (!made) return made;
      result = made.value();
      break;
    }
  }
  memo.emplace(id, result);
  return Result<lang::TypeRef>::ok(result);
}

using ValueKind = cesk_theta::MachineState::ValueKind;
using HeapKind = cesk_theta::MachineState::HeapObject::Kind;
using ValueMemo = std::map<std::pair<tracelambda::TypeId, Cell>, lang::ValueRef>;

ValueKind value_kind(const cesk_theta::MachineState::Tags& tags, size_t index) {
  const auto tag = tags.find(index);
  return tag == tags.end() ? ValueKind::Integer : tag->second;
}

Result<lang::ValueRef> convert(const cesk_theta::MachineState& state, tracelambda::TypeId type,
                                const tracelambda::Module& module, Cell cell,
                                ValueKind kind, ValueMemo& memo, size_t depth) {
  using lang::ValueRef;
  using TypeKind = tracelambda::TypeKind;
  if (depth > 64) return Result<ValueRef>::err({Error::Code::ResourceLimit, "aggregate nesting limit"});
  const auto& node = module.types[type];
  if (type == tl::integer_type || type == tl::bool_type || type == tl::unit_type) {
    if (kind != ValueKind::Integer || (type == tl::bool_type && cell != 0 && cell != 1) ||
        (type == tl::unit_type && cell != 0))
      return Result<ValueRef>::err({Error::Code::Conflict, "invalid scalar result"});
    if (type == tl::integer_type) return Result<ValueRef>::ok(lang::make_int(cell));
    if (type == tl::bool_type) return Result<ValueRef>::ok(lang::make_bool(cell != 0));
    return Result<ValueRef>::ok(lang::make_void());
  }
  if (node.kind == TypeKind::Function) {
    if (kind != ValueKind::Closure || cell < 0 ||
        static_cast<uint64_t>(cell) >= state.closures.size())
      return Result<ValueRef>::err({Error::Code::Conflict, "expected a closure reference"});
    return Result<ValueRef>::ok(lang::make_function({}, static_cast<uint64_t>(cell)));
  }
  if (kind != ValueKind::Heap || cell < 0 || static_cast<uint64_t>(cell) >= state.heap.size())
    return Result<ValueRef>::err({Error::Code::Conflict, "expected a heap reference"});
  const auto& object = state.heap[static_cast<size_t>(cell)];
  if (!object.field_tags.empty() && object.field_tags.rbegin()->first >= object.fields.size())
    return Result<ValueRef>::err({Error::Code::Conflict, "heap field tag is out of range"});
  if (type == tl::float_type) {
    if (object.kind != HeapKind::Float || object.fields.size() != 1 || !object.field_tags.empty())
      return Result<ValueRef>::err({Error::Code::Conflict, "expected a boxed float"});
    return Result<ValueRef>::ok(lang::make_float(std::bit_cast<double>(object.fields[0])));
  }

  const auto key = std::pair{type, cell};
  if (const auto found = memo.find(key); found != memo.end()) return Result<ValueRef>::ok(found->second);
  const auto field = [&](size_t index, tracelambda::TypeId field_type) {
    return convert(state, field_type, module, object.fields[index],
                   value_kind(object.field_tags, index), memo, depth + 1);
  };
  if (node.kind == TypeKind::Union) {
    if (object.kind != HeapKind::Variant || object.fields.size() != 1 || object.tag < 0 ||
        static_cast<uint64_t>(object.tag) >= node.fields.size())
      return Result<ValueRef>::err({Error::Code::Conflict, "invalid variant tag or payload"});
    auto payload = field(0, node.fields[static_cast<size_t>(object.tag)]);
    if (!payload) return payload;
    std::unordered_map<tracelambda::TypeId, lang::TypeRef> types;
    auto union_type = lang_type(module, type, types);
    if (!union_type) return Result<ValueRef>::err(union_type.error());
    auto result = lang::make_union(union_type.value(), static_cast<uint32_t>(object.tag),
                                   payload.value());
    if (result) memo.emplace(key, result.value());
    return result;
  }
  const bool tuple = node.kind == TypeKind::Tuple;
  if (object.kind != (tuple ? HeapKind::Tuple : HeapKind::Record) ||
      object.fields.size() != node.fields.size())
    return Result<ValueRef>::err({Error::Code::Conflict, "aggregate kind or arity mismatch"});
  std::vector<ValueRef> items;
  items.reserve(node.fields.size());
  for (size_t i = 0; i < node.fields.size(); ++i) {
    auto item = field(i, node.fields[i]);
    if (!item) return item;
    items.push_back(item.value());
  }
  auto result = tuple ? lang::make_tuple(std::move(items))
                      : lang::make_record(node.name, node.labels, std::move(items));
  if (result) memo.emplace(key, result.value());
  return result;
}
} // namespace

Result<lang::ValueRef> result_value(const tracelambda::Module& module,
                                    const cesk_theta::ExecutionResult& execution) {
  using Result = limestone::Result<lang::ValueRef>;
  if (const auto valid = tracelambda::verify(module); !valid) return Result::err(valid.error());
  try {
    const auto& state = execution.state;
    if (execution.suspended || state.exception || !state.continuations.empty())
      return Result::err({Error::Code::Conflict, "execution did not finish"});
    if (state.stack.size() != 1 || (!state.stack_tags.empty() && state.stack_tags.rbegin()->first != 0))
      return Result::err({Error::Code::Conflict, "execution left no single result"});
    ValueMemo memo;
    return convert(state, module.nodes[module.forms.back()].type, module, state.stack.front(),
                   value_kind(state.stack_tags, 0), memo, 0);
  } catch (const std::bad_alloc&) {
    return Result::err({Error::Code::ResourceLimit, "TraceML result allocation failed"});
  }
}

Result<lang::ValueRef> execute_typed(const tracelambda::Module& module, const LoweredTape& program,
                                     const cesk_theta::ExecutionOptions& options) {
  auto run = execute(program, options);
  if (!run) return Result<lang::ValueRef>::err(run.error());
  return result_value(module, run.value());
}

} // namespace limestone::traceml::lang
