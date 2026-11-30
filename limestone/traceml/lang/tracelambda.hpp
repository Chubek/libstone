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
  Integer, Bool, Float, Unit, Variable, Lambda, Apply, If, Sequence,
  Let, LetRec, Set,
  AddChecked, SubChecked, MulChecked, NegChecked,
  Mod, BitAnd, BitOr, BitXor, Shl, Shr,
  Equal, Less, LessEqual, Greater, GreaterEqual, Not,
  AddFloat, SubFloat, MulFloat, DivFloat, NegFloat, EqFloat, LtFloat, LeFloat,
  Tuple, TupleGet, Record, RecordGet, Variant, Match
};

using NodeId = size_t;
using TypeId = size_t;

// The first four type ids are fixed so that the common scalar types never
// need a table lookup by index arithmetic.
inline constexpr TypeId integer_type = 0;
inline constexpr TypeId bool_type = 1;
inline constexpr TypeId float_type = 2;
inline constexpr TypeId unit_type = 3;

enum class TypeKind : uint8_t { Integer, Bool, Float, Unit, Tuple, Record, Union, Function };

// A structural or nominal type. Tuple and Function are structural; Record and
// Union are nominal (identified by `name`) and must keep one consistent shape.
struct TypeNode {
  TypeKind kind = TypeKind::Integer;
  std::vector<TypeId> fields;       // Tuple elements, record fields, union payloads.
  std::vector<std::string> labels;  // Record field names, union tag names.
  std::string name;                 // Nominal record/union name.
  TypeId parameter = 0, result = 0; // Function only.
  auto operator<=>(const TypeNode&) const = default;
};

struct Node {
  Op op = Op::Integer;
  TypeId type = integer_type;
  SourceLocation location;
  std::vector<NodeId> operands;
  int64_t integer = 0;              // Integer only.
  double real = 0.0;                // Float only.
  bool boolean = false;             // Bool only.
  size_t lexical_index = 0;         // Variable/Set only; zero is the nearest binder.
  size_t index = 0;                 // TupleGet/RecordGet field, Variant tag.
  std::string name;                 // Record/Variant nominal name.
  std::vector<std::string> labels;  // Record fields and Match arms, in source order.
  TypeId binder = integer_type;     // Let/LetRec binder type.
  Evaluation evaluation = Evaluation::ByName; // Lambda's parameter strategy.
};

struct Module {
  // Types 0..3 are int/bool/float/unit. Later entries are tuples, records, unions
  // and function signatures; every referenced id is smaller than the entry
  // that references it.
  std::vector<TypeNode> types;
  // Closed top-level forms in evaluation order. Nodes form a forest in
  // postorder; each node has exactly one parent or is a top-level form.
  std::vector<Node> nodes;
  std::vector<NodeId> forms;
};

// Surface syntax (the existing S-expression reader supplies the tree):
//   literals        42  -7  #t  #f  1.5  -2.5e3
//   lambda          (lambda x body)  (lambda strict x body)
//   binding         (let x value body)  (letrec f lambda body)  (set! x value)
//   control         (if c t e)  (begin e ...)
//   integers        add sub mul neg mod bit-and bit-or bit-xor shl shr
//                   eq lt le gt ge
//   floats          fadd fsub fmul fdiv fneg feq flt fle
//   aggregates      (tuple e ...)  (tuple-get e i)
//                   (record Name (label e) ...)  (record-get e label)
//                   (variant Name tag e)  (match e (tag x) body ...)
//   logic           (not a)  (and a b)  (or a b) — and/or short-circuit
// Applications associate to the left. Ordinary lambdas bind by name; strict
// lambdas evaluate the argument once on entry. Types are monomorphic and
// inferred; unconstrained parameter types default to integer. Match arms must
// cover every tag of the scrutinee's union, in any order. Record initializers
// run in source order. Assignment requires a binder that holds a strict value.
Result<Module> compile(std::string_view source);

// Checks shape, canonical types, lexical scope, operand/result types and
// nominal record/union consistency.
Result<int> verify(const Module&);
Result<std::string> print(const Module&);

// Human-readable type rendering, used by diagnostics and tests.
std::string type_name(const Module&, TypeId);

} // namespace limestone::traceml::lang::tracelambda
