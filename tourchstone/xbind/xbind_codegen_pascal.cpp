#include "xbind_codegen.hpp"
#include "xbind_codegen_common.hpp"

#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace xbind::codegen {
namespace {
using detail::option;
using namespace qamrpp;

std::string lowercase(std::string value) {
  for (auto& ch : value)
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
  return value;
}

bool identifier(std::string_view value) {
  constexpr std::string_view initial = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_";
  constexpr std::string_view rest = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_0123456789";
  return !value.empty() && initial.find(value.front()) != initial.npos &&
         value.find_first_not_of(rest) == value.npos;
}

bool keyword(const std::string& name) {
  static const std::set<std::string> reserved{
      "absolute", "and", "array", "as", "asm", "begin", "bitpacked", "case", "class", "const",
      "constructor", "destructor", "dispinterface", "div", "do", "downto", "else", "end",
      "except", "exports", "file", "finalization", "finally", "for", "function", "generic",
      "goto", "if", "implementation", "in", "inherited", "initialization", "inline", "interface",
      "is", "label", "library", "mod", "nil", "not", "object", "of", "operator", "or", "out",
      "packed", "procedure", "program", "property", "raise", "record", "repeat", "resourcestring",
      "self", "set", "shl", "shr", "specialize", "string", "then", "threadvar", "to", "try",
      "type", "unit", "until", "uses", "var", "while", "with", "xor"};
  return reserved.count(name);
}

bool unit_scope(const std::string& name) {
  return name == "system" || name == "ctypes" || name == "objpas";
}

struct CType {
  std::string base;
  unsigned pointers = 0;
  bool pointee_const = false;
  bool pointer_const = false;
};

CType parse_c_type(const std::string& spelling) {
  std::string separated;
  for (char ch : spelling) {
    if (ch == '*') separated += " * ";
    else separated += ch;
  }
  std::istringstream input(separated);
  CType result;
  for (std::string token; input >> token;) {
    if (token == "*") {
      ++result.pointers;
    } else if (token == "const") {
      if (result.pointers) result.pointer_const = true;
      else result.pointee_const = true;
    } else if (!result.pointers) {
      if (!result.base.empty()) result.base += ' ';
      result.base += token;
    } else {
      throw std::runtime_error("unsupported Pascal C type: " + spelling);
    }
  }
  return result;
}

std::string canonical_spelling(const CType& type) {
  std::string result = type.pointee_const ? "const " + type.base : type.base;
  for (unsigned i = 0; i < type.pointers; ++i) result += " *";
  if (type.pointer_const) result += " const";
  return result;
}

// For known C types, a typedef override may use a spelling for the same ABI
// type but cannot change the type passed to the C routine.
const std::map<std::string, std::string> scalars{
    {"_Bool", "System.Boolean"}, {"bool", "System.Boolean"},
    {"char", "ctypes.cchar"}, {"signed char", "ctypes.cschar"}, {"unsigned char", "ctypes.cuchar"},
    {"short", "ctypes.cshort"}, {"short int", "ctypes.cshort"}, {"unsigned short", "ctypes.cushort"},
    {"int", "ctypes.cint"}, {"signed", "ctypes.cint"}, {"signed int", "ctypes.cint"},
    {"unsigned", "ctypes.cuint"}, {"unsigned int", "ctypes.cuint"},
    {"long", "ctypes.clong"}, {"long int", "ctypes.clong"}, {"unsigned long", "ctypes.culong"},
    {"long long", "ctypes.clonglong"}, {"unsigned long long", "ctypes.culonglong"},
    {"size_t", "ctypes.csize_t"}, {"ptrdiff_t", "System.PtrInt"},
    {"intptr_t", "System.PtrInt"}, {"uintptr_t", "System.PtrUInt"},
    {"float", "ctypes.cfloat"}, {"double", "ctypes.cdouble"},
    {"int8_t", "ctypes.cint8"}, {"uint8_t", "ctypes.cuint8"},
    {"int16_t", "ctypes.cint16"}, {"uint16_t", "ctypes.cuint16"},
    {"int32_t", "ctypes.cint32"}, {"uint32_t", "ctypes.cuint32"},
    {"int64_t", "ctypes.cint64"}, {"uint64_t", "ctypes.cuint64"},
};

std::string native_scalar(const std::string& native) {
  if (native == "int") return "ctypes.cint";
  if (native == "bool") return "System.Boolean";
  for (const auto& [c, pascal] : scalars) {
    const auto full = lowercase(pascal);
    if (native == full || native == full.substr(full.find('.') + 1)) return pascal;
  }
  return {};
}

bool object_type(std::string_view base) {
  for (std::string_view tag : {"struct ", "union ", "enum "})
    if (base.starts_with(tag)) return identifier(base.substr(tag.size()));
  return (identifier(base) && base != "volatile" && base != "restrict" && base != "const") ||
         scalars.count(std::string(base));
}

bool scalar_typedef(const std::string& base) {
  static const std::set<std::string> unsupported{
      "const", "void", "volatile", "restrict", "_Complex", "_Imaginary",
      "_Float16", "_Float32", "_Float64", "_Float128", "__int128",
      "_Decimal32", "_Decimal64", "_Decimal128"};
  return identifier(base) && !unsupported.count(base);
}

std::string lower(const std::map<std::string, Typedef>& types, const std::string& c,
                  const Options& overrides, bool returning) {
  auto type = parse_c_type(c);
  auto entry = types.find(c);
  if (entry == types.end()) entry = types.find(canonical_spelling(type));
  if (entry == types.end()) {
    // Top-level const does not affect a C function's calling sequence.
    if (type.pointers == 0) type.pointee_const = false;
    else type.pointer_const = false;
    entry = types.find(canonical_spelling(type));
  }
  if (entry == types.end()) throw std::runtime_error("unmapped Pascal type: " + c);

  auto opts = entry->second.options;
  for (const auto& [key, value] : overrides) opts[key] = value;
  const auto direction = option(opts, "direction");
  const auto ownership = option(opts, "ownership");
  if (ownership == "out_string" || (!direction.empty() && direction != (returning ? "return" : "in")))
    throw std::runtime_error("Pascal out-buffer or direction lowering is not supported: " + c);
  if (!ownership.empty() && ownership != "borrowed" && ownership != "opaque")
    throw std::runtime_error("unsupported Pascal ownership: " + ownership + " for " + c);

  const auto native = lowercase(entry->second.native_type);
  if (type.pointers == 0) {
    if (!ownership.empty() || option(opts, "nullable") == "true")
      throw std::runtime_error("Pascal ownership and nullability require a pointer: " + c);
    if (type.base == "void" && native == "void" && returning) return {};
    const auto mapped = native_scalar(native);
    const auto expected = scalars.find(type.base);
    if (!mapped.empty() && (expected == scalars.end() ? scalar_typedef(type.base) : mapped == expected->second))
      return mapped;
  } else if (type.pointers == 1 && object_type(type.base)) {
    if (type.base == "char" && (native == "string" || native == "pansichar" || native == "system.pansichar" ||
                               native == "pchar" || native == "system.pchar"))
      return "System.PAnsiChar";
    if ((type.base == "unsigned char" || type.base == "uint8_t") &&
        (native == "pbyte" || native == "system.pbyte"))
      return "System.PByte";
    if (native == "opaque" || native == "pointer" || native == "system.pointer")
      return "System.Pointer";
  }
  throw std::runtime_error("unsupported Pascal native type mapping: " + c + " -> " + entry->second.native_type);
}
} // namespace

std::string emit_pascal(const qamrpp::Manifest& manifest, const std::string& root) {
  detail::check_direct_link(manifest, "Pascal");
  const auto& target = detail::require_target(manifest, "Pascal");
  detail::check_c_abi(manifest, target);
  if (manifest.headers.empty())
    throw std::runtime_error("Pascal bindings require C headers for --emit-check");
  const auto types = detail::target_types(manifest, target, root);
  auto unit = option(target.options, "unit");
  if (unit.empty()) unit = manifest.name;
  unit = lowercase(unit);
  if (!identifier(unit) || unit == "_" || unit.size() > 127 || keyword(unit) || unit_scope(unit))
    throw std::runtime_error("invalid Pascal unit identifier: " + unit);

  std::set<std::string> names;
  for (const auto& fn : manifest.functions) {
    if (fn.name.size() > 127) throw std::runtime_error("Pascal function identifier is too long: " + fn.name);
    if (!names.insert(lowercase(fn.name)).second)
      throw std::runtime_error("duplicate Pascal function identifier (case-insensitive): " + fn.name);
  }

  std::ostringstream out;
  out << "// Generated by XBind as a Free Pascal unit. Save as " << unit << ".pas.\n"
      << "// Before use, compile the companion --emit-check output as C++20 with the C headers.\n"
      << "// Link the C implementation separately. Explicit scalar typedef mappings must match its ABI.\n"
      << "// Strings, buffers and unmanaged handles are raw pointers: obey the C API's\n"
      << "// nullability, encoding, mutability, lifetime and ownership requirements.\n"
      << "unit " << unit << ";\n\n{$mode delphi}{$H+}\n\ninterface\n\nuses ctypes;\n";
  for (const auto& fn : manifest.functions) {
    auto name = lowercase(fn.name);
    if (name == unit || unit_scope(name) || name == "_") {
      do {
        name = "xbind_" + name;
        if (name.size() > 127) throw std::runtime_error("Pascal function alias is too long: " + fn.name);
      } while (names.count(name) || name == unit);
      names.insert(name);
    }
    if (keyword(name)) name = '&' + name;
    const auto result = lower(types, fn.returns, fn.options, true);
    out << '\n' << (result.empty() ? "procedure " : "function ") << name;
    if (!fn.params.empty()) {
      out << '(';
      for (size_t j = 0; j < fn.params.size(); ++j) {
        const auto& param = fn.params[j];
        if (j) out << "; ";
        out << "arg" << j << ": " << lower(types, param.c_type, param.options, false);
      }
      out << ')';
    }
    if (!result.empty()) out << ": " << result;
    out << "; cdecl; external name '" << fn.name << "';\n";
  }
  out << "\nimplementation\n\nend.\n";
  return out.str();
}
} // namespace xbind::codegen
