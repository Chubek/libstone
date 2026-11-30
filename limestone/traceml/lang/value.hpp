#pragma once

// TraceML shared value and type model.
//
// This header is the architectural contract between the frontend (W1), the
// CESK-Theta runtime (W2), the trace IR (W3), the native backend (W4) and the
// embedding layer (W5). It is intentionally dependency-free apart from the
// Limestone foundation header so that every layer can include it.
//
// Design rules:
//   * Types are immutable and shared; values are immutable and shared.
//   * Every value carries its type. There is no untyped cell at this level.
//   * Runtime identities are opaque, and must not be serialized as live handles.
//   * Int is signed 64-bit; Float uses the host C++ double representation.

#include "../../limestone/foundation.hpp"

namespace limestone::traceml::lang {

enum class TypeKind : uint8_t {
  Void, Bool, Int, Float, String, Tuple, Record, Union, Function, Handle
};

struct Type;
using TypeRef = std::shared_ptr<const Type>;

// A structural type. `name` is nominal for Record/Union/Function/Handle and
// empty for structural types. `fields` holds element types for Tuple, field
// types for Record, and the single payload type per variant for Union.
struct Type {
  TypeKind kind = TypeKind::Void;
  std::string name;
  std::vector<TypeRef> fields;
  std::vector<std::string> labels;
  bool operator==(const Type& other) const;
};

TypeRef void_type();
TypeRef bool_type();
TypeRef int_type();
TypeRef float_type();
TypeRef string_type();
TypeRef function_type(std::string name = {});
TypeRef handle_type(std::string name = {});
Result<TypeRef> tuple_type(std::vector<TypeRef> fields);
Result<TypeRef> record_type(std::string name, std::vector<std::string> labels,
                            std::vector<TypeRef> fields);
Result<TypeRef> union_type(std::string name, std::vector<std::string> tags,
                           std::vector<TypeRef> payloads);
bool same_type(const TypeRef& a, const TypeRef& b);
std::string type_name(const TypeRef& type);
std::string type_signature(const TypeRef& type);

enum class ValueKind : uint8_t {
  Void, Bool, Int, Float, String, Tuple, Record, Union, Function, Handle
};

struct Value;
using ValueRef = std::shared_ptr<const Value>;

// Immutable runtime value. Exactly one payload family is meaningful for a
// given `type->kind`; the others stay at their default. `handle` is an opaque
// runtime identity (closure, heap object) and is never a host pointer.
struct Value {
  TypeRef type;
  bool boolean = false;
  int64_t integer = 0;
  double real = 0.0;
  std::string text;
  uint32_t tag = 0;
  uint64_t handle = 0;
  std::vector<ValueRef> items;
  bool operator==(const Value& other) const;
};

ValueRef make_void();
ValueRef make_bool(bool value);
ValueRef make_int(int64_t value);
ValueRef make_float(double value);
ValueRef make_string(std::string value);
ValueRef make_function(std::string name, uint64_t handle);
ValueRef make_handle(std::string name, uint64_t handle);
Result<ValueRef> make_tuple(std::vector<ValueRef> items);
Result<ValueRef> make_record(std::string name, std::vector<std::string> labels,
                             std::vector<ValueRef> items);
Result<ValueRef> make_union(std::string name, uint32_t tag, ValueRef payload);
// Constructs a variant of a declared union. The zero-based tag selects one
// payload type; every variant of that union retains the same TypeRef.
Result<ValueRef> make_union(TypeRef type, uint32_t tag, ValueRef payload);

ValueKind kind_of(const Value& value);
bool is_truthy(const Value& value);
// Structural equality. Function and Handle values compare by identity.
bool equal(const Value& a, const Value& b);
std::string print(const Value& value);

} // namespace limestone::traceml::lang
