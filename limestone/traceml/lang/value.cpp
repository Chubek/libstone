#include "value.hpp"

#include <cmath>
#include <limits>
#include <locale>
#include <sstream>

namespace limestone::traceml::lang {
namespace {

std::shared_ptr<Type> make_type(TypeKind kind, std::string name = {}) {
  auto type = std::make_shared<Type>();
  type->kind = kind;
  type->name = std::move(name);
  return type;
}

std::shared_ptr<Value> make_value(TypeRef type) {
  auto value = std::make_shared<Value>();
  value->type = std::move(type);
  return value;
}

bool valid_labels(const std::vector<std::string>& labels) {
  std::unordered_set<std::string_view> seen;
  for (const auto& label : labels)
    if (label.empty() || !seen.insert(label).second) return false;
  return true;
}

} // namespace

bool Type::operator==(const Type& other) const {
  if (kind != other.kind || name != other.name || labels != other.labels ||
      fields.size() != other.fields.size())
    return false;
  for (size_t i = 0; i < fields.size(); ++i)
    if (!same_type(fields[i], other.fields[i])) return false;
  return true;
}

TypeRef void_type() {
  static const TypeRef type = make_type(TypeKind::Void);
  return type;
}
TypeRef bool_type() {
  static const TypeRef type = make_type(TypeKind::Bool);
  return type;
}
TypeRef int_type() {
  static const TypeRef type = make_type(TypeKind::Int);
  return type;
}
TypeRef float_type() {
  static const TypeRef type = make_type(TypeKind::Float);
  return type;
}
TypeRef string_type() {
  static const TypeRef type = make_type(TypeKind::String);
  return type;
}
TypeRef function_type(std::string name) {
  static const TypeRef anonymous = make_type(TypeKind::Function);
  if (name.empty()) return anonymous;
  return make_type(TypeKind::Function, std::move(name));
}
TypeRef handle_type(std::string name) {
  return make_type(TypeKind::Handle, std::move(name));
}
Result<TypeRef> tuple_type(std::vector<TypeRef> fields) {
  for (const auto& field : fields)
    if (!field) return Result<TypeRef>::err({Error::Code::InvalidArgument,
                                             "tuple field has no type"});
  auto type = make_type(TypeKind::Tuple);
  type->fields = std::move(fields);
  return Result<TypeRef>::ok(type);
}
Result<TypeRef> record_type(std::string name, std::vector<std::string> labels,
                            std::vector<TypeRef> fields) {
  if (name.empty()) return Result<TypeRef>::err({Error::Code::InvalidArgument,
                                                 "record type needs a name"});
  if (labels.size() != fields.size())
    return Result<TypeRef>::err({Error::Code::InvalidArgument,
                                 "record labels and fields disagree"});
  if (!valid_labels(labels))
    return Result<TypeRef>::err({Error::Code::InvalidArgument,
                                 "record labels must be nonempty and unique"});
  for (const auto& field : fields)
    if (!field) return Result<TypeRef>::err({Error::Code::InvalidArgument,
                                             "record field has no type"});
  auto type = make_type(TypeKind::Record, std::move(name));
  type->labels = std::move(labels);
  type->fields = std::move(fields);
  return Result<TypeRef>::ok(type);
}
Result<TypeRef> union_type(std::string name, std::vector<std::string> tags,
                           std::vector<TypeRef> payloads) {
  if (name.empty()) return Result<TypeRef>::err({Error::Code::InvalidArgument,
                                                 "union type needs a name"});
  if (tags.empty() || tags.size() != payloads.size())
    return Result<TypeRef>::err({Error::Code::InvalidArgument,
                                 "union tags and payloads disagree"});
  if (!valid_labels(tags))
    return Result<TypeRef>::err({Error::Code::InvalidArgument,
                                 "union tags must be nonempty and unique"});
  for (const auto& payload : payloads)
    if (!payload) return Result<TypeRef>::err({Error::Code::InvalidArgument,
                                               "union payload has no type"});
  auto type = make_type(TypeKind::Union, std::move(name));
  type->labels = std::move(tags);
  type->fields = std::move(payloads);
  return Result<TypeRef>::ok(type);
}

bool same_type(const TypeRef& a, const TypeRef& b) {
  if (a == b) return true;
  if (!a || !b) return false;
  return *a == *b;
}

std::string type_name(const TypeRef& type) {
  if (!type) return "<untyped>";
  switch (type->kind) {
    case TypeKind::Void: return "void";
    case TypeKind::Bool: return "bool";
    case TypeKind::Int: return "int";
    case TypeKind::Float: return "float";
    case TypeKind::String: return "string";
    case TypeKind::Function: return type->name.empty() ? "function" : type->name;
    case TypeKind::Handle: return type->name.empty() ? "handle" : type->name;
    case TypeKind::Tuple: {
      std::string out = "(";
      for (size_t i = 0; i < type->fields.size(); ++i) {
        if (i) out += " * ";
        out += type_name(type->fields[i]);
      }
      return out + ")";
    }
    case TypeKind::Record: return "record " + type->name;
    case TypeKind::Union: return "union " + type->name;
  }
  return "<invalid>";
}

std::string type_signature(const TypeRef& type) {
  if (!type) return "?";
  switch (type->kind) {
    case TypeKind::Void: return "v";
    case TypeKind::Bool: return "b";
    case TypeKind::Int: return "i";
    case TypeKind::Float: return "f";
    case TypeKind::String: return "s";
    case TypeKind::Function: return "F(" + type->name + ")";
    case TypeKind::Handle: return "H(" + type->name + ")";
    case TypeKind::Tuple: {
      std::string out = "t(";
      for (size_t i = 0; i < type->fields.size(); ++i) {
        if (i) out += ",";
        out += type_signature(type->fields[i]);
      }
      return out + ")";
    }
    case TypeKind::Record: {
      std::string out = "r(" + type->name + ":";
      for (size_t i = 0; i < type->fields.size(); ++i) {
        if (i) out += ",";
        out += (i < type->labels.size() ? type->labels[i] : "?") +
               "=" + type_signature(type->fields[i]);
      }
      return out + ")";
    }
    case TypeKind::Union: {
      std::string out = "u(" + type->name + ":";
      for (size_t i = 0; i < type->fields.size(); ++i) {
        if (i) out += ",";
        out += (i < type->labels.size() ? type->labels[i] : "?") +
               "=" + type_signature(type->fields[i]);
      }
      return out + ")";
    }
  }
  return "?";
}

bool Value::operator==(const Value& other) const { return equal(*this, other); }

ValueRef make_void() { return make_value(void_type()); }
ValueRef make_bool(bool value) {
  auto result = make_value(bool_type());
  result->boolean = value;
  return result;
}
ValueRef make_int(int64_t value) {
  auto result = make_value(int_type());
  result->integer = value;
  return result;
}
ValueRef make_float(double value) {
  auto result = make_value(float_type());
  result->real = value;
  return result;
}
ValueRef make_string(std::string value) {
  auto result = make_value(string_type());
  result->text = std::move(value);
  return result;
}
ValueRef make_function(std::string name, uint64_t handle) {
  auto result = make_value(function_type(std::move(name)));
  result->handle = handle;
  return result;
}
ValueRef make_handle(std::string name, uint64_t handle) {
  auto result = make_value(handle_type(std::move(name)));
  result->handle = handle;
  return result;
}
Result<ValueRef> make_tuple(std::vector<ValueRef> items) {
  std::vector<TypeRef> fields;
  fields.reserve(items.size());
  for (const auto& item : items) {
    if (!item) return Result<ValueRef>::err({Error::Code::InvalidArgument,
                                             "tuple element has no value"});
    fields.push_back(item->type);
  }
  auto type = tuple_type(std::move(fields));
  if (!type) return Result<ValueRef>::err(type.error());
  auto value = make_value(type.value());
  value->items = std::move(items);
  return Result<ValueRef>::ok(value);
}
Result<ValueRef> make_record(std::string name, std::vector<std::string> labels,
                             std::vector<ValueRef> items) {
  std::vector<TypeRef> fields;
  fields.reserve(items.size());
  for (const auto& item : items) {
    if (!item) return Result<ValueRef>::err({Error::Code::InvalidArgument,
                                             "record field has no value"});
    fields.push_back(item->type);
  }
  auto type = record_type(std::move(name), std::move(labels), std::move(fields));
  if (!type) return Result<ValueRef>::err(type.error());
  auto value = make_value(type.value());
  value->items = std::move(items);
  return Result<ValueRef>::ok(value);
}
Result<ValueRef> make_union(std::string name, uint32_t tag, ValueRef payload) {
  if (!payload) return Result<ValueRef>::err({Error::Code::InvalidArgument,
                                              "union payload has no value"});
  std::vector<std::string> labels{"v" + std::to_string(tag)};
  auto type = union_type(std::move(name), std::move(labels), {payload->type});
  if (!type) return Result<ValueRef>::err(type.error());
  auto value = make_value(type.value());
  value->tag = tag;
  value->items.push_back(std::move(payload));
  return Result<ValueRef>::ok(value);
}

Result<ValueRef> make_union(TypeRef type, uint32_t tag, ValueRef payload) {
  if (!type || type->kind != TypeKind::Union || tag >= type->fields.size() ||
      !type->fields[tag] || !payload || !same_type(type->fields[tag], payload->type))
    return Result<ValueRef>::err({Error::Code::InvalidArgument,
                                  "invalid union tag or payload type"});
  auto value = make_value(std::move(type));
  value->tag = tag;
  value->items.push_back(std::move(payload));
  return Result<ValueRef>::ok(value);
}

ValueKind kind_of(const Value& value) {
  if (!value.type) return ValueKind::Void;
  switch (value.type->kind) {
    case TypeKind::Void: return ValueKind::Void;
    case TypeKind::Bool: return ValueKind::Bool;
    case TypeKind::Int: return ValueKind::Int;
    case TypeKind::Float: return ValueKind::Float;
    case TypeKind::String: return ValueKind::String;
    case TypeKind::Tuple: return ValueKind::Tuple;
    case TypeKind::Record: return ValueKind::Record;
    case TypeKind::Union: return ValueKind::Union;
    case TypeKind::Function: return ValueKind::Function;
    case TypeKind::Handle: return ValueKind::Handle;
  }
  return ValueKind::Void;
}

bool is_truthy(const Value& value) {
  switch (kind_of(value)) {
    case ValueKind::Bool: return value.boolean;
    case ValueKind::Int: return value.integer != 0;
    case ValueKind::Float: return value.real != 0.0;
    default: return true;
  }
}

bool equal(const Value& a, const Value& b) {
  if (!same_type(a.type, b.type)) return false;
  switch (kind_of(a)) {
    case ValueKind::Void: return true;
    case ValueKind::Bool: return a.boolean == b.boolean;
    case ValueKind::Int: return a.integer == b.integer;
    case ValueKind::Float: return a.real == b.real;
    case ValueKind::String: return a.text == b.text;
    case ValueKind::Function:
    case ValueKind::Handle: return a.handle == b.handle;
    case ValueKind::Union:
      if (a.tag != b.tag || a.items.size() != b.items.size()) return false;
      break;
    case ValueKind::Tuple:
    case ValueKind::Record:
      if (a.items.size() != b.items.size()) return false;
      break;
  }
  for (size_t i = 0; i < a.items.size(); ++i) {
    if (!a.items[i] || !b.items[i]) {
      if (a.items[i] != b.items[i]) return false;
    } else if (!equal(*a.items[i], *b.items[i])) {
      return false;
    }
  }
  return true;
}

std::string print(const Value& value) {
  switch (kind_of(value)) {
    case ValueKind::Void: return "()";
    case ValueKind::Bool: return value.boolean ? "#t" : "#f";
    case ValueKind::Int: return std::to_string(value.integer);
    case ValueKind::Float: {
      std::ostringstream out;
      out.imbue(std::locale::classic());
      out.precision(std::numeric_limits<double>::max_digits10);
      out << value.real;
      std::string text = out.str();
      if (std::isfinite(value.real) && text.find_first_of(".eE") == std::string::npos)
        text += ".0";
      return text;
    }
    case ValueKind::String: return value.text;
    case ValueKind::Function: return "<function>";
    case ValueKind::Handle: return "<" + type_name(value.type) + ">";
    case ValueKind::Union: {
      std::string out = "<" + (value.type ? value.type->name : std::string("union"));
      out += ":" + std::to_string(value.tag);
      if (!value.items.empty() && value.items[0]) out += " " + print(*value.items[0]);
      return out + ">";
    }
    case ValueKind::Tuple: {
      std::string out = "(";
      for (size_t i = 0; i < value.items.size(); ++i) {
        if (i) out += " ";
        out += value.items[i] ? print(*value.items[i]) : "<null>";
      }
      return out + ")";
    }
    case ValueKind::Record: {
      std::string out = "{" + (value.type ? value.type->name : std::string("record"));
      for (size_t i = 0; i < value.items.size(); ++i) {
        const std::string label =
          value.type && i < value.type->labels.size() ? value.type->labels[i]
                                                      : std::to_string(i);
        out += " " + label + "=" + (value.items[i] ? print(*value.items[i]) : "<null>");
      }
      return out + "}";
    }
  }
  return "<invalid>";
}

} // namespace limestone::traceml::lang
