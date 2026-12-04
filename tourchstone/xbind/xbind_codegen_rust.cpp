#include "xbind_codegen.hpp"
#include "xbind_codegen_common.hpp"

#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace xbind::codegen {
namespace {
using detail::option;

bool identifier(std::string_view name) {
  constexpr std::string_view letters = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_";
  return !name.empty() && letters.find(name.front()) != std::string_view::npos &&
         name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789") ==
             std::string_view::npos;
}

bool cannot_use_raw(std::string_view name) {
  return name == "_" || name == "self" || name == "Self" || name == "super" || name == "crate";
}

bool rust_keyword(std::string_view name) {
  static const std::set<std::string_view> keywords{
      "abstract", "as", "async", "await", "become", "box", "break", "const", "continue", "crate",
      "do", "dyn", "else", "enum", "extern", "false", "final", "fn", "for", "gen", "if", "impl",
      "in", "let", "loop", "macro", "match", "mod", "move", "mut", "override", "priv", "pub",
      "ref", "return", "self", "Self", "static", "struct", "super", "trait", "true", "try",
      "type", "typeof", "unsafe", "unsized", "use", "virtual", "where", "while", "yield"};
  return keywords.count(name) != 0;
}

std::string rust_identifier(const std::string& name, const std::set<std::string>& used) {
  if (!cannot_use_raw(name)) return rust_keyword(name) ? "r#" + name : name;
  auto alias = "xbind_" + name;
  while (used.count(alias)) alias = "xbind_" + alias;
  return alias;
}

struct Scalar {
  std::string_view rust;
  std::string_view map_name;
};

const std::map<std::string_view, Scalar> scalars{
    {"void", {"::core::ffi::c_void", "()"}},
    {"bool", {"bool", "bool"}},
    {"_Bool", {"bool", "bool"}},
    {"char", {"::core::ffi::c_char", "c_char"}},
    {"signed char", {"::core::ffi::c_schar", "i8"}},
    {"unsigned char", {"::core::ffi::c_uchar", "u8"}},
    {"short", {"::core::ffi::c_short", "c_short"}},
    {"unsigned short", {"::core::ffi::c_ushort", "c_ushort"}},
    {"int", {"::core::ffi::c_int", "i32"}},
    {"unsigned int", {"::core::ffi::c_uint", "u32"}},
    {"long", {"::core::ffi::c_long", "c_long"}},
    {"unsigned long", {"::core::ffi::c_ulong", "c_ulong"}},
    {"long long", {"::core::ffi::c_longlong", "c_longlong"}},
    {"unsigned long long", {"::core::ffi::c_ulonglong", "c_ulonglong"}},
    {"size_t", {"usize", "usize"}},
    {"float", {"f32", "f32"}},
    {"double", {"f64", "f64"}},
    {"int8_t", {"i8", "i8"}},
    {"uint8_t", {"u8", "u8"}},
    {"int16_t", {"i16", "i16"}},
    {"uint16_t", {"u16", "u16"}},
    {"int32_t", {"i32", "i32"}},
    {"uint32_t", {"u32", "u32"}},
    {"int64_t", {"i64", "i64"}},
    {"uint64_t", {"u64", "u64"}},
};

struct CType {
  std::string base;
  // Const qualification at each level, starting with the base type.
  std::vector<bool> qualifiers{false};
};

CType parse_c_type(std::string_view spelling) {
  std::string tokens;
  for (char c : spelling) {
    if (c == '*') tokens += " * ";
    else tokens += c;
  }
  CType type;
  std::istringstream words(tokens);
  for (std::string word; words >> word;) {
    if (word == "*") type.qualifiers.push_back(false);
    else if (word == "const") type.qualifiers.back() = true;
    else if (type.qualifiers.size() == 1) {
      if (!type.base.empty()) type.base += ' ';
      type.base += word;
    } else {
      throw std::runtime_error("unsupported Rust C type: " + std::string(spelling));
    }
  }
  return type;
}

std::string canonical_spelling(const CType& type) {
  std::string result = type.qualifiers.front() ? "const " + type.base : type.base;
  for (size_t i = 1; i < type.qualifiers.size(); ++i)
    result += type.qualifiers[i] ? " * const" : " *";
  return result;
}

bool ffi_spelling(std::string_view native, std::string_view rust) {
  if (native == rust) return true;
  constexpr std::string_view prefix = "::core::ffi::";
  if (!rust.starts_with(prefix)) return false;
  auto suffix = rust.substr(prefix.size());
  if (native.starts_with("::")) native.remove_prefix(2);
  for (std::string_view qualifier : {"core::ffi::", "std::ffi::"}) {
    if (native.starts_with(qualifier)) {
      native.remove_prefix(qualifier.size());
      break;
    }
  }
  return native == suffix;
}

bool opaque_object_name(std::string_view name) {
  for (std::string_view tag : {"struct ", "union ", "enum "})
    if (name.starts_with(tag)) return identifier(name.substr(tag.size()));
  return identifier(name) && name != "volatile" && name != "restrict";
}

std::string lower_type(const std::string& c, const std::map<std::string, qamrpp::Typedef>& types,
                       bool returning) {
  const auto type = parse_c_type(c);
  auto map = types.find(c);
  if (map == types.end()) map = types.find(canonical_spelling(type));
  if (map == types.end()) throw std::runtime_error("unmapped Rust type: " + c);
  const auto& native = map->second.native_type;

  const auto scalar = scalars.find(type.base);
  const size_t pointers = type.qualifiers.size() - 1;
  if (scalar == scalars.end() &&
      !(pointers == 1 && native == "opaque" && opaque_object_name(type.base)))
    throw std::runtime_error("unsupported Rust C ABI type: " + c);

  if (pointers == 0) {
    if (type.base == "void" && returning && (native == "()" || native == "void"))
      return "()";
    if (type.base != "void" &&
        (native == scalar->second.map_name || ffi_spelling(native, scalar->second.rust) ||
         (type.base == "int" && native == "int")))
      return std::string(scalar->second.rust);
  } else {
    const std::string_view base =
        scalar == scalars.end() ? "::core::ffi::c_void" : scalar->second.rust;
    std::string rust;
    std::string_view mapped_base = native;
    for (size_t i = pointers; i > 0; --i) {
      const std::string_view prefix = type.qualifiers[i - 1] ? "*const " : "*mut ";
      rust += prefix;
      if (mapped_base.starts_with(prefix)) mapped_base.remove_prefix(prefix.size());
      else mapped_base = {};
    }
    // The string/slice defaults describe intended use. Keep the actual C
    // pointers: an extern declaration cannot manufacture Rust references.
    const bool char_string = pointers == 1 && type.base == "char" &&
        (native == "string" || (native == "&str" && type.qualifiers.front()) ||
         (native == "String" && !type.qualifiers.front()));
    const bool byte_slice = pointers == 1 && type.base == "unsigned char" &&
        native == "&[u8]" && type.qualifiers.front();
    if (ffi_spelling(mapped_base, base) || char_string || byte_slice ||
        (native == "opaque" && pointers == 1))
      return rust + std::string(base);
  }
  throw std::runtime_error("unsupported Rust native type mapping: " + c + " -> " + native);
}

} // namespace

std::string emit_rust(const qamrpp::Manifest& manifest, const std::string& root) {
  detail::check_direct_link(manifest, "Rust");
  const auto& target = detail::require_target(manifest, "Rust");
  detail::check_c_abi(manifest, target);
  if (manifest.headers.empty())
    throw std::runtime_error("Rust bindings require C headers for --emit-check");
  const auto types = detail::target_types(manifest, target, root);
  auto crate = option(target.options, "crate");
  if (crate.empty()) crate = manifest.name;
  if (!identifier(crate) || cannot_use_raw(crate) || rust_keyword(crate))
    throw std::runtime_error("invalid Rust crate identifier: " + crate);

  std::set<std::string> symbols;
  for (const auto& function : manifest.functions) symbols.insert(function.name);

  std::ostringstream out;
  out << "// Generated by XBind as a Rust crate root.\n"
      << "// Before use, compile the companion --emit-check output as C++20 with the C headers.\n"
      << "// Link the C implementation separately. These unsafe declarations leave nullability,\n"
      << "// lifetime, encoding and ownership checks to the caller. C allocations must be freed\n"
      << "// by the C API that owns them. An opaque mapping requires a C object pointer.\n"
      << "// DomRustBind can adapt caller-validated byte views.\n"
      << "#![crate_name = \"" << crate << "\"]\n"
      << "#![allow(non_snake_case)]\n\n"
      << "unsafe extern \"C\" {\n";
  for (const auto& function : manifest.functions) {
    const auto name = rust_identifier(function.name, symbols);
    if (cannot_use_raw(function.name))
      out << "    #[link_name = \"" << function.name << "\"]\n";
    out << "    pub fn " << name << '(';
    std::set<std::string> params;
    for (const auto& param : function.params) params.insert(param.name);
    for (size_t i = 0; i < function.params.size(); ++i) {
      const auto& param = function.params[i];
      if (i) out << ", ";
      out << rust_identifier(param.name, params) << ": " << lower_type(param.c_type, types, false);
    }
    const auto result = lower_type(function.returns, types, true);
    out << ')';
    if (result != "()") out << " -> " << result;
    out << ";\n";
  }
  out << "}\n";
  return out.str();
}
} // namespace xbind::codegen
