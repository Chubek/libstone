#include "xbind_codegen.hpp"
#include "xbind_codegen_common.hpp"
#include "xbind_ocaml_runtime.hpp"

#include <algorithm>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace xbind::codegen {
namespace {
using namespace qamrpp;
using detail::option;

enum class Kind { Unit, Bool, Int, Int32, Int64, Nativeint, Float, String, Pointer };

struct Type {
  Kind kind;
  std::string c;
  std::string ml;
  bool nullable;
  bool nonnull;
};

struct Binding {
  std::string name;
  std::string symbol;
  Type result;
  std::vector<Type> params;
};

struct Bindings {
  std::string library;
  std::vector<Binding> functions;
};

std::string c_spelling(std::string_view spelling) {
  std::string words;
  for (char c : spelling) {
    if (c == '*') words += " * ";
    else words += c;
  }
  std::istringstream input(words);
  std::string result;
  for (std::string word; input >> word;) {
    if (!result.empty()) result += ' ';
    result += word;
  }
  return result;
}

bool integer(Kind kind) {
  return kind == Kind::Int || kind == Kind::Int32 || kind == Kind::Int64 || kind == Kind::Nativeint;
}

Type lower(const std::map<std::string, Typedef>& types, const std::string& spelling,
           const Options& overrides, bool returning) {
  const auto c = c_spelling(spelling);
  auto entry = types.find(spelling);
  if (entry == types.end()) entry = types.find(c);
  if (entry == types.end()) throw std::runtime_error("unmapped OCaml type: " + c);
  auto opts = entry->second.options;
  for (const auto& [key, val] : overrides) opts[key] = val;

  const auto ownership = option(opts, "ownership");
  const auto direction = option(opts, "direction");
  const auto nullable = option(opts, "nullable");
  if (ownership == "out_string" || (!direction.empty() && direction != (returning ? "return" : "in")))
    throw std::runtime_error("OCaml out-buffer or direction lowering is not supported: " + c);

  const auto& native = entry->second.native_type;
  if (native == "bytes")
    throw std::runtime_error("OCaml bytes require a pointer-length contract: " + c);
  static const std::map<std::string, Kind> kinds{
      {"unit", Kind::Unit}, {"void", Kind::Unit}, {"bool", Kind::Bool}, {"int", Kind::Int},
      {"int32", Kind::Int32}, {"int64", Kind::Int64}, {"nativeint", Kind::Nativeint},
      {"float", Kind::Float}, {"string", Kind::String}, {"opaque", Kind::Pointer}};
  const auto category = kinds.find(native);
  if (category == kinds.end()) throw std::runtime_error("unsupported OCaml native type: " + native);

  const auto star = c.find('*');
  const bool pointer = star != c.npos;
  const auto kind = native == "nativeint" && pointer ? Kind::Pointer : category->second;
  if (kind == Kind::String) {
    if (ownership != "borrowed" || (c != "const char *" && !(returning && c == "char *")))
      throw std::runtime_error("OCaml strings require borrowed const char * input or borrowed char pointer output: " + c);
    const auto encoding = option(opts, "encoding");
    if (!encoding.empty() && encoding != "utf8" && encoding != "utf-8")
      throw std::runtime_error("unsupported OCaml string encoding: " + encoding);
    return {kind, c, "string", nullable == "true", nullable != "true"};
  }
  if (kind == Kind::Pointer) {
    if (!pointer || c.find('*', star + 1) != c.npos ||
        (ownership != "opaque" && ownership != "borrowed"))
      throw std::runtime_error("OCaml opaque mapping requires a borrowed or unmanaged single pointer: " + c);
    return {kind, c, "nativeint", nullable == "true", returning ? nullable == "false" : true};
  }
  if (!ownership.empty() || nullable == "true" || pointer ||
      (kind == Kind::Unit ? c != "void" || !returning : c == "void"))
    throw std::runtime_error("incompatible OCaml scalar or unit mapping: " + c);
  return {kind, c, kind == Kind::Unit ? "unit" : native, false, false};
}

std::string ocaml_name(const std::string& name) {
  static const std::set<std::string> reserved{
      "_", "and", "as", "asr", "assert", "begin", "class", "constraint", "do", "done",
      "downto", "effect", "else", "end", "exception", "external", "false", "for", "fun",
      "function", "functor", "if", "in", "include", "inherit", "initializer", "land",
      "lazy", "let", "lor", "lsl", "lsr", "lxor", "match", "method", "mod", "module",
      "mutable", "new", "nonrec", "object", "of", "open", "or", "private", "rec",
      "sig", "struct", "then", "to", "true", "try", "type", "val", "virtual", "when",
      "while", "with"};
  if ((name.front() >= 'A' && name.front() <= 'Z') || reserved.count(name))
    return "xbind_" + name;
  return name;
}

Bindings lower_bindings(const Manifest& manifest, const std::string& root) {
  detail::check_direct_link(manifest, "OCaml");
  const auto& target = detail::require_target(manifest, "OCaml");
  detail::check_c_abi(manifest, target);
  if (manifest.headers.empty()) throw std::runtime_error("OCaml bindings require C headers for signature checks");
  auto library = option(target.options, "library");
  if (library.empty()) library = manifest.name;
  constexpr std::string_view letters = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
  if (library.empty() || letters.find(library.front()) == letters.npos ||
      library.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789") != library.npos)
    throw std::runtime_error("invalid OCaml library name: " + library);

  auto prefix = "xbind_ocaml_" + library + "_call_";
  while (std::any_of(manifest.functions.begin(), manifest.functions.end(),
                     [&](const Function& f) { return f.name.starts_with(prefix); }))
    prefix += '_';
  const auto types = detail::target_types(manifest, target, root);
  Bindings bindings{library, {}};
  std::set<std::string> names;
  for (const auto& function : manifest.functions) {
    auto name = ocaml_name(function.name);
    if (!names.insert(name).second) throw std::runtime_error("duplicate exported OCaml name: " + name);
    Binding binding{name, prefix + std::to_string(bindings.functions.size()),
                    lower(types, function.returns, function.options, true), {}};
    for (const auto& param : function.params)
      binding.params.push_back(lower(types, param.c_type, param.options, false));
    bindings.functions.push_back(std::move(binding));
  }
  return bindings;
}

std::string arg_list(size_t begin, size_t end, std::string_view prefix, bool declarations = false) {
  std::ostringstream args;
  for (size_t j = begin; j < end; ++j) {
    if (j != begin) args << ", ";
    if (declarations) args << "value ";
    args << prefix << j;
  }
  return args.str();
}

std::string integer_unbox(Kind kind, const std::string& arg) {
  switch (kind) {
  case Kind::Int: return "Long_val(" + arg + ")";
  case Kind::Int32: return "Int32_val(" + arg + ")";
  case Kind::Int64: return "Int64_val(" + arg + ")";
  default: return "Nativeint_val(" + arg + ")";
  }
}

std::string integer_box(Kind kind) {
  switch (kind) {
  case Kind::Int: return "Val_long";
  case Kind::Int32: return "caml_copy_int32";
  case Kind::Int64: return "caml_copy_int64";
  default: return "caml_copy_nativeint";
  }
}

std::pair<const char*, const char*> integer_bounds(Kind kind) {
  switch (kind) {
  case Kind::Int: return {"Min_long", "Max_long"};
  case Kind::Int32: return {"INT32_MIN", "INT32_MAX"};
  case Kind::Int64: return {"INT64_MIN", "INT64_MAX"};
  default: return {"INTPTR_MIN", "INTPTR_MAX"};
  }
}

void emit_signature(std::ostream& out, const Function& function, const Binding& binding) {
  std::ostringstream params;
  if (binding.params.empty()) params << "void";
  for (size_t j = 0; j < binding.params.size(); ++j) {
    if (j) params << ", ";
    params << binding.params[j].c;
  }
  out << "_Static_assert(_Generic(&" << function.name << ", " << binding.result.c << " (*)("
      << params.str() << "): 1, default: 0), \"XBind signature mismatch: " << function.name << "\");\n"
      << "static " << binding.result.c << " (*const " << binding.symbol << "_c)(" << params.str()
      << ") = &" << function.name << ";\n";
}

void emit_input(std::ostream& out, const Type& type, size_t index) {
  const auto id = std::to_string(index);
  const auto arg = "arg" + id;
  if (type.kind == Kind::String) {
    if (type.nullable) out << "    if (Is_block(" << arg << "))\n    ";
    out << "    string_space = xbind_ocaml_string_space("
        << (type.nullable ? "Field(" + arg + ", 0)" : arg) << ", string_space);\n";
    return;
  }
  out << "    " << type.c << " p" << id << " = ";
  if (type.kind == Kind::Pointer && type.nullable) out << "Is_block(" << arg << ") ? ";
  out << '(' << type.c << ')';
  if (integer(type.kind))
    out << "xbind_ocaml_check_integer_input(" << integer_unbox(type.kind, arg)
        << ", XBIND_OCAML_MIN(" << type.c << "), XBIND_OCAML_MAX(" << type.c << "))";
  else if (type.kind == Kind::Float)
    out << "xbind_ocaml_check_float_input(Double_val(" << arg << "), _Generic(("
        << type.c << "){0}, float: FLT_MAX, double: DBL_MAX))";
  else if (type.kind == Kind::Bool)
    out << "Bool_val(" << arg << ")";
  else if (type.nullable)
    out << "(uintptr_t)Nativeint_val(Field(" << arg << ", 0)) : NULL";
  else
    out << "(uintptr_t)Nativeint_val(" << arg << ")";
  out << ";\n";
  if (type.kind == Kind::Pointer) {
    out << "    if (";
    if (type.nullable) out << "Is_block(" << arg << ") && ";
    out << "!p" << id << ") caml_invalid_argument(\"xbind: NULL pointer argument\");\n";
  }
}

std::string boxed_result(const Type& result) {
  if (integer(result.kind)) {
    auto [min, max] = integer_bounds(result.kind);
    return integer_box(result.kind) +
           "(XBIND_OCAML_MIN(" + result.c + ") < 0"
           " ? xbind_ocaml_check_signed_result((intmax_t)native, " + min + ", " + max + ")"
           " : xbind_ocaml_check_unsigned_result((uintmax_t)native, " + max + "))";
  }
  switch (result.kind) {
  case Kind::Bool: return "Val_bool(native)";
  case Kind::Float: return "caml_copy_double(native)";
  case Kind::String: return "caml_copy_string(native)";
  case Kind::Pointer: return "xbind_ocaml_box_pointer(native)";
  default: return "Val_unit";
  }
}

void emit_stub(std::ostream& out, const Function& function, const Binding& binding) {
  const auto& result = binding.result;
  const auto arity = binding.params.size();
  const auto argc = std::max<size_t>(1, arity);
  const bool strings = std::any_of(binding.params.begin(), binding.params.end(),
                                  [](const Type& type) { return type.kind == Kind::String; });
  out << '\n';
  emit_signature(out, function, binding);
  out << "CAMLprim value " << binding.symbol << '(' << arg_list(0, argc, "arg", true) << ") {\n";
  for (size_t start = 0; start < argc; start += 5) {
    const auto end = std::min(start + 5, argc);
    out << "    CAML" << (start == 0 ? "" : "x") << "param" << end - start
        << '(' << arg_list(start, end, "arg") << ");\n";
  }
  out << "    CAMLlocal1(boxed);\n";
  if (strings)
    out << "    CAMLlocal1(owner);\n"
        << "    size_t string_space = 0;\n";
  for (size_t j = 0; j < arity; ++j) emit_input(out, binding.params[j], j);
  if (strings) {
    out << "    owner = caml_alloc_custom(&xbind_ocaml_string_storage, sizeof(char *), string_space, 1024 * 1024);\n"
        << "    char **slot = (char **)Data_custom_val(owner);\n"
        << "    *slot = NULL;\n"
        << "    if (string_space) {\n"
        << "        *slot = (char *)malloc(string_space);\n"
        << "        if (!*slot) caml_raise_out_of_memory();\n"
        << "    }\n"
        << "    char *next = *slot;\n";
    for (size_t j = 0; j < arity; ++j) {
      const auto& p = binding.params[j];
      if (p.kind != Kind::String) continue;
      out << "    const char *p" << j << " = ";
      const auto arg = "arg" + std::to_string(j);
      if (p.nullable) out << "Is_block(" << arg << ") ? ";
      out << "xbind_ocaml_copy_input(" << (p.nullable ? "Field(" + arg + ", 0)" : arg) << ", &next)";
      if (p.nullable) out << " : NULL";
      out << ";\n";
    }
  }
  out << "    ";
  if (result.kind != Kind::Unit) out << result.c << " native = ";
  out << binding.symbol << "_c(" << arg_list(0, arity, "p") << ");\n";
  if (result.nullable)
    out << "    if (native) {\n"
        << "        boxed = " << boxed_result(result) << ";\n"
        << "        value some = caml_alloc_small(1, 0);\n"
        << "        Field(some, 0) = boxed;\n"
        << "        boxed = some;\n"
        << "    }\n";
  else {
    if (result.nonnull) out << "    if (!native) caml_failwith(\"xbind: " << function.name << " returned NULL\");\n";
    out << "    boxed = " << boxed_result(result) << ";\n";
  }
  if (strings) out << "    xbind_ocaml_free_strings(owner);\n";
  out << "    CAMLreturn(boxed);\n}\n";
  if (arity > 5) {
    out << "CAMLprim value " << binding.symbol << "_bytecode(value *argv, int argc) {\n"
        << "    (void)argc;\n    return " << binding.symbol << '(';
    for (size_t j = 0; j < arity; ++j) {
      if (j) out << ", ";
      out << "argv[" << j << ']';
    }
    out << ");\n}\n";
  }
}

} // namespace

std::string emit_ocaml(const Manifest& manifest, const std::string& root) {
  const auto bindings = lower_bindings(manifest, root);
  std::set<Kind> inputs;
  std::set<Kind> outputs;
  std::set<std::pair<std::string, Kind>> scalars;
  for (const auto& binding : bindings.functions) {
    outputs.insert(binding.result.kind);
    scalars.emplace(binding.result.c, binding.result.kind);
    for (const auto& type : binding.params) {
      inputs.insert(type.kind);
      scalars.emplace(type.c, type.kind);
    }
  }
  const auto has_integer = [](const std::set<Kind>& kinds) {
    return std::any_of(kinds.begin(), kinds.end(), integer);
  };
  std::ostringstream out;
  out << "/* Generated by XBind. Compile as C11 with GCC or Clang and OCaml and library headers. */\n"
      << "#include <float.h>\n#include <limits.h>\n#include <math.h>\n#include <stdbool.h>\n"
      << "#include <stdint.h>\n#include <stdlib.h>\n#include <string.h>\n"
      << "#include <caml/alloc.h>\n#include <caml/custom.h>\n#include <caml/fail.h>\n#include <caml/memory.h>\n"
      << "#pragma GCC diagnostic push\n#pragma GCC diagnostic error \"-Wstrict-prototypes\"\n";
  for (const auto& header : manifest.headers) out << "#include \"" << header << "\"\n";
  out << "#pragma GCC diagnostic pop\n";
  for (const auto& [c, kind] : scalars) {
    const char* compatible;
    if (integer(kind))
      compatible = "char: 1, signed char: 1, unsigned char: 1, short: 1, unsigned short: 1, "
                   "int: 1, unsigned int: 1, long: 1, unsigned long: 1, long long: 1, unsigned long long: 1";
    else if (kind == Kind::Float)
      compatible = "float: 1, double: 1";
    else if (kind == Kind::Bool)
      compatible = "_Bool: 1";
    else continue;
    out << "_Static_assert(_Generic((" << c << "){0}, " << compatible
        << ", default: 0), \"XBind incompatible OCaml scalar: " << c << "\");\n";
  }
  if (has_integer(inputs) || has_integer(outputs)) out << detail::ocaml_integer_limits;
  if (has_integer(inputs)) out << detail::ocaml_integer_input;
  if (has_integer(outputs)) out << detail::ocaml_integer_output;
  if (inputs.count(Kind::Float)) out << detail::ocaml_float_input;
  if (inputs.count(Kind::String)) out << detail::ocaml_string_input;
  if (outputs.count(Kind::Pointer)) out << detail::ocaml_pointer_output;
  for (size_t i = 0; i < bindings.functions.size(); ++i)
    emit_stub(out, manifest.functions[i], bindings.functions[i]);
  return out.str();
}

std::string emit_ocaml_ml(const Manifest& manifest, const std::string& root) {
  const auto bindings = lower_bindings(manifest, root);
  std::ostringstream out;
  out << "(* Generated by XBind. Save as " << bindings.library << ".ml.\n"
      << "   Link the generated OCaml stubs and native library with ocamlc -custom or ocamlopt. *)\n";
  for (const auto& binding : bindings.functions) {
    out << "external " << binding.name << " : ";
    if (binding.params.empty()) out << "unit -> ";
    for (const auto& param : binding.params)
      out << param.ml << (param.nullable ? " option" : "") << " -> ";
    out << binding.result.ml << (binding.result.nullable ? " option" : "") << " = ";
    if (binding.params.size() > 5) out << '"' << binding.symbol << "_bytecode\" ";
    out << '"' << binding.symbol << "\"\n";
  }
  return out.str();
}
} // namespace xbind::codegen
