#include "tracelambda.hpp"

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
  size_t operands;
};

Operation operation(const Node& node) {
  switch (node.op) {
    case Op::Integer: return {"int", 0};
    case Op::Variable: return {"lookup", 0};
    case Op::Lambda:
      return {node.evaluation == Evaluation::Strict ? "lambda.strict" : "lambda.by-name", 1};
    case Op::Apply: return {"apply", 2};
    case Op::If: return {"if", 3};
    case Op::Sequence: return {"sequence", node.operands.size()};
    case Op::AddChecked: return {"add.checked", 2};
    case Op::SubChecked: return {"sub.checked", 2};
    case Op::MulChecked: return {"mul.checked", 2};
    case Op::NegChecked: return {"neg.checked", 1};
    case Op::Equal: return {"eq", 2};
    case Op::Less: return {"lt", 2};
  }
  invalid(node, "unknown operation");
}

class Verifier {
  const Module& module_;
  std::vector<TypeId> scope_;

  [[noreturn]] static void malformed(const char* message,
                                      Error::Code code = Error::Code::InvalidArgument) {
    throw Error{code, std::string("TraceLambda: ") + message};
  }

  void verify_scope(NodeId id, size_t depth) {
    const auto& node = module_.nodes[id];
    if (depth > 256) invalid(node, "nesting limit reached", Error::Code::ResourceLimit);
    if (node.op == Op::Variable) {
      if (node.lexical_index >= scope_.size()) invalid(node, "unbound lexical index");
      if (node.type != scope_[scope_.size() - 1 - node.lexical_index])
        invalid(node, "binding type mismatch");
    }
    if (node.op == Op::Lambda)
      scope_.push_back(module_.function_types[node.type - 1].parameter);
    for (const auto child : node.operands) verify_scope(child, depth + 1);
    if (node.op == Op::Lambda) scope_.pop_back();
  }

  void verify_node(const Node& node) const {
    if (!node.location.column || !node.location.line)
      invalid(node, "invalid source location");
    if (node.type > module_.function_types.size()) invalid(node, "unknown type");
    if (node.evaluation != Evaluation::ByName &&
        (node.op != Op::Lambda || node.evaluation != Evaluation::Strict))
      invalid(node, "unexpected evaluation strategy");
    if ((node.op != Op::Integer && node.integer != 0) ||
        (node.op != Op::Variable && node.lexical_index != 0))
      invalid(node, "unexpected immediate operand");
    if (node.operands.size() != operation(node).operands ||
        (node.op == Op::Sequence && node.operands.empty()))
      invalid(node, "wrong operand count");

    const auto type = [&](size_t i) { return module_.nodes[node.operands[i]].type; };
    switch (node.op) {
      case Op::Variable: break; // Scope checked from each root.
      case Op::Lambda:
        if (!node.type || module_.function_types[node.type - 1].result != type(0))
          invalid(node, "invalid lambda result type");
        break;
      case Op::Apply: {
        if (!type(0)) invalid(node, "application requires a function");
        const auto [parameter, result] = module_.function_types[type(0) - 1];
        if (type(1) != parameter || node.type != result)
          invalid(node, "application type mismatch");
        break;
      }
      case Op::If:
        if (type(0) != integer_type || type(1) != node.type || type(2) != node.type)
          invalid(node, "conditional type mismatch");
        break;
      case Op::Sequence:
        if (type(node.operands.size() - 1) != node.type)
          invalid(node, "sequence type mismatch");
        break;
      default:
        if (node.type != integer_type ||
            std::ranges::any_of(node.operands, [&](NodeId child) {
              return module_.nodes[child].type != integer_type;
            }))
          invalid(node, "integer operation requires integer types");
    }
  }

public:
  explicit Verifier(const Module& module) : module_(module) {}

  void run() {
    if (module_.forms.empty()) malformed("empty module");
    if (module_.nodes.size() > 100000 || module_.function_types.size() > 200000)
      malformed("module size limit reached", Error::Code::ResourceLimit);
    std::set<std::pair<TypeId, TypeId>> types;
    for (size_t i = 0; i < module_.function_types.size(); ++i) {
      const auto [parameter, result] = module_.function_types[i];
      if (parameter > i || result > i || !types.emplace(parameter, result).second)
        malformed("invalid function type table");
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
    out << "type !0 = int\n";
    for (size_t i = 0; i < module.function_types.size(); ++i) {
      const auto [parameter, result] = module.function_types[i];
      out << "type !" << i + 1 << " = !" << parameter << " -> !" << result << '\n';
    }
    for (size_t i = 0; i < module.nodes.size(); ++i) {
      const auto& node = module.nodes[i];
      out << '%' << i << " : !" << node.type << " = " << operation(node).name;
      if (node.op == Op::Integer) out << ' ' << node.integer;
      if (node.op == Op::Variable) out << ' ' << node.lexical_index;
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
