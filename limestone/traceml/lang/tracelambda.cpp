#include "tracelambda.hpp"

#include <iomanip>
#include <limits>
#include <locale>
#include <set>
#include <sstream>

namespace limestone::traceml::lang::tracelambda {
namespace {

[[noreturn]] void invalid(const Node& node, std::string message,
                          Error::Code code = Error::Code::InvalidArgument) {
  throw Error{code, "TraceLambda " + std::to_string(node.location.line) + ":" +
                    std::to_string(node.location.column) + ": " + std::move(message)};
}

struct Operation {
  std::string_view name;
  size_t operands; // SIZE_MAX means "any nonzero count".
};

constexpr size_t variadic = static_cast<size_t>(-1);

Operation operation(const Node& node) {
  switch (node.op) {
    case Op::Integer: return {"int", 0};
    case Op::Bool: return {"bool", 0};
    case Op::Float: return {"float", 0};
    case Op::Unit: return {"unit", 0};
    case Op::Variable: return {"lookup", 0};
    case Op::Lambda:
      return {node.evaluation == Evaluation::Strict ? "lambda.strict" : "lambda.by-name", 1};
    case Op::Apply: return {"apply", 2};
    case Op::If: return {"if", 3};
    case Op::Sequence: return {"sequence", variadic};
    case Op::Let: return {"let", 2};
    case Op::LetRec: return {"letrec", 2};
    case Op::Set: return {"set", 1};
    case Op::AddChecked: return {"add.checked", 2};
    case Op::SubChecked: return {"sub.checked", 2};
    case Op::MulChecked: return {"mul.checked", 2};
    case Op::NegChecked: return {"neg.checked", 1};
    case Op::Mod: return {"mod", 2};
    case Op::BitAnd: return {"bit.and", 2};
    case Op::BitOr: return {"bit.or", 2};
    case Op::BitXor: return {"bit.xor", 2};
    case Op::Shl: return {"shl", 2};
    case Op::Shr: return {"shr", 2};
    case Op::Equal: return {"eq", 2};
    case Op::Less: return {"lt", 2};
    case Op::LessEqual: return {"le", 2};
    case Op::Greater: return {"gt", 2};
    case Op::GreaterEqual: return {"ge", 2};
    case Op::Not: return {"not", 1};
    case Op::AddFloat: return {"fadd", 2};
    case Op::SubFloat: return {"fsub", 2};
    case Op::MulFloat: return {"fmul", 2};
    case Op::DivFloat: return {"fdiv", 2};
    case Op::NegFloat: return {"fneg", 1};
    case Op::EqFloat: return {"feq", 2};
    case Op::LtFloat: return {"flt", 2};
    case Op::LeFloat: return {"fle", 2};
    case Op::Tuple: return {"tuple", variadic};
    case Op::TupleGet: return {"tuple.get", 1};
    case Op::Record: return {"record", variadic};
    case Op::RecordGet: return {"record.get", 1};
    case Op::Variant: return {"variant", variadic};
    case Op::Match: return {"match", variadic};
  }
  invalid(node, "unknown operation");
}

bool is_integer_binary(Op op) {
  switch (op) {
    case Op::AddChecked: case Op::SubChecked: case Op::MulChecked: case Op::Mod:
    case Op::BitAnd: case Op::BitOr: case Op::BitXor: case Op::Shl: case Op::Shr:
      return true;
    default: return false;
  }
}

bool is_integer_comparison(Op op) {
  switch (op) {
    case Op::Equal: case Op::Less: case Op::LessEqual:
    case Op::Greater: case Op::GreaterEqual:
      return true;
    default: return false;
  }
}

bool is_float_binary(Op op) {
  switch (op) {
    case Op::AddFloat: case Op::SubFloat: case Op::MulFloat: case Op::DivFloat:
      return true;
    default: return false;
  }
}

bool is_float_comparison(Op op) {
  switch (op) {
    case Op::EqFloat: case Op::LtFloat: case Op::LeFloat: return true;
    default: return false;
  }
}

class Verifier {
  const Module& module_;
  struct Binding {
    TypeId type;
    Evaluation evaluation = Evaluation::Strict;
  };
  std::vector<Binding> scope_;

  [[noreturn]] static void malformed(const char* message,
                                      Error::Code code = Error::Code::InvalidArgument) {
    throw Error{code, std::string("TraceLambda: ") + message};
  }

  const TypeNode& type_of(TypeId id, const Node& node) const {
    if (id >= module_.types.size()) invalid(node, "unknown type");
    return module_.types[id];
  }

  void verify_scope(NodeId id, size_t depth) {
    const auto& node = module_.nodes[id];
    if (depth > 256) invalid(node, "nesting limit reached", Error::Code::ResourceLimit);
    if (node.op == Op::Variable || node.op == Op::Set) {
      if (node.lexical_index >= scope_.size()) invalid(node, "unbound lexical index");
      const auto binding = scope_[scope_.size() - 1 - node.lexical_index];
      if (node.type != binding.type)
        invalid(node, "binding type mismatch");
      if (node.op == Op::Set && binding.evaluation == Evaluation::ByName)
        invalid(node, "cannot assign to a by-name parameter");
    }
    if (node.op == Op::Lambda) {
      scope_.emplace_back(type_of(node.type, node).parameter, node.evaluation);
      verify_scope(node.operands[0], depth + 1);
      scope_.pop_back();
      return;
    }
    if (node.op == Op::Let || node.op == Op::LetRec) {
      // A recursive binder is visible inside its own value.
      if (node.op == Op::LetRec) scope_.emplace_back(node.binder);
      verify_scope(node.operands[0], depth + 1);
      if (node.op == Op::Let) scope_.emplace_back(node.binder);
      verify_scope(node.operands[1], depth + 1);
      scope_.pop_back();
      return;
    }
    if (node.op == Op::Match) {
      verify_scope(node.operands[0], depth + 1);
      const auto& scrutinee = type_of(module_.nodes[node.operands[0]].type, node);
      if (scrutinee.kind != TypeKind::Union) invalid(node, "match requires a union");
      for (size_t arm = 0; arm < node.labels.size(); ++arm) {
        const auto tag = std::find(scrutinee.labels.begin(), scrutinee.labels.end(), node.labels[arm]);
        if (tag == scrutinee.labels.end()) invalid(node, "match arm is not a union tag");
        scope_.emplace_back(scrutinee.fields[static_cast<size_t>(tag - scrutinee.labels.begin())]);
        verify_scope(node.operands[arm + 1], depth + 1);
        scope_.pop_back();
      }
      return;
    }
    for (const auto child : node.operands) verify_scope(child, depth + 1);
  }

  void verify_node(const Node& node) const {
    if (!node.location.column || !node.location.line)
      invalid(node, "invalid source location");
    type_of(node.type, node);
    if (node.evaluation != Evaluation::ByName &&
        (node.op != Op::Lambda || node.evaluation != Evaluation::Strict))
      invalid(node, "unexpected evaluation strategy");
    if ((node.op != Op::Integer && node.integer != 0) ||
        (node.op != Op::Variable && node.op != Op::Set && node.lexical_index != 0) ||
        (node.op != Op::Float && node.real != 0.0) ||
        (node.op != Op::Bool && node.boolean))
      invalid(node, "unexpected immediate operand");
    const auto arity = operation(node).operands;
    // Only Variant may carry no operand: a tag with a unit payload.
    const bool empty_allowed = node.op == Op::Variant;
    if ((arity == variadic && node.operands.empty() && !empty_allowed) ||
        (arity != variadic && node.operands.size() != arity) ||
        (node.op == Op::Variant && node.operands.size() > 1))
      invalid(node, "wrong operand count");
    if (node.op == Op::Match && node.operands.size() != node.labels.size() + 1)
      invalid(node, "match operand count does not match its arms");
    if (node.op == Op::Record && node.labels.size() != node.operands.size())
      invalid(node, "record field names do not match its operands");
    if (node.op != Op::Record && node.op != Op::Match && !node.labels.empty())
      invalid(node, "unexpected labels");
    if (node.op != Op::Record && node.op != Op::Variant && node.op != Op::RecordGet &&
        !node.name.empty())
      invalid(node, "unexpected nominal name");
    if (node.op != Op::Let && node.op != Op::LetRec && node.binder != integer_type)
      invalid(node, "unexpected binder type");

    const auto type = [&](size_t i) { return module_.nodes[node.operands[i]].type; };
    const auto kind = [&](size_t i) { return type_of(type(i), node).kind; };
    const auto expect = [&](size_t i, TypeKind expected, const char* message) {
      if (kind(i) != expected) invalid(node, message);
    };
    switch (node.op) {
      case Op::Integer: if (node.type != integer_type) invalid(node, "integer literal type"); break;
      case Op::Bool: if (node.type != bool_type) invalid(node, "boolean literal type"); break;
      case Op::Float: if (node.type != float_type) invalid(node, "float literal type"); break;
      case Op::Unit: if (node.type != unit_type) invalid(node, "unit literal type"); break;
      case Op::Variable: break; // Checked from each root.
      case Op::Lambda: {
        const auto& signature = type_of(node.type, node);
        if (signature.kind != TypeKind::Function || signature.result != type(0))
          invalid(node, "invalid lambda result type");
        break;
      }
      case Op::Apply: {
        const auto& signature = type_of(type(0), node);
        if (signature.kind != TypeKind::Function) invalid(node, "application requires a function");
        if (type(1) != signature.parameter || node.type != signature.result)
          invalid(node, "application type mismatch");
        break;
      }
      case Op::If:
        if (kind(0) != TypeKind::Bool && kind(0) != TypeKind::Integer)
          invalid(node, "conditional requires a boolean");
        if (type(1) != node.type || type(2) != node.type)
          invalid(node, "conditional type mismatch");
        break;
      case Op::Sequence:
        if (type(node.operands.size() - 1) != node.type)
          invalid(node, "sequence type mismatch");
        break;
      case Op::Let:
      case Op::LetRec:
        if (node.binder != type(0) || type(1) != node.type)
          invalid(node, "binding type mismatch");
        if (node.op == Op::LetRec && module_.nodes[node.operands[0]].op != Op::Lambda)
          invalid(node, "letrec initializer must be a lambda");
        break;
      case Op::Set:
        if (type(0) != node.type) invalid(node, "assignment type mismatch");
        break;
      case Op::Tuple: {
        const auto& tuple = type_of(node.type, node);
        if (tuple.kind != TypeKind::Tuple || tuple.fields.size() != node.operands.size())
          invalid(node, "tuple type mismatch");
        for (size_t i = 0; i < node.operands.size(); ++i)
          if (tuple.fields[i] != type(i)) invalid(node, "tuple element type mismatch");
        break;
      }
      case Op::TupleGet: {
        const auto& tuple = type_of(type(0), node);
        if (tuple.kind != TypeKind::Tuple || node.index >= tuple.fields.size())
          invalid(node, "tuple projection out of range");
        if (node.type != tuple.fields[node.index]) invalid(node, "tuple projection type mismatch");
        break;
      }
      case Op::Record: {
        const auto& record = type_of(node.type, node);
        if (record.kind != TypeKind::Record || record.name != node.name ||
            record.fields.size() != node.operands.size())
          invalid(node, "record construction does not match its declaration");
        std::set<std::string_view> seen;
        for (size_t i = 0; i < node.operands.size(); ++i) {
          const auto field = std::find(record.labels.begin(), record.labels.end(), node.labels[i]);
          if (field == record.labels.end() || !seen.insert(node.labels[i]).second)
            invalid(node, "unknown or duplicate record field");
          if (record.fields[static_cast<size_t>(field - record.labels.begin())] != type(i))
            invalid(node, "record field type mismatch");
        }
        break;
      }
      case Op::RecordGet: {
        const auto& record = type_of(type(0), node);
        if (record.kind != TypeKind::Record) invalid(node, "record projection requires a record");
        const auto field = std::find(record.labels.begin(), record.labels.end(), node.name);
        if (field == record.labels.end() ||
            node.index != static_cast<size_t>(field - record.labels.begin()))
          invalid(node, "invalid record projection index");
        if (node.type != record.fields[node.index])
          invalid(node, "record projection type mismatch");
        break;
      }
      case Op::Variant: {
        const auto& variant = type_of(node.type, node);
        if (variant.kind != TypeKind::Union || variant.name != node.name ||
            node.index >= variant.fields.size())
          invalid(node, "variant construction does not match its declaration");
        const auto payload = variant.fields[node.index];
        if (node.operands.empty()) {
          if (payload != unit_type) invalid(node, "variant tag requires a payload");
        } else if (type(0) != payload) {
          invalid(node, "variant payload type mismatch");
        }
        break;
      }
      case Op::Match: {
        const auto& scrutinee = type_of(type(0), node);
        if (scrutinee.kind != TypeKind::Union) invalid(node, "match requires a union");
        std::set<std::string> seen;
        for (size_t arm = 0; arm < node.labels.size(); ++arm) {
          if (!seen.insert(node.labels[arm]).second) invalid(node, "duplicate match arm");
          if (type(arm + 1) != node.type) invalid(node, "match arm type mismatch");
        }
        if (seen.size() != scrutinee.labels.size()) invalid(node, "match is not exhaustive");
        for (const auto& tag : scrutinee.labels)
          if (!seen.contains(tag)) invalid(node, "match is not exhaustive");
        break;
      }
      default:
        if (is_integer_binary(node.op)) {
          if (node.type != integer_type || kind(0) != TypeKind::Integer ||
              kind(1) != TypeKind::Integer)
            invalid(node, "integer operation requires integer types");
        } else if (is_integer_comparison(node.op)) {
          if (node.type != bool_type || kind(0) != TypeKind::Integer ||
              kind(1) != TypeKind::Integer)
            invalid(node, "integer comparison requires integer types");
        } else if (node.op == Op::NegChecked) {
          if (node.type != integer_type || kind(0) != TypeKind::Integer)
            invalid(node, "negation requires an integer");
        } else if (node.op == Op::Not) {
          if (node.type != bool_type || kind(0) != TypeKind::Bool)
            invalid(node, "not requires a boolean");
        } else if (is_float_binary(node.op)) {
          if (node.type != float_type || kind(0) != TypeKind::Float ||
              kind(1) != TypeKind::Float)
            invalid(node, "float operation requires float types");
        } else if (is_float_comparison(node.op)) {
          if (node.type != bool_type || kind(0) != TypeKind::Float ||
              kind(1) != TypeKind::Float)
            invalid(node, "float comparison requires float types");
        } else if (node.op == Op::NegFloat) {
          if (node.type != float_type || kind(0) != TypeKind::Float)
            invalid(node, "float negation requires a float");
        } else {
          invalid(node, "unhandled operation");
        }
    }
  }

public:
  explicit Verifier(const Module& module) : module_(module) {}

  void run() {
    if (module_.forms.empty()) malformed("empty module");
    if (module_.nodes.size() > 100000 || module_.types.size() > 200000)
      malformed("module size limit reached", Error::Code::ResourceLimit);
    if (module_.types.size() < 4) malformed("missing scalar types");
    if (module_.types[0].kind != TypeKind::Integer || module_.types[1].kind != TypeKind::Bool ||
        module_.types[2].kind != TypeKind::Float || module_.types[3].kind != TypeKind::Unit)
      malformed("invalid scalar type prefix");
    for (size_t i = 0; i < 4; ++i) {
      const auto& type = module_.types[i];
      if (!type.fields.empty() || !type.labels.empty() || !type.name.empty() ||
          type.parameter || type.result)
        malformed("scalar type carries compound data");
    }
    std::set<std::string_view> nominal_names;
    std::set<TypeNode> signatures;
    for (size_t i = 4; i < module_.types.size(); ++i) {
      const auto& type = module_.types[i];
      const auto check = [&](TypeId id) {
        if (id >= i) malformed("type table is not ordered");
      };
      if (type.kind != TypeKind::Function && (type.parameter || type.result))
        malformed("non-function type carries a signature");
      switch (type.kind) {
        case TypeKind::Integer: case TypeKind::Bool: case TypeKind::Float: case TypeKind::Unit:
          malformed("scalar type in the derived table");
        case TypeKind::Tuple:
          if (type.fields.empty()) malformed("empty tuple type");
          if (!type.labels.empty() || !type.name.empty())
            malformed("tuple type carries nominal data");
          for (const auto field : type.fields) check(field);
          break;
        case TypeKind::Function:
          check(type.parameter);
          check(type.result);
          if (!type.fields.empty() || !type.labels.empty() || !type.name.empty())
            malformed("function type carries structural data");
          break;
        case TypeKind::Record:
        case TypeKind::Union:
          if (type.name.empty() || type.fields.empty() ||
              type.fields.size() != type.labels.size())
            malformed("invalid nominal type");
          if (!nominal_names.insert(type.name).second)
            malformed("duplicate nominal type name");
          {
            std::set<std::string> labels;
            for (const auto& label : type.labels)
              if (label.empty() || !labels.insert(label).second)
                malformed("duplicate nominal label");
          }
          for (const auto field : type.fields) check(field);
          break;
        default: malformed("unknown type kind");
      }
      if (!signatures.insert(type).second) malformed("duplicate compound type");
    }

    std::vector<bool> used(module_.nodes.size());
    for (size_t i = 0; i < module_.nodes.size(); ++i) {
      const auto& node = module_.nodes[i];
      for (const auto child : node.operands) {
        if (child >= i || used[child]) invalid(node, "expected a postorder tree");
        used[child] = true;
      }
      verify_node(node);
    }
    for (const auto form : module_.forms) {
      if (form >= used.size() || used[form]) malformed("invalid top-level form");
      used[form] = true;
    }
    if (std::ranges::find(used, false) != used.end()) malformed("unreachable node");
    for (const auto form : module_.forms) verify_scope(form, 0);
  }
};

} // namespace

std::string type_name(const Module& module, TypeId id) {
  if (id >= module.types.size()) return "<unknown>";
  const auto& type = module.types[id];
  switch (type.kind) {
    case TypeKind::Integer: return "int";
    case TypeKind::Bool: return "bool";
    case TypeKind::Float: return "float";
    case TypeKind::Unit: return "unit";
    case TypeKind::Function:
      return "!" + std::to_string(type.parameter) + " -> !" + std::to_string(type.result);
    case TypeKind::Tuple: {
      std::string out = "(";
      for (size_t i = 0; i < type.fields.size(); ++i) {
        if (i) out += " * ";
        out += "!" + std::to_string(type.fields[i]);
      }
      return out + ")";
    }
    case TypeKind::Record: return "record " + type.name;
    case TypeKind::Union: return "union " + type.name;
  }
  return "<invalid>";
}

Result<int> verify(const Module& module) {
  try {
    Verifier(module).run();
    return Result<int>::ok(0);
  } catch (const Error& error) {
    return Result<int>::err(error);
  } catch (const std::bad_alloc&) {
    return Result<int>::err({Error::Code::ResourceLimit, "TraceLambda verification allocation failed"});
  }
}

Result<std::string> print(const Module& module) {
  if (const auto valid = verify(module); !valid) return Result<std::string>::err(valid.error());
  try {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(std::numeric_limits<double>::max_digits10);
    for (size_t i = 0; i < module.types.size(); ++i) {
      out << "type !" << i << " = " << type_name(module, i);
      const auto& type = module.types[i];
      for (size_t field = 0; field < type.labels.size(); ++field)
        out << ' ' << type.labels[field] << ":!" << type.fields[field];
      out << '\n';
    }
    for (size_t i = 0; i < module.nodes.size(); ++i) {
      const auto& node = module.nodes[i];
      out << '%' << i << " : !" << node.type << " = " << operation(node).name;
      if (node.op == Op::Integer) out << ' ' << node.integer;
      if (node.op == Op::Float) out << ' ' << node.real;
      if (node.op == Op::Bool) out << ' ' << (node.boolean ? "#t" : "#f");
      if (node.op == Op::Variable || node.op == Op::Set) out << ' ' << node.lexical_index;
      if (node.op == Op::TupleGet || node.op == Op::Variant) out << ' ' << node.index;
      if (node.op == Op::Record || node.op == Op::Variant) out << ' ' << node.name;
      if (node.op == Op::RecordGet) out << ' ' << node.name;
      if (node.op == Op::Record || node.op == Op::Match)
        for (const auto& label : node.labels) out << ' ' << label;
      for (const auto operand : node.operands) out << " %" << operand;
      out << " @" << node.location.line << ':' << node.location.column << '\n';
    }
    out << "forms";
    for (const auto form : module.forms) out << " %" << form;
    out << '\n';
    return Result<std::string>::ok(out.str());
  } catch (const std::bad_alloc&) {
    return Result<std::string>::err({Error::Code::ResourceLimit, "TraceLambda print allocation failed"});
  }
}

} // namespace limestone::traceml::lang::tracelambda
