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

bool identifier(std::string_view name) {
  constexpr std::string_view initial = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_";
  constexpr std::string_view chars = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789";
  return !name.empty() && initial.find(name.front()) != initial.npos &&
         name.find_first_not_of(chars) == chars.npos;
}

bool reserved_d_name(std::string_view name) {
  static const std::set<std::string_view> keywords{
      "abstract", "alias", "align", "asm", "assert", "auto", "body", "bool", "break",
      "byte", "case", "cast", "catch", "cdouble", "cent", "cfloat", "char", "class",
      "const", "continue", "creal", "dchar", "debug", "default", "delegate", "delete",
      "deprecated", "do", "double", "else", "enum", "export", "extern", "false",
      "final", "finally", "float", "for", "foreach", "foreach_reverse", "function",
      "goto", "idouble", "if", "ifloat", "immutable", "import", "in", "inout", "int",
      "interface", "invariant", "ireal", "is", "lazy", "long", "macro", "mixin",
      "module", "new", "nothrow", "null", "out", "override", "package", "pragma",
      "private", "protected", "public", "pure", "real", "ref", "return", "scope",
      "shared", "short", "static", "struct", "super", "switch", "synchronized",
      "template", "this", "throw", "true", "try", "typedef", "typeid", "typeof",
      "ubyte", "ucent", "uint", "ulong", "union", "unittest", "ushort", "version",
      "void", "volatile", "wchar", "while", "with", "_"};
  return name.starts_with("__") || keywords.count(name);
}

std::string_view module_leaf(std::string_view name) {
  return name.substr(name.find_last_of('.') + 1);
}

bool valid_module(std::string_view name) {
  for (;;) {
    const auto dot = name.find('.');
    const auto part = name.substr(0, dot);
    if (!identifier(part) || reserved_d_name(part) || part == "object") return false;
    if (dot == name.npos) return true;
    name.remove_prefix(dot + 1);
  }
}

struct CType {
  std::string base;
  bool pointer = false;
  bool indirect = false;
  bool base_const = false;
  bool pointer_const = false;
};

CType parse_c_type(const std::string& spelling) {
  std::string tokens;
  for (char c : spelling) {
    if (c == '*') tokens += " * ";
    else tokens += c;
  }
  std::istringstream input(tokens);
  CType type;
  for (std::string word; input >> word;) {
    if (word == "const") {
      if (type.pointer) type.pointer_const = true;
      else type.base_const = true;
    } else if (word == "*") {
      type.indirect |= type.pointer;
      type.pointer = true;
    } else if (type.pointer) {
      throw std::runtime_error("unsupported D C ABI type: " + spelling);
    } else {
      if (!type.base.empty()) type.base += ' ';
      type.base += word;
    }
  }
  return type;
}

std::string canonical_spelling(const CType& type) {
  std::string result = type.base_const ? "const " + type.base : type.base;
  if (type.pointer) result += type.pointer_const ? " * const" : " *";
  return result;
}

const std::map<std::string, std::string> scalars{
    {"void", "void"}, {"bool", "bool"}, {"_Bool", "bool"},
    {"signed char", "byte"}, {"unsigned char", "ubyte"},
    {"short", "short"}, {"short int", "short"}, {"unsigned short", "ushort"},
    {"int", "int"}, {"signed", "int"}, {"signed int", "int"}, {"unsigned", "uint"},
    {"unsigned int", "uint"}, {"long", "c_long"}, {"long int", "c_long"},
    {"unsigned long", "c_ulong"}, {"long long", "long"}, {"unsigned long long", "ulong"},
    {"size_t", "size_t"}, {"ptrdiff_t", "ptrdiff_t"},
    {"float", "float"}, {"double", "double"},
    {"int8_t", "byte"}, {"uint8_t", "ubyte"}, {"int16_t", "short"}, {"uint16_t", "ushort"},
    {"int32_t", "int"}, {"uint32_t", "uint"}, {"int64_t", "long"}, {"uint64_t", "ulong"},
};

std::string lower_type(const std::map<std::string, Typedef>& types, const std::string& c,
                       const Options& overrides, bool returning) {
  const auto type = parse_c_type(c);
  auto mapping = types.find(c);
  if (mapping == types.end() && !type.indirect) mapping = types.find(canonical_spelling(type));
  if (mapping == types.end() && !type.indirect) {
    // Ignore top-level const; it does not change a C function's ABI.
    auto unqualified = type;
    if (type.pointer) unqualified.pointer_const = false;
    else unqualified.base_const = false;
    mapping = types.find(canonical_spelling(unqualified));
  }
  auto opts = mapping == types.end() ? Options{} : mapping->second.options;
  for (const auto& [key, value] : overrides) opts[key] = value;
  const auto ownership = option(opts, "ownership");
  const auto direction = option(opts, "direction");
  if (ownership == "out_string" || (!direction.empty() && direction != (returning ? "return" : "in")))
    throw std::runtime_error("D out-buffer or direction lowering is not supported: " + c);
  if (type.indirect) throw std::runtime_error("unsupported D C ABI type: " + c);
  if (mapping == types.end()) throw std::runtime_error("unmapped D type: " + c);
  if (!ownership.empty() && (!type.pointer || (ownership != "borrowed" && ownership != "opaque")))
    throw std::runtime_error("unsupported D ownership: " + ownership + " for " + c);

  const auto& native = mapping->second.native_type;
  const auto known = scalars.find(type.base);
  if (!type.pointer) {
    if (known != scalars.end() && native == known->second && (native != "void" || returning)) return native;
    // The Dogfooding status enum has an explicit integer map. For named C
    // typedefs, the manifest must supply the actual scalar representation.
    static const std::set<std::string> typedef_abi_types{
        "bool", "byte", "ubyte", "short", "ushort", "int", "uint", "long", "ulong",
        "size_t", "ptrdiff_t", "c_long", "c_ulong", "float", "double"};
    static const std::set<std::string> unsupported_builtins{
        "char", "__int128", "_Complex", "_Imaginary", "_Float16", "_Float32", "_Float64",
        "_Float128", "_Decimal32", "_Decimal64", "_Decimal128", "restrict", "volatile"};
    if (known == scalars.end() && identifier(type.base) && !unsupported_builtins.count(type.base) &&
        typedef_abi_types.count(native))
      return native;
  } else {
    const auto ptr = [&](const std::string& base) {
      return type.base_const ? "const(" + base + ")*" : base + '*';
    };
    if (type.base == "char" && (native == "string" || native == ptr("char"))) return ptr("char");
    if ((type.base == "unsigned char" || type.base == "uint8_t") &&
        (native == "ubyte[]" || native == ptr("ubyte"))) return ptr("ubyte");
    auto object = std::string_view(type.base);
    for (std::string_view tag : {"struct ", "union ", "enum "})
      if (object.starts_with(tag)) object.remove_prefix(tag.size());
    if (((identifier(object) && object != "volatile" && object != "restrict") || known != scalars.end()) &&
        (native == "opaque" || (type.base == "void" && (native == "void*" || native == ptr("void")))))
      return ptr("void");
    if (known != scalars.end() && native == ptr(known->second)) return native;
  }
  throw std::runtime_error("unsupported D native type mapping: " + c + " -> " + native);
}
} // namespace

std::string emit_d(const qamrpp::Manifest& manifest, const std::string& root) {
  detail::check_direct_link(manifest, "D");
  const auto& target = detail::require_target(manifest, "D");
  detail::check_c_abi(manifest, target);
  if (manifest.headers.empty()) throw std::runtime_error("D bindings require C headers for --emit-check");
  const auto types = detail::target_types(manifest, target, root);
  auto module = option(target.options, "module");
  if (module.empty()) module = manifest.name;
  if (!valid_module(module)) throw std::runtime_error("invalid D module name: " + module);

  std::set<std::string> symbols;
  for (const auto& function : manifest.functions) symbols.insert(function.name);

  std::ostringstream out;
  out << "// Generated by XBind as raw D C declarations.\n"
      << "// Before use, compile the companion --emit-check output as C++20 with the C headers.\n"
      << "// Link the C implementation separately. Explicit scalar typedef mappings must match its ABI.\n"
      << "// Strings, byte views and opaque handles are raw pointers: follow the C API's\n"
      << "// nullability, encoding, mutability, lifetime and ownership rules.\n"
      << "module " << module << ";\n\n"
      << "private import core.stdc.config : c_long, c_ulong;\n\n"
      << "extern(C) @system {\n";
  for (const auto& function : manifest.functions) {
    auto name = function.name;
    if (reserved_d_name(name) || name == "main" || name == "c_long" || name == "c_ulong" ||
        name == "ptrdiff_t" || name == "size_t" || name == module_leaf(module)) {
      do { name = "xbind_" + name; } while (symbols.count(name) || name == module_leaf(module));
      symbols.insert(name);
      out << "    pragma(mangle, \"" << function.name << "\")\n";
    }
    out << "    " << lower_type(types, function.returns, function.options, true) << ' ' << name << '(';
    for (size_t i = 0; i < function.params.size(); ++i) {
      const auto& param = function.params[i];
      if (i) out << ", ";
      out << lower_type(types, param.c_type, param.options, false) << " arg" << i;
    }
    out << ");\n";
  }
  out << "}\n";
  return out.str();
}
} // namespace xbind::codegen
