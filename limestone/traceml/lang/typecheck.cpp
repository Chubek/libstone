#include "tracelambda.hpp"

#include "../primitives.hpp"
#include "../traceml.hpp"

#include <map>

namespace limestone::traceml::detail {
Result<Program> parse_document(std::string_view);
}

namespace limestone::traceml::lang::tracelambda {
namespace {

constexpr size_t nesting_limit = 256;
constexpr size_t node_limit = 100000;

[[noreturn]] void fail(SourceLocation location, std::string message,
                       Error::Code code = Error::Code::InvalidArgument) {
  throw Error{code, "TraceML " + std::to_string(location.line) + ":" +
                    std::to_string(location.column) + ": " + std::move(message)};
}

Op primitive_op(traceml_opcode_v1 op) {
  switch (op) {
    case TRACEML_ADD: return Op::AddChecked;
    case TRACEML_SUB: return Op::SubChecked;
    case TRACEML_MUL: return Op::MulChecked;
    case TRACEML_NEG: return Op::NegChecked;
    case TRACEML_EQ: return Op::Equal;
    case TRACEML_LT: return Op::Less;
    default: throw Error{Error::Code::Internal, "unknown TraceML primitive"};
  }
}

bool named(const Expr& expr, std::string_view name) {
  return expr.kind == Expr::Kind::Symbol && expr.atom == name;
}

// During inference Node::type temporarily indexes the unification arena.
// Publishing the module replaces these indices with canonical TypeIds.
class Elaborator {
  struct InferredType {
    size_t parent;
    std::optional<FunctionType> function;
    std::optional<TypeId> resolved;
  };

  Module module_;
  std::vector<InferredType> types_{{0, {}, integer_type}};
  std::vector<std::pair<std::string_view, size_t>> scope_;
  std::map<std::pair<TypeId, TypeId>, TypeId> signatures_;

  size_t fresh(std::optional<FunctionType> signature = {}) {
    const size_t index = types_.size();
    types_.push_back({index, signature, {}});
    return index;
  }

  size_t root(size_t index) {
    size_t current = index;
    while (types_[current].parent != current) current = types_[current].parent;
    while (index != current) {
      const size_t parent = types_[index].parent;
      types_[index].parent = current;
      index = parent;
    }
    return current;
  }

  static void type_depth(SourceLocation location, size_t depth) {
    if (depth > nesting_limit)
      fail(location, "type nesting limit reached", Error::Code::ResourceLimit);
  }

  bool occurs(size_t variable, size_t index, SourceLocation location) {
    std::unordered_set<size_t> visited;
    const auto visit = [&](auto&& self, size_t current, size_t depth) -> bool {
      current = root(current);
      if (current == variable) return true;
      if (!types_[current].function || !visited.insert(current).second) return false;
      type_depth(location, depth);
      const auto [parameter, result] = *types_[current].function;
      return self(self, parameter, depth + 1) || self(self, result, depth + 1);
    };
    return visit(visit, index, 0);
  }

  void unify(size_t a, size_t b, SourceLocation location, size_t depth = 0) {
    a = root(a);
    b = root(b);
    if (a == b) return;
    type_depth(location, depth);
    const auto left = types_[a].function, right = types_[b].function;
    if (a != 0 && !left) {
      if (occurs(a, b, location))
        fail(location, "recursive types are unsupported", Error::Code::Unsupported);
      types_[a].parent = b;
    } else if (b != 0 && !right) {
      unify(b, a, location, depth);
    } else if (left && right) {
      unify(left->parameter, right->parameter, location, depth + 1);
      unify(left->result, right->result, location, depth + 1);
      types_[root(a)].parent = root(b);
    } else {
      fail(location, "expected matching integer or function types");
    }
  }

  TypeId resolve(size_t index, SourceLocation location, size_t depth = 0) {
    index = root(index);
    const auto signature = types_[index].function;
    if (!signature) return integer_type;
    if (types_[index].resolved) return *types_[index].resolved;
    type_depth(location, depth);
    const auto parameter = resolve(signature->parameter, location, depth + 1);
    const auto result = resolve(signature->result, location, depth + 1);
    const auto [entry, inserted] =
      signatures_.try_emplace({parameter, result}, module_.function_types.size() + 1);
    if (inserted) module_.function_types.push_back({parameter, result});
    return *(types_[index].resolved = entry->second);
  }

  NodeId add(Node node) {
    if (module_.nodes.size() == node_limit)
      fail(node.location, "TraceLambda node limit reached", Error::Code::ResourceLimit);
    const NodeId id = module_.nodes.size();
    module_.nodes.push_back(std::move(node));
    return id;
  }

  auto lookup(std::string_view name) const {
    return std::find_if(scope_.rbegin(), scope_.rend(), [&](const auto& binding) {
      return binding.first == name;
    });
  }

  NodeId elaborate(const Expr& expr, size_t depth) {
    const SourceLocation location{expr.offset, expr.line, expr.column};
    if (depth > nesting_limit)
      fail(location, "TraceLambda nesting limit reached", Error::Code::ResourceLimit);
    Node node;
    node.location = location;
    if (expr.kind == Expr::Kind::Integer) {
      node.integer = expr.integer;
      return add(std::move(node));
    }
    if (expr.kind == Expr::Kind::Symbol) {
      const auto binding = lookup(expr.atom);
      if (binding == scope_.rend()) {
        if (detail::primitive(expr.atom))
          fail(location, "first-class primitive is unsupported: " + expr.atom, Error::Code::Unsupported);
        fail(location, "unbound symbol: " + expr.atom);
      }
      node.op = Op::Variable;
      node.type = binding->second;
      node.lexical_index = static_cast<size_t>(binding - scope_.rbegin());
      return add(std::move(node));
    }

    const auto& children = expr.children;
    const auto& head = *children.front();
    const auto child = [&](size_t i) { return elaborate(*children[i], depth + 1); };
    const auto type = [&](NodeId id) { return module_.nodes[id].type; };
    if (named(head, "lambda")) {
      const bool strict = children.size() == 4 && named(*children[1], "strict");
      if ((!strict && children.size() != 3) ||
          children[strict ? 2 : 1]->kind != Expr::Kind::Symbol)
        fail(location, "expected (lambda name body) or (lambda strict name body)", Error::Code::Parse);
      const size_t parameter = fresh();
      scope_.emplace_back(children[strict ? 2 : 1]->atom, parameter);
      const NodeId body = child(strict ? 3 : 2);
      scope_.pop_back();
      node.op = Op::Lambda;
      node.evaluation = strict ? Evaluation::Strict : Evaluation::ByName;
      node.type = fresh(FunctionType{parameter, type(body)});
      node.operands = {body};
    } else if (named(head, "if")) {
      if (children.size() != 4)
        fail(location, "expected (if condition then else)", Error::Code::Parse);
      node.op = Op::If;
      node.operands = {child(1), child(2), child(3)};
      unify(type(node.operands[0]), integer_type, location);
      node.type = type(node.operands[1]);
      unify(node.type, type(node.operands[2]), location);
    } else if (named(head, "begin")) {
      if (children.size() < 2)
        fail(location, "begin requires a result expression", Error::Code::Parse);
      node.op = Op::Sequence;
      for (size_t i = 1; i < children.size(); ++i) node.operands.push_back(child(i));
      node.type = type(node.operands.back());
    } else {
      const auto* primitive = head.kind == Expr::Kind::Symbol && lookup(head.atom) == scope_.rend()
        ? detail::primitive(head.atom) : nullptr;
      if (primitive) {
        if (children.size() - 1 != primitive->arity) fail(location, "wrong primitive arity");
        node.op = primitive_op(primitive->opcode);
        for (size_t i = 1; i < children.size(); ++i) {
          const NodeId operand = child(i);
          unify(type(operand), integer_type, module_.nodes[operand].location);
          node.operands.push_back(operand);
        }
      } else {
        if (children.size() < 2)
          fail(location, "application requires an argument", Error::Code::Parse);
        NodeId callee = child(0);
        for (size_t i = 1; i < children.size(); ++i) {
          const NodeId argument = child(i);
          const size_t result = fresh();
          unify(type(callee), fresh(FunctionType{type(argument), result}), location);
          callee = add({Op::Apply, result, location, {callee, argument}});
        }
        return callee;
      }
    }
    return add(std::move(node));
  }

public:
  Module run(const Program& program) {
    for (const auto& expr : program.forms) module_.forms.push_back(elaborate(*expr, 0));
    for (auto& node : module_.nodes) node.type = resolve(node.type, node.location);
    return std::move(module_);
  }
};
} // namespace

Result<Module> compile(std::string_view source) {
  auto parsed = detail::parse_document(source);
  if (!parsed) return Result<Module>::err(parsed.error());
  try {
    auto module = Elaborator{}.run(parsed.value());
    if (const auto valid = verify(module); !valid) return Result<Module>::err(valid.error());
    return Result<Module>::ok(std::move(module));
  } catch (const Error& error) {
    return Result<Module>::err(error);
  } catch (const std::bad_alloc&) {
    return Result<Module>::err({Error::Code::ResourceLimit, "TraceLambda allocation failed"});
  }
}

} // namespace limestone::traceml::lang::tracelambda
