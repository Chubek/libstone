#pragma once

#include "../../limestone/foundation.hpp"

namespace limestone::traceml::lang::tracelambda {

struct SourceLocation {
  size_t offset = 0;
  uint32_t line = 1;
  uint32_t column = 1;
  bool operator==(const SourceLocation&) const = default;
};

enum class Evaluation { ByName, Strict };
enum class Op {
  Integer, Variable, Lambda, Apply, If, Sequence,
  AddChecked, SubChecked, MulChecked, NegChecked, Equal, Less
};

using NodeId = size_t;
using TypeId = size_t;
inline constexpr TypeId integer_type = 0;

struct FunctionType {
  TypeId parameter;
  TypeId result;
};

struct Node {
  Op op = Op::Integer;
  TypeId type = integer_type;
  SourceLocation location;
  std::vector<NodeId> operands;
  int64_t integer = 0;              // Integer only.
  size_t lexical_index = 0;        // Variable only; zero is the nearest binder.
  Evaluation evaluation = Evaluation::ByName; // Lambda's parameter strategy.
};

struct Module {
  // Type k+1 is function_types[k]. Signatures are unique and only refer to
  // earlier types. Strategy belongs to the lambda, not its function type.
  std::vector<FunctionType> function_types;
  // Closed top-level forms in evaluation order. Nodes form a forest in
  // postorder; each node has exactly one parent or is a top-level form.
  std::vector<Node> nodes;
  std::vector<NodeId> forms;
};

// Uses the existing S-expression syntax. Ordinary lambdas bind by name;
// (lambda strict x body) evaluates x once before entering body. Applications
// associate to the left. Direct integer primitives are strict left to right;
// conditionals test a nonzero integer and evaluate only the selected arm.
// Types are monomorphic; unconstrained parameter types default to integer.
// First-class primitives and recursive types are outside this slice.
Result<Module> compile(std::string_view source);

// Checks shape, canonical types, lexical scope and operand/result types.
Result<int> verify(const Module&);
Result<std::string> print(const Module&);

} // namespace limestone::traceml::lang::tracelambda
