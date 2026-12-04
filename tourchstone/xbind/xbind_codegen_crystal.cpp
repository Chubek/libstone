#include "xbind_codegen.hpp"
#include "xbind_codegen_common.hpp"

#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace xbind::codegen {
namespace {
constexpr std::string_view identifier_chars =
    "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789";

bool uppercase(char c) { return c >= 'A' && c <= 'Z'; }

bool identifier(std::string_view name) {
  return !name.empty() && !(name.front() >= '0' && name.front() <= '9') &&
         name.find_first_not_of(identifier_chars) == name.npos;
}

std::string default_lib_name(std::string_view library) {
  std::string name = "Lib";
  bool capitalize = true;
  for (char c : library) {
    if (c == '_' || c == '-') {
      capitalize = true;
      continue;
    }
    if (capitalize && c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    name += c;
    capitalize = false;
  }
  return capitalize && name == "Lib" ? std::string{} : name;
}

bool needs_function_alias(const std::string& name) {
  static const std::set<std::string_view> keywords{
      "abstract", "alias", "alignof", "annotation", "as", "asm", "begin", "break",
      "case", "class", "def", "do", "else", "elsif", "end", "ensure", "enum",
      "extend", "false", "for", "fun", "if", "in", "include", "instance_alignof",
      "instance_sizeof", "lib", "macro", "module", "next", "nil", "of", "offsetof",
      "out", "pointerof", "private", "protected", "require", "rescue", "return",
      "select", "self", "sizeof", "struct", "super", "then", "true", "type",
      "typeof", "uninitialized", "union", "unless", "until", "verbatim", "when",
      "while", "with", "yield"};
  return uppercase(name.front()) || name == "_" || name.starts_with("__") ||
         keywords.count(name) != 0;
}

struct Scalar {
  std::string_view ffi_type;
  std::string_view native_alias;
};

const std::map<std::string_view, Scalar> scalars{
    {"void", {"Void", "void"}},
    {"bool", {"Bool", "bool"}},
    {"_Bool", {"Bool", "bool"}},
    {"char", {"LibC::Char", "UInt8"}},
    {"signed char", {"LibC::SChar", "Int8"}},
    {"unsigned char", {"LibC::UChar", "UInt8"}},
    {"short", {"LibC::Short", "Int16"}},
    {"unsigned short", {"LibC::UShort", "UInt16"}},
    {"int", {"LibC::Int", "Int32"}},
    {"unsigned int", {"LibC::UInt", "UInt32"}},
    {"long", {"LibC::Long", ""}},
    {"unsigned long", {"LibC::ULong", ""}},
    {"long long", {"LibC::LongLong", "Int64"}},
    {"unsigned long long", {"LibC::ULongLong", "UInt64"}},
    {"size_t", {"LibC::SizeT", "size_t"}},
    {"float", {"LibC::Float", "Float32"}},
    {"double", {"LibC::Double", "Float64"}},
    {"int8_t", {"Int8", ""}},
    {"uint8_t", {"UInt8", ""}},
    {"int16_t", {"Int16", ""}},
    {"uint16_t", {"UInt16", ""}},
    {"int32_t", {"Int32", ""}},
    {"uint32_t", {"UInt32", ""}},
    {"int64_t", {"Int64", ""}},
    {"uint64_t", {"UInt64", ""}},
};

struct CType {
  std::string base;
  size_t depth = 0;
  std::string canonical;
};

CType parse_c_type(const std::string& spelling) {
  std::string tokens;
  for (char c : spelling) {
    if (c == '*') tokens += " * ";
    else tokens += c;
  }
  CType type;
  bool base_const = false;
  std::istringstream input(tokens);
  for (std::string word; input >> word;) {
    if (word == "*") {
      ++type.depth;
      type.canonical += " *";
    } else if (word == "const") {
      if (type.depth > 0) type.canonical += " const";
      else base_const = true;
    } else {
      if (type.depth > 0)
        throw std::runtime_error("unsupported Crystal C ABI type: " + spelling);
      if (!type.base.empty()) type.base += ' ';
      type.base += word;
    }
  }
  type.canonical.insert(0, base_const ? "const " + type.base : type.base);
  return type;
}

std::string_view native_base(std::string_view type, size_t depth) {
  if (type.starts_with("::")) type.remove_prefix(2);
  for (size_t i = 0; i < depth; ++i) {
    if (type.ends_with('*')) type.remove_suffix(1);
    else if (type.starts_with("Pointer(") && type.ends_with(')')) {
      type.remove_prefix(8);
      type.remove_suffix(1);
    } else return {};
  }
  if (type.starts_with("::")) type.remove_prefix(2);
  return type;
}

bool opaque_object_name(std::string_view name) {
  for (std::string_view tag : {"struct ", "union ", "enum "}) {
    if (name.starts_with(tag)) {
      name.remove_prefix(tag.size());
      break;
    }
  }
  return identifier(name) && name != "volatile" && name != "restrict";
}

std::string lower_type(const std::map<std::string, qamrpp::Typedef>& types, const std::string& c,
                       bool returning) {
  const auto type = parse_c_type(c);
  auto mapping = types.find(c);
  if (mapping == types.end()) mapping = types.find(type.canonical);
  if (mapping == types.end()) throw std::runtime_error("unmapped Crystal type: " + c);
  const auto& native = mapping->second.native_type;
  const auto mapped = native_base(native, type.depth);
  const bool opaque = type.depth == 1 && (native == "opaque" || mapped == "Void");
  const auto scalar = scalars.find(type.base);
  if (scalar == scalars.end()) {
    if (opaque && opaque_object_name(type.base)) return "::Void*";
    throw std::runtime_error("unsupported Crystal C ABI type: " + c);
  }
  // LibC::Char is always UInt8. Plain C char has target-dependent signedness,
  // so only expose it behind pointers and use it as a byte, never as a scalar.
  if (type.depth == 0 && (type.base == "char" || (type.base == "void" && !returning)))
    throw std::runtime_error("unsupported Crystal C ABI type: " + c);

  const auto& [ffi, alias] = scalar->second;
  const bool string = type.depth == 1 && type.base == "char" &&
                      (native == "String" || native == "string");
  const bool bytes = type.depth == 1 && type.base == "unsigned char" &&
                     (native == "Bytes" || native == "Slice(UInt8)");
  if (opaque) return "::Void*";
  if (mapped == ffi || (!alias.empty() && mapped == alias) || string || bytes ||
      (type.depth == 0 && type.base == "int" && native == "int"))
    return "::" + std::string(ffi) + std::string(type.depth, '*');
  throw std::runtime_error("unsupported Crystal native type mapping: " + c + " -> " + native);
}
} // namespace

std::string emit_crystal(const qamrpp::Manifest& manifest, const std::string& root) {
  detail::check_direct_link(manifest, "Crystal");
  const auto& target = detail::require_target(manifest, "Crystal");
  detail::check_c_abi(manifest, target);
  if (manifest.headers.empty())
    throw std::runtime_error("Crystal bindings require C headers for --emit-check");
  const auto types = detail::target_types(manifest, target, root);
  auto lib = detail::option(target.options, "lib");
  if (lib.empty()) lib = default_lib_name(manifest.name);
  if (!identifier(lib) || !uppercase(lib.front()) || lib == "LibC")
    throw std::runtime_error("invalid Crystal lib constant: " + lib);

  std::set<std::string> symbols;
  for (const auto& function : manifest.functions) {
    if (!identifier(function.name))
      throw std::runtime_error("invalid C identifier for Crystal binding: " + function.name);
    symbols.insert(function.name);
  }

  std::ostringstream out;
  out << "# Generated by XBind as raw Crystal C declarations.\n"
      << "# Before use, compile the companion --emit-check output as C++20 with the C headers.\n"
      << "# Link the C implementation separately. Pointers do not encode C const, nullability,\n"
      << "# or ownership; honor the C API's lifetime and mutation rules.\n"
      << "lib " << lib << '\n';
  for (const auto& function : manifest.functions) {
    out << "  fun ";
    if (needs_function_alias(function.name)) {
      auto alias = "xbind_" + function.name;
      while (symbols.count(alias)) alias = "xbind_" + alias;
      symbols.insert(alias);
      out << alias << " = \"" << function.name << '"';
    } else {
      out << function.name;
    }
    out << '(';
    for (size_t i = 0; i < function.params.size(); ++i) {
      if (i) out << ", ";
      out << 'p' << i << " : " << lower_type(types, function.params[i].c_type, false);
    }
    out << ") : " << lower_type(types, function.returns, true) << '\n';
  }
  out << "end\n";
  return out.str();
}
} // namespace xbind::codegen
