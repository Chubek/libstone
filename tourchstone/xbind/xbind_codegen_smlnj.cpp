#include "xbind_codegen.hpp"
#include "xbind_codegen_common.hpp"

#include <algorithm>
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

enum class Kind { Unit, Bool, Int, Int32, Word32, Real, String };

struct Type {
  Kind kind;
  bool nullable = false;
};

struct Binding {
  const Function& function;
  std::string bridge;
  Type result;
  std::vector<Type> params;
};

struct Bindings {
  std::string structure;
  std::vector<Binding> functions;
};

bool valid_identifier(const std::string& name) {
  static const std::set<std::string> reserved{
      "abstype", "and", "andalso", "as", "case", "datatype", "do", "else", "end",
      "eqtype", "exception", "fn", "fun", "functor", "funsig", "handle", "if", "in", "include",
      "infix", "infixr", "let", "local", "nonfix", "of", "op", "open", "orelse",
      "raise", "rec", "sharing", "sig", "signature", "struct", "structure", "then",
      "type", "val", "where", "while", "with", "withtype"};
  constexpr std::string_view letters = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
  constexpr std::string_view chars = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_";
  return !name.empty() && letters.find(name.front()) != letters.npos &&
         name.find_first_not_of(chars) == name.npos && !reserved.count(name);
}

Type lower(const std::map<std::string, Typedef>& types, const std::string& c,
           const Options& overrides, bool returning) {
  const auto found = types.find(c);
  if (found == types.end()) throw std::runtime_error("unmapped SML/NJ type: " + c);
  auto opts = found->second.options;
  for (const auto& [key, value] : overrides) opts[key] = value;

  const auto ownership = option(opts, "ownership");
  const auto direction = option(opts, "direction");
  const auto encoding = option(opts, "encoding");
  const bool nullable = option(opts, "nullable") == "true";
  if (ownership == "out_string" || (!direction.empty() && direction != (returning ? "return" : "in")))
    throw std::runtime_error("SML/NJ out-buffer or direction lowering is not supported: " + c);

  static const std::map<std::string, Kind> native_types{
      {"unit", Kind::Unit}, {"bool", Kind::Bool}, {"int", Kind::Int}, {"Int32.int", Kind::Int32},
      {"Word32.word", Kind::Word32}, {"real", Kind::Real}, {"string", Kind::String}};
  const auto& native = found->second.native_type;
  const auto mapped = native_types.find(native);
  if (mapped == native_types.end())
    throw std::runtime_error("unsupported SML/NJ native type: " + native);

  const auto kind = mapped->second;
  if (kind == Kind::String) {
    if (ownership != "borrowed" || (c != "const char *" && !(returning && c == "char *")))
      throw std::runtime_error("SML/NJ strings require borrowed const char * input or borrowed char pointer output: " + c);
    if (!encoding.empty() && encoding != "utf8" && encoding != "utf-8")
      throw std::runtime_error("unsupported SML/NJ string encoding: " + encoding);
    return {kind, nullable};
  }

  const bool compatible = (kind == Kind::Unit && c == "void" && returning) ||
      (kind == Kind::Bool && (c == "bool" || c == "_Bool")) ||
      ((kind == Kind::Int || kind == Kind::Int32) && c == "int") ||
      (kind == Kind::Word32 && c == "unsigned int") ||
      (kind == Kind::Real && c == "double");
  if (!compatible || !ownership.empty() || !encoding.empty() || nullable)
    throw std::runtime_error("incompatible SML/NJ mapping from " + c + " to " + native);
  return {kind};
}

Bindings describe(const Manifest& manifest, const std::string& root) {
  detail::check_direct_link(manifest, "SML/NJ");
  const auto& target = detail::require_target(manifest, "SMLNJ");
  detail::check_c_abi(manifest, target);
  if (manifest.headers.empty())
    throw std::runtime_error("SML/NJ bindings require C headers for signature checks");
  auto structure = option(target.options, "structure");
  if (structure.empty()) {
    structure = manifest.name;
    if (!structure.empty() && structure.front() >= 'a' && structure.front() <= 'z')
      structure.front() -= 'a' - 'A';
  }
  static const std::set<std::string> dependencies{
      "C", "CharVector", "DynLinkage", "General", "Int32", "Option", "String", "Word", "ZString"};
  if (!valid_identifier(structure) || dependencies.count(structure))
    throw std::runtime_error("invalid SML/NJ structure name: " + structure);

  const auto types = detail::target_types(manifest, target, root);
  Bindings result{structure, {}};
  std::set<std::string> names;
  const std::string prefix = "xbind_smlnj_" + structure + "_";
  for (const auto& function : manifest.functions) {
    if (!valid_identifier(function.name) || function.name == "true" || function.name == "false" ||
        function.name == "nil" || function.name == "ref")
      throw std::runtime_error("invalid SML/NJ function name: " + function.name);
    if (function.name.compare(0, prefix.size(), prefix) == 0)
      throw std::runtime_error("C function name uses the SML/NJ bridge prefix: " + function.name);
    if (!names.insert(function.name).second)
      throw std::runtime_error("duplicate SML/NJ function name: " + function.name);
    Binding binding{function, prefix + function.name,
                    lower(types, function.returns, function.options, true), {}};
    for (const auto& param : function.params)
      binding.params.push_back(lower(types, param.c_type, param.options, false));
    result.functions.push_back(std::move(binding));
  }
  return result;
}

const char* bridge_type(Kind kind) {
  switch (kind) {
  case Kind::Unit: return "void";
  case Kind::Bool:
  case Kind::Int:
  case Kind::Int32: return "int";
  case Kind::Word32: return "unsigned int";
  case Kind::Real: return "double";
  case Kind::String: return "unsigned char *";
  }
  throw std::logic_error("invalid SML/NJ bridge type");
}

void emit_prototype(std::ostream& out, const Binding& binding, bool implementation) {
  out << bridge_type(binding.result.kind) << ' ';
  if (implementation) out << "__attribute__((cdecl, regparm(0))) ";
  out << binding.bridge << '(';
  if (binding.params.empty()) out << "void";
  for (size_t i = 0; i < binding.params.size(); ++i) {
    if (i) out << ", ";
    out << bridge_type(binding.params[i].kind) << " p" << i;
  }
  out << ')';
}

void emit_c_binding(std::ostream& out, const Binding& binding) {
  const auto& function = binding.function;
  out << "_Static_assert(_Generic(&" << function.name << ", " << function.returns << " (*)(";
  if (function.params.empty()) out << "void";
  for (size_t i = 0; i < function.params.size(); ++i) {
    if (i) out << ", ";
    out << function.params[i].c_type;
  }
  out << "): 1, default: 0), \"XBind signature mismatch: " << function.name << "\");\n";
  emit_prototype(out, binding, true);
  out << " {\n    ";
  if (binding.result.kind != Kind::Unit) out << "return ";
  if (binding.result.kind == Kind::String) out << "(unsigned char *)";
  out << '(' << function.name << ")(";
  for (size_t i = 0; i < binding.params.size(); ++i) {
    if (i) out << ", ";
    if (binding.params[i].kind == Kind::String) out << "(const char *)";
    out << 'p' << i;
    if (binding.params[i].kind == Kind::Bool) out << " != 0";
  }
  out << ");\n}\n\n";
}

void emit_string_helpers(std::ostream& out) {
  out << R"SML(  local
    structure XBind = struct
      fun withCString text call =
        if CharVector.exists (fn c => c = #"\000") text
        then raise Fail "XBind: C strings cannot contain NUL"
        else let
          val ptr = C.alloc' C.S.uchar (Word.fromInt (String.size text + 1))
          val () = if C.Ptr.isNull' ptr then raise Fail "XBind: C string allocation failed" else ()
          val result =
            (ZString.cpML' {from = text, to = ptr}; call ptr)
            handle error => (C.free' ptr; raise error)
        in
          C.free' ptr;
          result
        end

      fun withOptionalCString NONE call = call C.Ptr.null'
        | withOptionalCString (SOME text) call = withCString text call
    end
  in
)SML";
}

void emit_sml_binding(std::ostream& out, const Binding& binding, size_t indent) {
  // `op` also permits C names that the Basis declares infix (e.g. `before`).
  out << std::string(indent, ' ') << "fun op " << binding.function.name << " (";
  for (size_t i = 0; i < binding.params.size(); ++i) {
    if (i) out << ", ";
    out << 'p' << i;
  }
  out << ") =\n";
  indent += 2;
  size_t strings = 0;
  for (size_t i = 0; i < binding.params.size(); ++i) {
    const auto& type = binding.params[i];
    if (type.kind != Kind::String) continue;
    out << std::string(indent, ' ') << "XBind."
        << (type.nullable ? "withOptionalCString" : "withCString")
        << " p" << i << " (fn c" << i << " =>\n";
    indent += 2;
    ++strings;
  }
  const std::string pad(indent, ' ');
  out << pad;
  switch (binding.result.kind) {
  case Kind::Int: out << "Int32.toInt "; break;
  case Kind::Bool: out << '('; break;
  case Kind::String: out << "let val result = "; break;
  default: break;
  }
  out << "(F_" << binding.bridge << ".f' (";
  for (size_t i = 0; i < binding.params.size(); ++i) {
    if (i) out << ", ";
    switch (binding.params[i].kind) {
    case Kind::Bool: out << "if p" << i << " then 1 else 0"; break;
    case Kind::Int: out << "Int32.fromInt p" << i; break;
    case Kind::String: out << 'c' << i; break;
    default: out << 'p' << i; break;
    }
  }
  out << "))";
  if (binding.result.kind == Kind::Bool) out << " <> 0)";
  if (binding.result.kind == Kind::String) {
    out << "\n" << pad << "in\n" << pad << "  if C.Ptr.isNull' result then ";
    if (binding.result.nullable) {
      out << "Option.NONE\n" << pad << "  else Option.SOME (ZString.toML' result)";
    } else {
      out << "raise General.Fail \"XBind: " << binding.function.name << " returned NULL\"\n"
          << pad << "  else ZString.toML' result";
    }
    out << "\n" << pad << "end";
  }
  out << std::string(strings, ')') << "\n\n";
}
} // namespace

std::string emit_smlnj(const qamrpp::Manifest& manifest, const std::string& root) {
  const auto bindings = describe(manifest, root);
  const auto library = bindings.structure + "XBindLibrary";
  std::ostringstream out;
  out << "(* Generated by XBind for SML/NJ NLFFI on x86 Linux.\n\n"
      << "   Save --emit-smlnj-c output as bridge.c, then build it with your C library:\n"
      << "   cc -m32 -std=c11 -shared -fPIC -DXBIND_SMLNJ_IMPLEMENTATION \\\n"
      << "      -I<include-dir> bridge.c <native-library-inputs> -o libxbind_smlnj.so\n\n"
      << "   Provide Library.sml (adjust the shared library path as needed):\n"
      << "      structure " << library << " = struct\n"
      << "        val lib = DynLinkage.open_lib\n"
      << "          {name = \"./libxbind_smlnj.so\", global = false, lazy = false}\n"
      << "        fun libh name =\n"
      << "          let val symbol = DynLinkage.lib_symbol (lib, name)\n"
      << "          in fn () => DynLinkage.addr symbol end\n"
      << "      end\n\n"
      << "   ml-nlffigen -t x86-unix -dir raw -include ../Library.sml \\\n"
      << "      -include '$c/c.cm' -libhandle " << library << ".libh bridge.c\n\n"
      << "   In your CM group include $/basis.cm, $c/c.cm, raw/nlffi-generated.cm,\n"
      << "   and this file. Functions take tuples (unit for zero parameters).\n"
      << "*)\n"
      << "structure " << bindings.structure << " = struct\n";
  const auto has_string_input = [](const Binding& binding) {
    return std::any_of(binding.params.begin(), binding.params.end(),
                       [](const Type& type) { return type.kind == Kind::String; });
  };
  const bool string_inputs = std::any_of(bindings.functions.begin(), bindings.functions.end(), has_string_input);
  if (string_inputs) emit_string_helpers(out);
  for (const auto& binding : bindings.functions)
    emit_sml_binding(out, binding, string_inputs ? 4 : 2);
  if (string_inputs) out << "  end\n";
  out << "end\n";
  return out.str();
}

std::string emit_smlnj_c(const qamrpp::Manifest& manifest, const std::string& root) {
  const auto bindings = describe(manifest, root);
  std::ostringstream out;
  out << "/* Generated by XBind for SML/NJ NLFFI on x86 Linux. */\n"
      << "#ifndef XBIND_SMLNJ_IMPLEMENTATION\n\n";
  for (const auto& binding : bindings.functions) {
    emit_prototype(out, binding, false);
    out << ";\n";
  }
  out << "\n#else\n\n"
      << R"C(#if !defined(__i386__) || !defined(__linux__) || !(defined(__GNUC__) || defined(__clang__))
#error "XBind SML/NJ NLFFI requires a GNU-compatible C compiler targeting 32-bit x86 Linux"
#endif

#include <float.h>
#include <limits.h>
#include <stdbool.h>

_Static_assert(CHAR_BIT == 8 && sizeof(void *) == 4 && sizeof(int) == 4 &&
               INT_MIN == (-2147483647 - 1) && INT_MAX == 2147483647 &&
               UINT_MAX == 4294967295U, "XBind SML/NJ integer or pointer ABI mismatch");
_Static_assert(sizeof(double) == 8 && FLT_RADIX == 2 && DBL_MANT_DIG == 53 &&
               DBL_MAX_EXP == 1024, "XBind SML/NJ double ABI mismatch");

#pragma GCC diagnostic error "-Wstrict-prototypes"
)C";
  for (const auto& header : manifest.headers) out << "#include \"" << header << "\"\n";
  out << "\n";
  for (const auto& binding : bindings.functions) emit_c_binding(out, binding);
  out << "#endif\n";
  return out.str();
}

} // namespace xbind::codegen
