#include "xbind_codegen.hpp"
#include "xbind_codegen_common.hpp"

#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace xbind::codegen {
namespace {
using namespace qamrpp;
using detail::option;

enum class Kind { Void, Integer, Float, Bool, String, Pointer };

struct Type {
  Kind kind;
  std::string native;
  bool nullable = false;
  bool require_nonnull = false;
};

struct Binding {
  std::string name;
  Type result;
  std::vector<Type> params;
};

constexpr std::string_view letters = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
constexpr std::string_view identifier_chars =
    "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_";

bool valid_package(const std::string& name) {
  static const std::set<std::string> reserved{
      "_", "main", "break", "default", "func", "interface", "select", "case", "defer",
      "go", "map", "struct", "chan", "else", "goto", "package", "switch", "const",
      "fallthrough", "if", "range", "type", "continue", "for", "import", "return", "var"};
  return !name.empty() && (letters.find(name[0]) != letters.npos || name[0] == '_') &&
         name.find_first_not_of(identifier_chars) == name.npos && !reserved.count(name);
}

std::string export_name(const std::string& name) {
  std::string result;
  bool capitalize = true;
  for (char c : name) {
    if (c == '_') {
      capitalize = true;
      continue;
    }
    if (capitalize && c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    result += c;
    capitalize = false;
  }
  if (result.empty() || result[0] < 'A' || result[0] > 'Z' || result == "C")
    throw std::runtime_error("cannot derive an exported Go name for " + name);
  return result;
}

std::string c_spelling(std::string type) {
  for (auto& c : type)
    if (c == '\n' || c == '\r' || c == '\t' || c == '\f' || c == '\v') c = ' ';
  return type;
}

bool scalar(Kind kind) {
  return kind == Kind::Integer || kind == Kind::Float || kind == Kind::Bool;
}

Type lower(const std::map<std::string, Typedef>& types, const std::string& c,
           const Options& overrides, bool returning) {
  const auto it = types.find(c);
  if (it == types.end()) throw std::runtime_error("unmapped Go type: " + c);
  auto opts = it->second.options;
  for (const auto& [key, value] : overrides) opts[key] = value;

  const auto ownership = option(opts, "ownership");
  const auto direction = option(opts, "direction");
  const auto nullable = option(opts, "nullable");
  if (ownership == "out_string" || (!direction.empty() && direction != (returning ? "return" : "in")))
    throw std::runtime_error("Go out-buffer or direction lowering is not supported: " + c);

  static const std::map<std::string, Kind> native_types{
      {"void", Kind::Void}, {"bool", Kind::Bool}, {"int", Kind::Integer},
      {"int8", Kind::Integer}, {"int16", Kind::Integer}, {"int32", Kind::Integer},
      {"int64", Kind::Integer}, {"uint", Kind::Integer}, {"uint8", Kind::Integer},
      {"uint16", Kind::Integer}, {"uint32", Kind::Integer}, {"uint64", Kind::Integer},
      {"uintptr", Kind::Integer}, {"float32", Kind::Float}, {"float64", Kind::Float},
      {"string", Kind::String}, {"opaque", Kind::Pointer}, {"unsafe.Pointer", Kind::Pointer}};
  const auto& native = it->second.native_type;
  if (native == "[]byte")
    throw std::runtime_error("Go byte slices require a pointer-length contract: " + c);
  const auto category = native_types.find(native);
  if (category == native_types.end()) throw std::runtime_error("unsupported Go native type: " + native);

  const auto kind = category->second;
  const auto first_star = c.find('*');
  if (kind == Kind::Void && (c != "void" || !returning))
    throw std::runtime_error("Go void mapping requires a void return: " + c);
  if (kind == Kind::String &&
      (ownership != "borrowed" || (c != "const char *" && !(returning && c == "char *"))))
    throw std::runtime_error("Go strings require borrowed const char * input or borrowed char pointer output: " + c);
  if (kind == Kind::Pointer && (first_star == c.npos || c.find('*', first_star + 1) != c.npos ||
                                (ownership != "borrowed" && ownership != "opaque")))
    throw std::runtime_error("Go opaque mapping requires a borrowed or unmanaged single pointer: " + c);
  if ((kind == Kind::Void || scalar(kind)) &&
      (!ownership.empty() || nullable == "true" || (scalar(kind) && (first_star != c.npos || c == "void"))))
    throw std::runtime_error("incompatible Go scalar or void mapping: " + c);

  if (kind == Kind::String) {
    const auto encoding = option(opts, "encoding");
    if (!encoding.empty() && encoding != "utf8" && encoding != "utf-8")
      throw std::runtime_error("unsupported Go string encoding: " + encoding);
    return {kind, nullable == "true" ? "*string" : "string", nullable == "true", nullable != "true"};
  }
  // An unannotated opaque return may be NULL (for example a failed lookup).
  if (kind == Kind::Pointer)
    return {kind, "unsafe.Pointer", nullable == "true", returning ? nullable == "false" : nullable != "true"};
  return {kind, native};
}

std::string bridge_type(const Type& type, const std::string& c, const std::map<std::string, std::string>& aliases) {
  if (scalar(type.kind)) return aliases.at(c);
  if (type.kind == Kind::String) return "char *";
  if (type.kind == Kind::Pointer) return "void *";
  return "void";
}

void emit_signature(std::ostream& out, const Function& f) {
  out << "// _Static_assert(_Generic(&" << f.name << ", " << c_spelling(f.returns) << " (*)(";
  if (f.params.empty()) out << "void";
  for (size_t j = 0; j < f.params.size(); ++j) {
    if (j) out << ", ";
    out << c_spelling(f.params[j].c_type);
  }
  out << "): 1, default: 0), \"XBind signature mismatch: " << f.name << "\");\n";
}

void emit_bridge(std::ostream& out, const Function& f, const Binding& binding,
                 const std::string& wrapper, const std::map<std::string, std::string>& aliases) {
  emit_signature(out, f);
  const auto result = bridge_type(binding.result, f.returns, aliases);
  out << "// static inline " << result << ' ' << wrapper << '(';
  if (f.params.empty()) out << "void";
  for (size_t j = 0; j < f.params.size(); ++j) {
    if (j) out << ", ";
    out << bridge_type(binding.params[j], f.params[j].c_type, aliases) << " p" << j;
  }
  out << ") {\n//   ";
  if (binding.result.kind != Kind::Void) out << "return ";
  if (binding.result.kind == Kind::String || binding.result.kind == Kind::Pointer)
    out << '(' << result << ')';
  out << '(' << f.name << ")(";
  for (size_t j = 0; j < f.params.size(); ++j) {
    if (j) out << ", ";
    if (binding.params[j].kind == Kind::Pointer) out << '(' << c_spelling(f.params[j].c_type) << ')';
    out << 'p' << j;
  }
  out << ");\n// }\n";
}

const char* conversion(Kind kind) {
  return kind == Kind::Float ? "xbindGoFloat" : "xbindGoInteger";
}

void emit_go_wrapper(std::ostream& out, const Function& f, const Binding& binding,
                     const std::string& wrapper, const std::map<std::string, std::string>& aliases) {
  out << "\n// " << binding.name << " calls the C function " << f.name << ".\n"
      << "func " << binding.name << '(';
  for (size_t j = 0; j < binding.params.size(); ++j) {
    if (j) out << ", ";
    out << 'p' << j << ' ' << binding.params[j].native;
  }
  out << ')';
  if (binding.result.kind != Kind::Void) out << ' ' << binding.result.native;
  out << " {\n";
  for (size_t j = 0; j < binding.params.size(); ++j) {
    const auto& type = binding.params[j];
    if (type.kind == Kind::String) {
      if (type.nullable) {
        out << "\tvar c" << j << " *C.char\n\tif p" << j << " != nil {\n"
            << "\t\tc" << j << " = xbindGoCString(*p" << j << ")\n"
            << "\t\tdefer C.free(unsafe.Pointer(c" << j << "))\n\t}\n";
      } else {
        out << "\tc" << j << " := xbindGoCString(p" << j << ")\n"
            << "\tdefer C.free(unsafe.Pointer(c" << j << "))\n";
      }
    } else if (type.kind == Kind::Pointer && type.require_nonnull) {
      out << "\tif p" << j << " == nil {\n\t\tpanic(\"xbind: " << binding.name << " requires a non-nil "
          << f.params[j].name << "\")\n\t}\n";
    }
  }
  const auto& result = binding.result;
  out << '\t';
  if (result.kind != Kind::Void) out << "result := ";
  out << "C." << wrapper << '(';
  for (size_t j = 0; j < binding.params.size(); ++j) {
    if (j) out << ", ";
    const auto kind = binding.params[j].kind;
    if (kind == Kind::String) {
      out << 'c' << j;
    } else if (kind == Kind::Pointer) {
      out << 'p' << j;
    } else {
      const auto cast = "C." + aliases.at(f.params[j].c_type);
      if (kind == Kind::Bool) out << cast << "(p" << j << ')';
      else out << conversion(kind) << '[' << cast << "](p" << j << ')';
    }
  }
  out << ")\n";
  if (result.require_nonnull)
    out << "\tif result == nil {\n\t\tpanic(\"xbind: " << binding.name << " returned NULL\")\n\t}\n";
  switch (result.kind) {
  case Kind::String:
    if (result.nullable)
      out << "\tif result == nil {\n\t\treturn nil\n\t}\n"
          << "\tvalue := C.GoString(result)\n\treturn &value\n";
    else
      out << "\treturn C.GoString(result)\n";
    break;
  case Kind::Pointer: out << "\treturn result\n"; break;
  case Kind::Bool: out << "\treturn bool(result)\n"; break;
  case Kind::Integer:
  case Kind::Float: out << "\treturn " << conversion(result.kind) << '[' << result.native << "](result)\n"; break;
  case Kind::Void: break;
  }
  out << "}\n";
}
} // namespace

std::string emit_go(const qamrpp::Manifest& m, const std::string& root) {
  detail::check_direct_link(m, "Go");
  const auto& target = detail::require_target(m, "Go");
  detail::check_c_abi(m, target);
  if (m.headers.empty())
    throw std::runtime_error("Go bindings require C headers for signature checks");
  const auto types = detail::target_types(m, target, root);
  auto package = option(target.options, "package");
  if (package.empty()) package = m.name;
  if (!valid_package(package)) throw std::runtime_error("invalid Go library package: " + package);

  std::map<std::string, Kind> scalars;
  std::set<std::string> names;
  std::vector<Binding> bindings;
  bool string_input = false;
  bool pointer = false;
  bool integer = false;
  bool floating = false;
  auto collect = [&](const std::string& c, const Options& opts, bool returning) {
    auto type = lower(types, c, opts, returning);
    if (scalar(type.kind)) scalars.emplace(c, type.kind);
    string_input |= !returning && type.kind == Kind::String;
    pointer |= type.kind == Kind::Pointer;
    integer |= type.kind == Kind::Integer;
    floating |= type.kind == Kind::Float;
    return type;
  };
  for (const auto& f : m.functions) {
    auto name = export_name(f.name);
    if (!names.insert(name).second) throw std::runtime_error("duplicate exported Go name: " + name);
    Binding binding{name, collect(f.returns, f.options, true), {}};
    for (const auto& p : f.params) binding.params.push_back(collect(p.c_type, p.options, false));
    bindings.push_back(std::move(binding));
  }

  const auto prefix = "xbind_go_" + package + '_';
  std::ostringstream out;
  out << "// Code generated by XBind. DO NOT EDIT.\n"
      << "// Build with cgo and a C11-or-later GCC/Clang-compatible compiler.\n"
      << "// Supply header and library paths using CGO_CFLAGS and CGO_LDFLAGS, or put C sources in the package.\n"
      << "package " << package << "\n\n"
      << "// #include <stdbool.h>\n// #include <stdlib.h>\n"
      << "// #pragma GCC diagnostic push\n"
      << "// #pragma GCC diagnostic error \"-Wstrict-prototypes\"\n";
  for (const auto& header : m.headers) out << "// #include \"" << header << "\"\n";
  out << "// #pragma GCC diagnostic pop\n";

  std::map<std::string, std::string> aliases;
  for (const auto& [c, kind] : scalars) {
    auto alias = prefix + "type_" + std::to_string(aliases.size());
    aliases.emplace(c, alias);
    out << "// typedef " << c_spelling(c) << ' ' << alias << ";\n";
    // Validate typedef categories before cgo performs conversions. C enums
    // participate as their compatible integer type.
    const char* compatible;
    if (kind == Kind::Integer)
      compatible = "char: 1, signed char: 1, unsigned char: 1, short: 1, unsigned short: 1, "
                   "int: 1, unsigned int: 1, long: 1, unsigned long: 1, long long: 1, unsigned long long: 1";
    else if (kind == Kind::Float)
      compatible = "float: 1, double: 1";
    else
      compatible = "_Bool: 1";
    out << "// _Static_assert(_Generic((" << alias << "){0}, " << compatible
        << ", default: 0), \"XBind incompatible Go scalar: " << c_spelling(c) << "\");\n";
  }
  for (size_t i = 0; i < bindings.size(); ++i)
    emit_bridge(out, m.functions[i], bindings[i], prefix + "call_" + std::to_string(i), aliases);

  out << "import \"C\"\n";
  if (floating) out << "import \"math\"\n";
  if (string_input) out << "import \"strings\"\n";
  if (string_input || pointer) out << "import \"unsafe\"\n";

  if (integer) out << R"GO(
type xbindGoIntegerType interface {
	~int | ~int8 | ~int16 | ~int32 | ~int64 | ~uint | ~uint8 | ~uint16 | ~uint32 | ~uint64 | ~uintptr
}

func xbindGoInteger[To, From xbindGoIntegerType](value From) To {
	result := To(value)
	if From(result) != value || (value < 0) != (result < 0) {
		panic("xbind: integer out of range")
	}
	return result
}
)GO";
  if (floating) out << R"GO(
func xbindGoFloat[To, From ~float32 | ~float64](value From) To {
	result := To(value)
	if math.IsInf(float64(result), 0) && !math.IsInf(float64(value), 0) {
		panic("xbind: floating-point value out of range")
	}
	return result
}
)GO";
  if (string_input) out << R"GO(
// C owns the temporary allocation during the call. The callee must not retain it.
func xbindGoCString(value string) *C.char {
	if strings.IndexByte(value, 0) >= 0 {
		panic("xbind: embedded NUL in C string")
	}
	return C.CString(value)
}
)GO";
  if (pointer)
    out << "\n// Opaque pointers refer to C-owned storage and are not freed by this package.\n";
  for (size_t i = 0; i < bindings.size(); ++i)
    emit_go_wrapper(out, m.functions[i], bindings[i], prefix + "call_" + std::to_string(i), aliases);
  return out.str();
}
} // namespace xbind::codegen
