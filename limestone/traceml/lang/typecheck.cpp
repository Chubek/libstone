#include "tracelambda.hpp"

#include "../traceml.hpp"

#include <charconv>
#include <map>
#include <utility>

namespace limestone::traceml::detail {
Result<Program> parse_document(std::string_view);
bool float_spelling(std::string_view);
}

namespace limestone::traceml::lang::tracelambda {
namespace {

constexpr size_t nesting_limit = 256;
constexpr size_t node_limit = 100000;
constexpr size_t type_limit = 200000;

[[noreturn]] void fail(SourceLocation location, std::string message,
                       Error::Code code = Error::Code::InvalidArgument) {
  throw Error{code, "TraceML " + std::to_string(location.line) + ":" +
                    std::to_string(location.column) + ": " + std::move(message)};
}

bool named(const Expr& expr, std::string_view name) {
  return expr.kind == Expr::Kind::Symbol && expr.atom == name;
}

struct Primitive {
  Op op;
  size_t arity;
  TypeId domain;
  TypeId result;
};

const std::map<std::string_view, Primitive>& primitives() {
  static const std::map<std::string_view, Primitive> table{
    {"add", {Op::AddChecked, 2, integer_type, integer_type}},
    {"sub", {Op::SubChecked, 2, integer_type, integer_type}},
    {"mul", {Op::MulChecked, 2, integer_type, integer_type}},
    {"neg", {Op::NegChecked, 1, integer_type, integer_type}},
    {"mod", {Op::Mod, 2, integer_type, integer_type}},
    {"bit-and", {Op::BitAnd, 2, integer_type, integer_type}},
    {"bit-or", {Op::BitOr, 2, integer_type, integer_type}},
    {"bit-xor", {Op::BitXor, 2, integer_type, integer_type}},
    {"shl", {Op::Shl, 2, integer_type, integer_type}},
    {"shr", {Op::Shr, 2, integer_type, integer_type}},
    {"eq", {Op::Equal, 2, integer_type, bool_type}},
    {"lt", {Op::Less, 2, integer_type, bool_type}},
    {"le", {Op::LessEqual, 2, integer_type, bool_type}},
    {"gt", {Op::Greater, 2, integer_type, bool_type}},
    {"ge", {Op::GreaterEqual, 2, integer_type, bool_type}},
    {"not", {Op::Not, 1, bool_type, bool_type}},
    {"fadd", {Op::AddFloat, 2, float_type, float_type}},
    {"fsub", {Op::SubFloat, 2, float_type, float_type}},
    {"fmul", {Op::MulFloat, 2, float_type, float_type}},
    {"fdiv", {Op::DivFloat, 2, float_type, float_type}},
    {"fneg", {Op::NegFloat, 1, float_type, float_type}},
    {"feq", {Op::EqFloat, 2, float_type, bool_type}},
    {"flt", {Op::LtFloat, 2, float_type, bool_type}},
    {"fle", {Op::LeFloat, 2, float_type, bool_type}},
  };
  return table;
}

class Elaborator {
  // During inference every Node::type and every arena field is an index into
  // `types_`. `resolve` publishes canonical ids into `module_.types`.
  struct Inferred {
    size_t parent;
    std::optional<TypeNode> concrete;
    std::optional<TypeId> resolved;
  };
  struct Pending {
    NodeId node;
    size_t arm = 0;
    size_t binder = 0;
  };
  struct Binding {
    std::string_view name;
    size_t type;
    Evaluation evaluation = Evaluation::Strict;
  };

  Module module_;
  std::vector<Inferred> types_;
  std::vector<Binding> scope_;
  std::map<std::string, TypeId> nominal_;
  std::map<TypeNode, TypeId> interned_;
  std::unordered_map<TypeId, size_t> canonical_;
  std::vector<Pending> pending_;
  std::unordered_map<size_t, std::vector<size_t>> waiting_;
  std::vector<size_t> ready_;
  std::vector<NodeId> conditions_;

  size_t fresh() {
    const size_t index = types_.size();
    types_.push_back({index, {}, {}});
    return index;
  }

  size_t concrete(TypeNode node) {
    const size_t index = types_.size();
    types_.push_back({index, std::move(node), {}});
    return index;
  }

  // Arena mirror of a canonical module type. Memoised so that repeated uses
  // compare by identity and unify cheaply.
  size_t arena_of(TypeId id, SourceLocation location = {}) {
    if (const auto found = canonical_.find(id); found != canonical_.end())
      return found->second;
    if (id >= module_.types.size()) fail(location, "unknown canonical type");
    TypeNode node = module_.types[id];
    switch (node.kind) {
      case TypeKind::Function:
        node.parameter = arena_of(node.parameter, location);
        node.result = arena_of(node.result, location);
        break;
      case TypeKind::Tuple:
      case TypeKind::Record:
      case TypeKind::Union:
        for (auto& field : node.fields) field = arena_of(field, location);
        break;
      default:
        break;
    }
    const size_t index = concrete(std::move(node));
    canonical_.emplace(id, index);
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

  void link(size_t from, size_t to) {
    if (from == to) return;
    types_[from].parent = to;
    auto waiting = waiting_.extract(from);
    if (waiting.empty()) return;
    auto& constraints = waiting.mapped();
    if (types_[to].concrete) {
      ready_.insert(ready_.end(), constraints.begin(), constraints.end());
    } else {
      auto& destination = waiting_[to];
      if (destination.size() < constraints.size()) destination.swap(constraints);
      destination.insert(destination.end(), constraints.begin(), constraints.end());
    }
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
      if (!types_[current].concrete || !visited.insert(current).second) return false;
      type_depth(location, depth);
      const auto& node = *types_[current].concrete;
      if (node.kind == TypeKind::Function)
        return self(self, node.parameter, depth + 1) || self(self, node.result, depth + 1);
      for (const auto field : node.fields)
        if (self(self, field, depth + 1)) return true;
      return false;
    };
    return visit(visit, index, 0);
  }

  static std::string_view kind_name(TypeKind kind) {
    switch (kind) {
      case TypeKind::Integer: return "int";
      case TypeKind::Bool: return "bool";
      case TypeKind::Float: return "float";
      case TypeKind::Unit: return "unit";
      case TypeKind::Tuple: return "tuple";
      case TypeKind::Record: return "record";
      case TypeKind::Union: return "union";
      case TypeKind::Function: return "function";
    }
    return "?";
  }

  void unify(size_t a, size_t b, SourceLocation location, size_t depth = 0) {
    a = root(a);
    b = root(b);
    if (a == b) return;
    type_depth(location, depth);
    const auto& left = types_[a].concrete;
    const auto& right = types_[b].concrete;
    if (!left) {
      if (occurs(a, b, location))
        fail(location, "recursive types are unsupported", Error::Code::Unsupported);
      link(a, b);
      return;
    }
    if (!right) {
      unify(b, a, location, depth);
      return;
    }
    if (left->kind != right->kind)
      fail(location, "type mismatch: " + std::string(kind_name(left->kind)) + " vs " +
                       std::string(kind_name(right->kind)));
    switch (left->kind) {
      case TypeKind::Function:
        unify(left->parameter, right->parameter, location, depth + 1);
        unify(left->result, right->result, location, depth + 1);
        break;
      case TypeKind::Tuple:
        if (left->fields.size() != right->fields.size())
          fail(location, "tuple arity mismatch");
        for (size_t i = 0; i < left->fields.size(); ++i)
          unify(left->fields[i], right->fields[i], location, depth + 1);
        break;
      case TypeKind::Record:
      case TypeKind::Union:
        if (left->name != right->name || left->fields.size() != right->fields.size())
          fail(location, "nominal type mismatch: " + left->name + " vs " + right->name);
        for (size_t i = 0; i < left->fields.size(); ++i)
          unify(left->fields[i], right->fields[i], location, depth + 1);
        break;
      default:
        break;
    }
    link(root(a), root(b));
  }

  TypeId intern(TypeNode node, SourceLocation location) {
    if (const auto found = interned_.find(node); found != interned_.end())
      return found->second;
    if (module_.types.size() >= type_limit)
      fail(location, "type table limit reached", Error::Code::ResourceLimit);
    interned_.emplace(node, module_.types.size());
    module_.types.push_back(std::move(node));
    return module_.types.size() - 1;
  }

  TypeId resolve(size_t index, SourceLocation location, size_t depth = 0) {
    index = root(index);
    if (types_[index].resolved) return *types_[index].resolved;
    type_depth(location, depth);
    if (!types_[index].concrete)
      return *(types_[index].resolved = integer_type);
    auto node = *types_[index].concrete;
    switch (node.kind) {
      case TypeKind::Integer: return *(types_[index].resolved = integer_type);
      case TypeKind::Bool: return *(types_[index].resolved = bool_type);
      case TypeKind::Float: return *(types_[index].resolved = float_type);
      case TypeKind::Unit: return *(types_[index].resolved = unit_type);
      case TypeKind::Function:
        node.parameter = resolve(node.parameter, location, depth + 1);
        node.result = resolve(node.result, location, depth + 1);
        break;
      case TypeKind::Tuple:
      case TypeKind::Record:
      case TypeKind::Union:
        for (auto& field : node.fields) field = resolve(field, location, depth + 1);
        break;
    }
    return *(types_[index].resolved = intern(std::move(node), location));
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
      return binding.name == name;
    });
  }

  TypeId type_expr(const Expr& expr) {
    const SourceLocation location{expr.offset, expr.line, expr.column};
    if (expr.kind == Expr::Kind::Symbol) {
      if (expr.atom == "int") return integer_type;
      if (expr.atom == "bool") return bool_type;
      if (expr.atom == "float") return float_type;
      if (expr.atom == "unit") return unit_type;
      const auto found = nominal_.find(expr.atom);
      if (found != nominal_.end()) return found->second;
      fail(location, "unknown type name: " + expr.atom);
    }
    if (expr.children.empty() || !named(*expr.children.front(), "tuple"))
      fail(location, "expected a type expression");
    TypeNode node;
    node.kind = TypeKind::Tuple;
    for (size_t i = 1; i < expr.children.size(); ++i)
      node.fields.push_back(type_expr(*expr.children[i]));
    if (node.fields.empty()) fail(location, "empty tuple type");
    return intern(std::move(node), location);
  }

  void declare(const Expr& expr) {
    const SourceLocation location{expr.offset, expr.line, expr.column};
    const auto& children = expr.children;
    if (children.size() != 3 || children[1]->kind != Expr::Kind::Symbol)
      fail(location, "expected (deftype Name (record|union (label type) ...))");
    const auto& name = children[1]->atom;
    if (name == "int" || name == "bool" || name == "float" || name == "unit" ||
        nominal_.contains(name))
      fail(location, "duplicate type declaration: " + name);
    const auto& body = *children[2];
    if (body.kind != Expr::Kind::Apply || body.children.empty() ||
        body.children[0]->kind != Expr::Kind::Symbol)
      fail(location, "expected a record or union body");
    TypeNode node;
    node.name = name;
    if (named(*body.children[0], "record")) node.kind = TypeKind::Record;
    else if (named(*body.children[0], "union")) node.kind = TypeKind::Union;
    else fail(location, "expected a record or union body");
    for (size_t i = 1; i < body.children.size(); ++i) {
      const auto& field = *body.children[i];
      if (field.kind != Expr::Kind::Apply || field.children.size() != 2 ||
          field.children[0]->kind != Expr::Kind::Symbol)
        fail(SourceLocation{field.offset, field.line, field.column}, "expected (label type)");
      if (std::find(node.labels.begin(), node.labels.end(), field.children[0]->atom) !=
          node.labels.end())
        fail(location, "duplicate label: " + field.children[0]->atom);
      node.labels.push_back(field.children[0]->atom);
      node.fields.push_back(type_expr(*field.children[1]));
    }
    if (node.labels.empty()) fail(location, "a declared type needs at least one label");
    const TypeId id = intern(std::move(node), location);
    nominal_.emplace(name, id);
    arena_of(id, location);
  }

  bool is_declaration(const Expr& expr) const {
    return expr.kind == Expr::Kind::Apply && !expr.children.empty() &&
           named(*expr.children.front(), "deftype");
  }

  NodeId bool_literal(SourceLocation location, bool value) {
    Node node;
    node.op = Op::Bool;
    node.type = arena_of(bool_type, location);
    node.boolean = value;
    node.location = location;
    return add(std::move(node));
  }

  NodeId primitive_call(const Expr& expr, const Primitive& primitive, size_t depth) {
    const SourceLocation location{expr.offset, expr.line, expr.column};
    if (expr.children.size() - 1 != primitive.arity) fail(location, "wrong primitive arity");
    Node node;
    node.op = primitive.op;
    node.location = location;
    const size_t domain = arena_of(primitive.domain, location);
    for (size_t i = 1; i < expr.children.size(); ++i) {
      const NodeId operand = elaborate(*expr.children[i], depth + 1);
      unify(module_.nodes[operand].type, domain, module_.nodes[operand].location);
      node.operands.push_back(operand);
    }
    node.type = arena_of(primitive.result, location);
    return add(std::move(node));
  }

  NodeId binding(const Expr& expr, bool recursive, size_t depth) {
    const SourceLocation location{expr.offset, expr.line, expr.column};
    if (expr.children.size() != 4 || expr.children[1]->kind != Expr::Kind::Symbol)
      fail(location, recursive ? "expected (letrec name value body)"
                               : "expected (let name value body)");
    const size_t binder = fresh();
    if (recursive) scope_.emplace_back(expr.children[1]->atom, binder);
    const NodeId value = elaborate(*expr.children[2], depth + 1);
    if (recursive && module_.nodes[value].op != Op::Lambda)
      fail(module_.nodes[value].location, "letrec initializer must be a lambda");
    unify(binder, module_.nodes[value].type, module_.nodes[value].location);
    if (!recursive) scope_.emplace_back(expr.children[1]->atom, binder);
    const NodeId body = elaborate(*expr.children[3], depth + 1);
    scope_.pop_back();
    Node node;
    node.op = recursive ? Op::LetRec : Op::Let;
    node.location = location;
    node.operands = {value, body};
    node.binder = binder;
    node.type = module_.nodes[body].type;
    return add(std::move(node));
  }

  NodeId assignment(const Expr& expr, size_t depth) {
    const SourceLocation location{expr.offset, expr.line, expr.column};
    if (expr.children.size() != 3 || expr.children[1]->kind != Expr::Kind::Symbol)
      fail(location, "expected (set! name value)");
    const auto binding = lookup(expr.children[1]->atom);
    if (binding == scope_.rend()) fail(location, "unbound symbol: " + expr.children[1]->atom);
    if (binding->evaluation == Evaluation::ByName)
      fail(location, "cannot assign to a by-name parameter: " + expr.children[1]->atom);
    const auto index = static_cast<size_t>(binding - scope_.rbegin());
    const auto type = binding->type;
    const NodeId value = elaborate(*expr.children[2], depth + 1);
    unify(type, module_.nodes[value].type, module_.nodes[value].location);
    Node node;
    node.op = Op::Set;
    node.location = location;
    node.lexical_index = index;
    node.operands = {value};
    node.type = module_.nodes[value].type;
    return add(std::move(node));
  }

  NodeId tuple(const Expr& expr, size_t depth) {
    const SourceLocation location{expr.offset, expr.line, expr.column};
    if (expr.children.size() < 2) fail(location, "tuple requires at least one element");
    Node node;
    node.op = Op::Tuple;
    node.location = location;
    TypeNode type;
    type.kind = TypeKind::Tuple;
    for (size_t i = 1; i < expr.children.size(); ++i) {
      node.operands.push_back(elaborate(*expr.children[i], depth + 1));
      type.fields.push_back(module_.nodes[node.operands.back()].type);
    }
    node.type = concrete(std::move(type));
    return add(std::move(node));
  }

  NodeId tuple_get(const Expr& expr, size_t depth) {
    const SourceLocation location{expr.offset, expr.line, expr.column};
    if (expr.children.size() != 3) fail(location, "expected (tuple-get value index)");
    const auto& index_expr = *expr.children[2];
    if (index_expr.kind != Expr::Kind::Integer || !std::in_range<size_t>(index_expr.integer))
      fail(location, "tuple index must be a non-negative integer");
    const NodeId value = elaborate(*expr.children[1], depth + 1);
    Node node;
    node.op = Op::TupleGet;
    node.location = location;
    node.index = static_cast<size_t>(index_expr.integer);
    node.operands = {value};
    node.type = fresh();
    const NodeId id = add(std::move(node));
    pending_.push_back({id});
    return id;
  }

  NodeId record(const Expr& expr, size_t depth) {
    const SourceLocation location{expr.offset, expr.line, expr.column};
    const auto& children = expr.children;
    if (children.size() < 2 || children[1]->kind != Expr::Kind::Symbol)
      fail(location, "expected (record Name (label value) ...)");
    const auto found = nominal_.find(children[1]->atom);
    if (found == nominal_.end()) fail(location, "undeclared record type: " + children[1]->atom);
    const auto& declared = module_.types[found->second];
    if (declared.kind != TypeKind::Record) fail(location, "not a record type: " + declared.name);
    Node node;
    node.op = Op::Record;
    node.location = location;
    node.name = declared.name;
    node.type = arena_of(found->second, location);
    std::vector<bool> seen(declared.labels.size());
    for (size_t i = 2; i < children.size(); ++i) {
      const auto& field = *children[i];
      if (field.kind != Expr::Kind::Apply || field.children.size() != 2 ||
          field.children[0]->kind != Expr::Kind::Symbol)
        fail(SourceLocation{field.offset, field.line, field.column}, "expected (label value)");
      const auto& label = field.children[0]->atom;
      const auto position = std::find(declared.labels.begin(), declared.labels.end(), label);
      if (position == declared.labels.end()) fail(location, "unknown record field: " + label);
      const auto index = static_cast<size_t>(position - declared.labels.begin());
      if (seen[index]) fail(location, "duplicate record field: " + label);
      const NodeId value = elaborate(*field.children[1], depth + 1);
      unify(arena_of(declared.fields[index], location), module_.nodes[value].type,
            module_.nodes[value].location);
      seen[index] = true;
      node.operands.push_back(value);
      node.labels.push_back(label);
    }
    for (size_t i = 0; i < seen.size(); ++i)
      if (!seen[i]) fail(location, "missing record field: " + declared.labels[i]);
    return add(std::move(node));
  }

  NodeId record_get(const Expr& expr, size_t depth) {
    const SourceLocation location{expr.offset, expr.line, expr.column};
    if (expr.children.size() != 3 || expr.children[2]->kind != Expr::Kind::Symbol)
      fail(location, "expected (record-get value label)");
    const NodeId value = elaborate(*expr.children[1], depth + 1);
    Node node;
    node.op = Op::RecordGet;
    node.location = location;
    node.name = expr.children[2]->atom;
    node.operands = {value};
    node.type = fresh();
    const NodeId id = add(std::move(node));
    pending_.push_back({id});
    return id;
  }

  NodeId variant(const Expr& expr, size_t depth) {
    const SourceLocation location{expr.offset, expr.line, expr.column};
    const auto& children = expr.children;
    if (children.size() < 3 || children.size() > 4 || children[1]->kind != Expr::Kind::Symbol ||
        children[2]->kind != Expr::Kind::Symbol)
      fail(location, "expected (variant Name tag [payload])");
    const auto found = nominal_.find(children[1]->atom);
    if (found == nominal_.end()) fail(location, "undeclared union type: " + children[1]->atom);
    const auto& declared = module_.types[found->second];
    if (declared.kind != TypeKind::Union) fail(location, "not a union type: " + declared.name);
    const auto& tag = children[2]->atom;
    const auto position = std::find(declared.labels.begin(), declared.labels.end(), tag);
    if (position == declared.labels.end()) fail(location, "unknown union tag: " + tag);
    const auto index = static_cast<size_t>(position - declared.labels.begin());
    Node node;
    node.op = Op::Variant;
    node.location = location;
    node.name = declared.name;
    node.index = index;
    node.type = arena_of(found->second, location);
    if (children.size() == 4) {
      const NodeId payload = elaborate(*children[3], depth + 1);
      unify(arena_of(declared.fields[index], location), module_.nodes[payload].type,
            module_.nodes[payload].location);
      node.operands = {payload};
    } else if (declared.fields[index] != unit_type) {
      fail(location, "variant tag requires a payload: " + tag);
    }
    return add(std::move(node));
  }

  NodeId match(const Expr& expr, size_t depth) {
    const SourceLocation location{expr.offset, expr.line, expr.column};
    const auto& children = expr.children;
    if (children.size() < 4 || (children.size() - 2) % 2 != 0)
      fail(location, "expected (match value (tag name) body ...)");
    const NodeId scrutinee = elaborate(*children[1], depth + 1);
    // Arms are elaborated before the Match node so that every operand keeps a
    // smaller id than its parent (the module is a postorder forest).
    std::vector<std::string> labels;
    std::vector<NodeId> bodies;
    std::vector<size_t> binders;
    const size_t result = fresh();
    for (size_t i = 2; i < children.size(); i += 2) {
      const auto& arm = *children[i];
      if (arm.kind != Expr::Kind::Apply || arm.children.size() != 2 ||
          arm.children[0]->kind != Expr::Kind::Symbol ||
          arm.children[1]->kind != Expr::Kind::Symbol)
        fail(SourceLocation{arm.offset, arm.line, arm.column}, "expected (tag name)");
      const size_t binder = fresh();
      scope_.emplace_back(arm.children[1]->atom, binder);
      const NodeId body = elaborate(*children[i + 1], depth + 1);
      scope_.pop_back();
      unify(result, module_.nodes[body].type, module_.nodes[body].location);
      labels.push_back(arm.children[0]->atom);
      bodies.push_back(body);
      binders.push_back(binder);
    }
    Node node;
    node.op = Op::Match;
    node.location = location;
    node.operands.push_back(scrutinee);
    for (const auto body : bodies) node.operands.push_back(body);
    node.labels = std::move(labels);
    node.type = result;
    const NodeId id = add(std::move(node));
    for (size_t arm = 0; arm < binders.size(); ++arm)
      pending_.push_back({id, arm, binders[arm]});
    return id;
  }

  NodeId elaborate(const Expr& expr, size_t depth) {
    const SourceLocation location{expr.offset, expr.line, expr.column};
    if (depth > nesting_limit)
      fail(location, "TraceLambda nesting limit reached", Error::Code::ResourceLimit);
    if (expr.kind == Expr::Kind::Integer) {
      Node node;
      node.integer = expr.integer;
      node.type = arena_of(integer_type, location);
      node.location = location;
      return add(std::move(node));
    }
    if (expr.kind == Expr::Kind::Symbol) {
      if (expr.atom == "#t" || expr.atom == "#f") return bool_literal(location, expr.atom == "#t");
      if (detail::float_spelling(expr.atom)) {
        Node node;
        node.op = Op::Float;
        node.type = arena_of(float_type, location);
        node.location = location;
        const auto begin = expr.atom.data() + (expr.atom.starts_with('+') ? 1 : 0);
        const auto parsed = std::from_chars(begin, expr.atom.data() + expr.atom.size(), node.real);
        if (parsed.ec != std::errc{} || parsed.ptr != expr.atom.data() + expr.atom.size())
          fail(location, "invalid float literal: " + expr.atom);
        return add(std::move(node));
      }
      const auto binding = lookup(expr.atom);
      if (binding == scope_.rend()) {
        if (primitives().contains(expr.atom))
          fail(location, "first-class primitive is unsupported: " + expr.atom,
               Error::Code::Unsupported);
        fail(location, "unbound symbol: " + expr.atom);
      }
      Node node;
      node.op = Op::Variable;
      node.type = binding->type;
      node.location = location;
      node.lexical_index = static_cast<size_t>(binding - scope_.rbegin());
      return add(std::move(node));
    }

    const auto& children = expr.children;
    if (children.empty()) fail(location, "empty application");
    const auto& head = *children.front();
    const auto head_name = head.kind == Expr::Kind::Symbol ? std::string_view(head.atom)
                                                           : std::string_view{};
    const bool shadowed = !head_name.empty() && lookup(head_name) != scope_.rend();
    if (!shadowed) {
      if (head_name == "lambda") {
        const bool strict = children.size() == 4 && named(*children[1], "strict");
        if ((!strict && children.size() != 3) ||
            children[strict ? 2 : 1]->kind != Expr::Kind::Symbol)
          fail(location, "expected (lambda name body) or (lambda strict name body)",
               Error::Code::Parse);
        const size_t parameter = fresh();
        const auto strategy = strict ? Evaluation::Strict : Evaluation::ByName;
        scope_.emplace_back(children[strict ? 2 : 1]->atom, parameter, strategy);
        const NodeId body = elaborate(*children[strict ? 3 : 2], depth + 1);
        scope_.pop_back();
        Node node;
        node.op = Op::Lambda;
        node.evaluation = strategy;
        node.location = location;
        node.operands = {body};
        TypeNode signature;
        signature.kind = TypeKind::Function;
        signature.parameter = parameter;
        signature.result = module_.nodes[body].type;
        node.type = concrete(std::move(signature));
        return add(std::move(node));
      }
      if (head_name == "if") {
        if (children.size() != 4)
          fail(location, "expected (if condition then else)", Error::Code::Parse);
        Node node;
        node.op = Op::If;
        node.location = location;
        node.operands = {elaborate(*children[1], depth + 1),
                         elaborate(*children[2], depth + 1),
                         elaborate(*children[3], depth + 1)};
        conditions_.push_back(node.operands[0]);
        node.type = module_.nodes[node.operands[1]].type;
        unify(node.type, module_.nodes[node.operands[2]].type,
              module_.nodes[node.operands[2]].location);
        return add(std::move(node));
      }
      if (head_name == "begin") {
        if (children.size() < 2)
          fail(location, "begin requires a result expression", Error::Code::Parse);
        Node node;
        node.op = Op::Sequence;
        node.location = location;
        for (size_t i = 1; i < children.size(); ++i)
          node.operands.push_back(elaborate(*children[i], depth + 1));
        node.type = module_.nodes[node.operands.back()].type;
        return add(std::move(node));
      }
      if (head_name == "let") return binding(expr, false, depth);
      if (head_name == "letrec") return binding(expr, true, depth);
      if (head_name == "set!") return assignment(expr, depth);
      if (head_name == "unit") {
        if (children.size() != 1) fail(location, "unit takes no operands");
        Node node;
        node.op = Op::Unit;
        node.type = arena_of(unit_type, location);
        node.location = location;
        return add(std::move(node));
      }
      if (head_name == "and" || head_name == "or") {
        if (children.size() != 3) fail(location, "expected (and a b) or (or a b)");
        const NodeId a = elaborate(*children[1], depth + 1);
        const NodeId b = elaborate(*children[2], depth + 1);
        const size_t boolean = arena_of(bool_type, location);
        unify(module_.nodes[a].type, boolean, module_.nodes[a].location);
        unify(module_.nodes[b].type, boolean, module_.nodes[b].location);
        Node node;
        node.op = Op::If;
        node.location = location;
        node.type = boolean;
        if (head_name == "and")
          node.operands = {a, b, bool_literal(location, false)};
        else
          node.operands = {a, bool_literal(location, true), b};
        return add(std::move(node));
      }
      if (head_name == "tuple") return tuple(expr, depth);
      if (head_name == "tuple-get") return tuple_get(expr, depth);
      if (head_name == "record") return record(expr, depth);
      if (head_name == "record-get") return record_get(expr, depth);
      if (head_name == "variant") return variant(expr, depth);
      if (head_name == "match") return match(expr, depth);
      if (const auto found = primitives().find(head_name); found != primitives().end())
        return primitive_call(expr, found->second, depth);
    }

    if (children.size() < 2) fail(location, "application requires an argument", Error::Code::Parse);
    NodeId callee = elaborate(*children[0], depth + 1);
    for (size_t i = 1; i < children.size(); ++i) {
      const NodeId argument = elaborate(*children[i], depth + 1);
      const size_t result = fresh();
      TypeNode signature;
      signature.kind = TypeKind::Function;
      signature.parameter = module_.nodes[argument].type;
      signature.result = result;
      unify(module_.nodes[callee].type, concrete(std::move(signature)),
            module_.nodes[argument].location);
      Node node;
      node.op = Op::Apply;
      node.location = location;
      node.operands = {callee, argument};
      node.type = result;
      callee = add(std::move(node));
    }
    return callee;
  }

  // A projection or match may depend on the result of another deferred
  // constraint. Only revisit it when unification makes its operand concrete.
  void solve_pending() {
    for (size_t i = 0; i < pending_.size(); ++i) {
      const auto& node = module_.nodes[pending_[i].node];
      const auto operand = root(module_.nodes[node.operands[0]].type);
      if (types_[operand].concrete) ready_.push_back(i);
      else waiting_[operand].push_back(i);
    }
    for (size_t i = 0; i < ready_.size(); ++i) {
      const auto& pending = pending_[ready_[i]];
      auto& node = module_.nodes[pending.node];
      const size_t operand = root(module_.nodes[node.operands[0]].type);
      const auto& type = *types_[operand].concrete;
      if (node.op == Op::TupleGet) {
        if (type.kind != TypeKind::Tuple) fail(node.location, "tuple projection requires a tuple");
        if (node.index >= type.fields.size()) fail(node.location, "tuple projection out of range");
        unify(node.type, type.fields[node.index], node.location);
      } else {
        const bool match = node.op == Op::Match;
        if (type.kind != (match ? TypeKind::Union : TypeKind::Record))
          fail(node.location, match ? "match requires a union scrutinee"
                                    : "record projection requires a record");
        const auto& label = match ? node.labels[pending.arm] : node.name;
        const auto position = std::find(type.labels.begin(), type.labels.end(), label);
        if (position == type.labels.end())
          fail(node.location, match ? "unknown union tag: " + label : "unknown record field: " + label);
        const auto index = static_cast<size_t>(position - type.labels.begin());
        if (match) unify(pending.binder, type.fields[index], node.location);
        else {
          node.index = index;
          unify(node.type, type.fields[index], node.location);
        }
      }
    }
    if (ready_.size() != pending_.size()) {
      // Report the first unresolved constraint in source traversal order.
      for (const auto& pending : pending_) {
        const auto& node = module_.nodes[pending.node];
        if (!types_[root(module_.nodes[node.operands[0]].type)].concrete)
          fail(node.location, "cannot infer the type of the projected or matched value");
      }
    }
    for (const auto condition : conditions_) {
      const auto& node = module_.nodes[condition];
      const auto& type = types_[root(node.type)].concrete;
      if (type && type->kind != TypeKind::Bool && type->kind != TypeKind::Integer)
        fail(node.location, "conditional requires a boolean or integer");
    }
  }

public:
  Elaborator() {
    module_.types.resize(4);
    module_.types[integer_type].kind = TypeKind::Integer;
    module_.types[bool_type].kind = TypeKind::Bool;
    module_.types[float_type].kind = TypeKind::Float;
    module_.types[unit_type].kind = TypeKind::Unit;
  }

  Module run(const Program& program) {
    for (const auto& expr : program.forms) {
      if (is_declaration(*expr)) {
        declare(*expr);
        continue;
      }
      module_.forms.push_back(elaborate(*expr, 0));
    }
    solve_pending();
    for (auto& node : module_.nodes) {
      node.type = resolve(node.type, node.location);
      if (node.op == Op::Let || node.op == Op::LetRec)
        node.binder = resolve(node.binder, node.location);
    }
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
