#include "xbind_codegen.hpp"
#include "xbind_codegen_common.hpp"

#include <regex>
#include <sstream>
#include <stdexcept>

namespace xbind::codegen {
namespace {
using namespace qamrpp;
using detail::option;

struct Type {
  std::string conversion;
  std::string c;
  bool nullable;
  bool require_nonnull;
};

struct Binding {
  Type result;
  std::vector<Type> params;
};

std::string cpp_spelling(const std::string& c) {
  std::string tokens;
  for (char ch : c) {
    if (ch == '*') tokens += " * ";
    else tokens += ch;
  }
  std::istringstream words(tokens);
  std::string type;
  for (std::string word; words >> word;) {
    if (!type.empty()) type += ' ';
    type += word == "_Bool" ? "bool" : word;
  }
  return type;
}

constexpr auto tcl_runtime = R"CPP(
namespace {
int xb_error(Tcl_Interp* interp, const char* message) {
    Tcl_SetObjResult(interp, Tcl_NewStringObj(message, -1));
    return TCL_ERROR;
}

[[maybe_unused]] int xb_unwrap(Tcl_Interp* interp, Tcl_Obj*& arg) {
    int count;
    Tcl_Obj** elements;
    if (Tcl_ListObjGetElements(interp, arg, &count, &elements) != TCL_OK) return TCL_ERROR;
    if (count > 1) return xb_error(interp, "xbind: expected a zero- or one-element list");
    arg = count ? elements[0] : nullptr;
    return TCL_OK;
}

template<class T, bool = std::is_enum_v<T>> struct xb_base { using type = T; };
template<class T> struct xb_base<T, true> { using type = std::underlying_type_t<T>; };
template<class T> using xb_integer_base = typename xb_base<T>::type;

template<class T>
int xb_get_boolean(Tcl_Interp* interp, Tcl_Obj* obj, T& result) {
    static_assert(std::is_same_v<T, bool>);
    int value;
    if (Tcl_GetBooleanFromObj(interp, obj, &value) != TCL_OK) return TCL_ERROR;
    result = value != 0;
    return TCL_OK;
}

template<class T>
Tcl_Obj* xb_put_boolean(Tcl_Interp*, T value) {
    static_assert(std::is_same_v<T, bool>);
    return Tcl_NewBooleanObj(value);
}

template<class T>
int xb_get_number(Tcl_Interp* interp, Tcl_Obj* obj, T& result) {
    static_assert(std::is_same_v<T, float> || std::is_same_v<T, double>);
    double value;
    if (Tcl_GetDoubleFromObj(interp, obj, &value) != TCL_OK) return TCL_ERROR;
    if (std::isfinite(value) && std::abs(value) > std::numeric_limits<T>::max())
        return xb_error(interp, "xbind: floating-point argument out of range");
    result = static_cast<T>(value);
    return TCL_OK;
}

template<class T>
Tcl_Obj* xb_put_number(Tcl_Interp*, T value) {
    static_assert(std::is_same_v<T, float> || std::is_same_v<T, double>);
    return Tcl_NewDoubleObj(value);
}
)CPP";

constexpr auto tcl_integer_runtime = R"CPP(
template<class T>
int xb_get_integer(Tcl_Interp* interp, Tcl_Obj* obj, T& result) {
    using Base = xb_integer_base<T>;
    static_assert(std::is_integral_v<Base> && !std::is_same_v<Base, bool> &&
                  sizeof(Base) <= sizeof(uint64_t));
    // Tcl_GetWideIntFromObj can interpret an unsigned-wide integer as a
    // negative signed wide integer. Inspect the magnitude before narrowing.
    mp_int number;
    if (Tcl_GetBignumFromObj(interp, obj, &number) != TCL_OK) return TCL_ERROR;
    const int bits = mp_count_bits(&number);
    const bool negative = mp_isneg(&number);
    unsigned char bytes[8];
    const bool fits = bits <= 64 && mp_to_unsigned_bin(&number, bytes) == MP_OKAY;
    mp_clear(&number);
    uint64_t magnitude = 0;
    if (fits) {
        for (int i = 0; i < (bits + 7) / 8; ++i) magnitude = (magnitude << 8) | bytes[i];
        if (!negative && magnitude <= static_cast<uint64_t>(std::numeric_limits<Base>::max())) {
            result = static_cast<T>(static_cast<Base>(magnitude));
            return TCL_OK;
        }
        if constexpr (std::is_signed_v<Base>) {
            // -(min + 1) + 1 is representable in uint64_t even for INT64_MIN.
            constexpr auto limit = static_cast<uint64_t>(-(std::numeric_limits<Base>::min() + 1)) + 1;
            if (negative && magnitude <= limit) {
                result = static_cast<T>(magnitude == limit ? std::numeric_limits<Base>::min()
                                        : static_cast<Base>(-static_cast<int64_t>(magnitude)));
                return TCL_OK;
            }
        }
    }
    return xb_error(interp, "xbind: integer argument out of range");
}

template<class T>
Tcl_Obj* xb_put_integer(Tcl_Interp*, T value) {
    using Base = xb_integer_base<T>;
    static_assert(std::is_integral_v<Base> && !std::is_same_v<Base, bool> &&
                  sizeof(Base) <= sizeof(uint64_t));
    if constexpr (std::is_unsigned_v<Base>) {
        const auto magnitude = static_cast<uint64_t>(value);
        if (magnitude > static_cast<uint64_t>(std::numeric_limits<Tcl_WideInt>::max())) {
            char text[20];
            const auto digits = std::to_chars(text, text + sizeof(text), magnitude);
            return Tcl_NewStringObj(text, static_cast<int>(digits.ptr - text));
        }
    }
    return Tcl_NewWideIntObj(static_cast<Tcl_WideInt>(value));
}
)CPP";

constexpr auto tcl_string_runtime = R"CPP(
struct XbString {
    Tcl_DString bytes;
    XbString() { Tcl_DStringInit(&bytes); }
    ~XbString() { Tcl_DStringFree(&bytes); }
    XbString(const XbString&) = delete;
    XbString& operator=(const XbString&) = delete;
    const char* data() const { return Tcl_DStringValue(&bytes); }
};

// Tcl 8.6's internal UTF encodes NUL and non-BMP characters differently from
// external UTF-8. Copy each argument before subsequent conversions can shimmer it.
[[maybe_unused]] int xb_get_string(Tcl_Interp* interp, Tcl_Obj* obj, XbString& text) {
    int length;
    const char* input = Tcl_GetStringFromObj(obj, &length);
    // The converter requires enough space for its largest encoded character
    // even when the remaining input will only produce a single ASCII byte.
    constexpr int spare = TCL_UTF_MAX + 2;
    if (length > INT_MAX - spare) return xb_error(interp, "xbind: string argument too large");
    Tcl_Encoding utf8 = Tcl_GetEncoding(interp, "utf-8");
    if (!utf8) return TCL_ERROR;
    const int capacity = length + spare;
    Tcl_DStringSetLength(&text.bytes, capacity);
    int read, written;
    const int status = Tcl_UtfToExternal(interp, utf8, input, length,
        TCL_ENCODING_START | TCL_ENCODING_END | TCL_ENCODING_STOPONERROR, nullptr,
        Tcl_DStringValue(&text.bytes), capacity, &read, &written, nullptr);
    Tcl_FreeEncoding(utf8);
    if (status != TCL_OK || read != length)
        return xb_error(interp, "xbind: cannot encode C string argument as UTF-8");
    if (std::memchr(text.data(), '\0', written))
        return xb_error(interp, "xbind: embedded NUL in C string argument");
    Tcl_DStringSetLength(&text.bytes, written);
    return TCL_OK;
}

[[maybe_unused]] Tcl_Obj* xb_put_string(Tcl_Interp* interp, const char* value) {
    const auto length = std::strlen(value);
    constexpr int spare = TCL_UTF_MAX + 2;
    if (length > (INT_MAX - spare) / TCL_UTF_MAX) {
        xb_error(interp, "xbind: C string result too large");
        return nullptr;
    }
    Tcl_Encoding utf8 = Tcl_GetEncoding(interp, "utf-8");
    if (!utf8) return nullptr;
    XbString text;
    const int capacity = static_cast<int>(length) * TCL_UTF_MAX + spare;
    Tcl_DStringSetLength(&text.bytes, capacity);
    int read, written;
    const int status = Tcl_ExternalToUtf(interp, utf8, value, static_cast<int>(length),
        TCL_ENCODING_START | TCL_ENCODING_END | TCL_ENCODING_STOPONERROR, nullptr,
        Tcl_DStringValue(&text.bytes), capacity, &read, &written, nullptr);
    Tcl_FreeEncoding(utf8);
    if (status != TCL_OK || static_cast<size_t>(read) != length) {
        xb_error(interp, "xbind: C string result is not UTF-8");
        return nullptr;
    }
    return Tcl_NewStringObj(text.data(), written);
}
)CPP";

constexpr auto tcl_pointer_runtime = R"CPP(
// Keep the pointer only in a typed Tcl object. The display string cannot
// reconstruct a handle, and Tcl never frees the underlying C storage.
template<class T> void xb_dup_pointer(Tcl_Obj* src, Tcl_Obj* dst) {
    dst->internalRep.twoPtrValue = src->internalRep.twoPtrValue;
    dst->typePtr = src->typePtr;
}

void xb_display_pointer(Tcl_Obj* obj) {
    static constexpr char display[] = "<xbind handle>";
    obj->length = sizeof(display) - 1;
    obj->bytes = static_cast<char*>(Tcl_Alloc(sizeof(display)));
    std::memcpy(obj->bytes, display, sizeof(display));
}

template<class T> const Tcl_ObjType xb_pointer_type = {
    "XBind opaque pointer", nullptr, xb_dup_pointer<T>, xb_display_pointer, nullptr
};

template<class T>
int xb_get_pointer(Tcl_Interp* interp, Tcl_Obj* obj, T& result) {
    static_assert(std::is_convertible_v<T, const volatile void*>);
    if (obj->typePtr != &xb_pointer_type<T>)
        return xb_error(interp, "xbind: expected an opaque handle of the declared C type");
    result = static_cast<T>(obj->internalRep.twoPtrValue.ptr1);
    return TCL_OK;
}

template<class T>
Tcl_Obj* xb_put_pointer(Tcl_Interp*, T value) {
    static_assert(std::is_convertible_v<T, const volatile void*>);
    Tcl_Obj* obj = Tcl_NewObj();
    Tcl_InvalidateStringRep(obj);
    obj->internalRep.twoPtrValue.ptr1 = const_cast<void*>(static_cast<const volatile void*>(value));
    obj->internalRep.twoPtrValue.ptr2 = nullptr;
    obj->typePtr = &xb_pointer_type<T>;
    return obj;
}
)CPP";

Type lower(const std::map<std::string, Typedef>& types, const std::string& c, const Options& overrides,
           bool returning) {
  const auto found = types.find(c);
  if (found == types.end()) throw std::runtime_error("unmapped Tcl type: " + c);
  auto opts = found->second.options;
  for (const auto& [key, value] : overrides) opts[key] = value;
  const auto direction = option(opts, "direction");
  const auto ownership = option(opts, "ownership");
  const auto nullable = option(opts, "nullable");
  if (ownership == "out_string" || (!direction.empty() && direction != (returning ? "return" : "in")))
    throw std::runtime_error("Tcl out-buffer or direction lowering is not supported: " + c);

  auto native = found->second.native_type;
  if (native == "int" || native == "wideint" || native == "bignum") native = "integer";
  if (native == "float" || native == "double") native = "number";
  if (native == "bool") native = "boolean";
  if (native == "opaque" || native == "handle") native = "pointer";
  if (native == "empty") native = "void";
  if (native == "bytearray" || native == "bytes")
    throw std::runtime_error("Tcl byte arrays require a pointer-length contract: " + c);

  const auto star = c.find('*');
  if (native == "string") {
    if (ownership != "borrowed" || (c != "const char *" && !(returning && c == "char *")))
      throw std::runtime_error("Tcl strings require borrowed const char * input or borrowed char pointer output: " + c);
    const auto encoding = option(opts, "encoding");
    if (!encoding.empty() && encoding != "utf8" && encoding != "utf-8")
      throw std::runtime_error("unsupported Tcl string encoding: " + encoding);
    return {native, c, nullable == "true", nullable != "true"};
  }
  if (native == "pointer") {
    if (star == c.npos || c.find('*', star + 1) != c.npos ||
        (ownership != "borrowed" && ownership != "opaque"))
      throw std::runtime_error("Tcl opaque mapping requires a borrowed or unmanaged single pointer: " + c);
    return {native, cpp_spelling(c), nullable == "true", nullable == "false"};
  }
  if (native != "void" && native != "integer" && native != "number" && native != "boolean")
    throw std::runtime_error("unsupported Tcl native type: " + native);
  if (!ownership.empty() || nullable == "true" || star != c.npos ||
      (native == "void" ? c != "void" || !returning : c == "void"))
    throw std::runtime_error("incompatible Tcl scalar or void mapping: " + c);

  return {native, cpp_spelling(c), false, false};
}

void emit_command(std::ostream& out, const Function& function, const Binding& binding, size_t index) {
  out << "\nint xb_command_" << index
      << "(ClientData, Tcl_Interp* interp, int objc, Tcl_Obj* const objv[]) {\n"
      << "    if (objc != " << binding.params.size() + 1 << ") {\n"
      << "        Tcl_WrongNumArgs(interp, 1, objv, \"";
  for (size_t j = 0; j < function.params.size(); ++j) {
    if (j) out << ' ';
    out << function.params[j].name;
  }
  out << "\");\n        return TCL_ERROR;\n    }\n";

  for (size_t j = 0; j < binding.params.size(); ++j) {
    const auto& param = binding.params[j];
    const auto id = std::to_string(j);
    out << "    Tcl_Obj* arg" << id << " = objv[" << j + 1 << "];\n";
    if (param.nullable)
      out << "    if (xb_unwrap(interp, arg" << id << ") != TCL_OK) return TCL_ERROR;\n";
    if (param.conversion == "string") out << "    XbString p" << id << ";\n";
    else out << "    std::remove_cv_t<" << param.c << "> p" << id << "{};\n";
    out << "    if (";
    if (param.nullable) out << "arg" << id << " && ";
    out << "xb_get_" << param.conversion << "(interp, arg" << id << ", p" << id
        << ") != TCL_OK) return TCL_ERROR;\n";
  }
  const auto& result = binding.result;
  out << "    ";
  if (result.conversion != "void") out << "auto result = ";
  out << "::" << function.name << '(';
  for (size_t j = 0; j < binding.params.size(); ++j) {
    if (j) out << ", ";
    const auto& param = binding.params[j];
    if (param.conversion == "string" && param.nullable) out << "arg" << j << " ? ";
    out << 'p' << j;
    if (param.conversion == "string") {
      out << ".data()";
      if (param.nullable) out << " : nullptr";
    }
  }
  out << ");\n";

  if (result.conversion == "void") {
    out << "    Tcl_ResetResult(interp);\n";
  } else {
    if (result.conversion == "string" || result.conversion == "pointer") {
      if (result.require_nonnull) {
        out << "    if (!result) return xb_error(interp, \"xbind: " << function.name
            << " returned NULL\");\n";
      } else {
        out << "    if (!result) {\n"
            << (result.nullable ? "        Tcl_SetObjResult(interp, Tcl_NewListObj(0, nullptr));\n"
                                : "        Tcl_ResetResult(interp);\n")
            << "        return TCL_OK;\n    }\n";
      }
    }
    out << "    Tcl_Obj* value = xb_put_" << result.conversion << "(interp, result);\n";
    if (result.conversion == "string") out << "    if (!value) return TCL_ERROR;\n";
    if (result.nullable) out << "    value = Tcl_NewListObj(1, &value);\n";
    out << "    Tcl_SetObjResult(interp, value);\n";
  }
  out << "    return TCL_OK;\n}\n";
}
} // namespace

std::string emit_tcl(const Manifest& manifest, const std::string& root) {
  detail::check_direct_link(manifest, "Tcl");
  const auto& target = detail::require_target(manifest, "Tcl");
  detail::check_c_abi(manifest, target);
  if (manifest.headers.empty()) throw std::runtime_error("Tcl bindings require C headers for signature checks");
  const auto types = detail::target_types(manifest, target, root);
  auto package = option(target.options, "package");
  if (package.empty()) package = manifest.name;
  static const std::regex identifier("[A-Za-z][A-Za-z_0-9]*");
  if (!std::regex_match(package, identifier)) throw std::runtime_error("invalid Tcl package name: " + package);
  static const std::regex version("[0-9]+(\\.[0-9]+)*([ab][0-9]+)?");
  if (!std::regex_match(manifest.version, version))
    throw std::runtime_error("invalid Tcl package version: " + manifest.version);
  auto initializer = package;
  for (auto& ch : initializer)
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
  initializer.front() = static_cast<char>(initializer.front() - 'a' + 'A');

  bool strings = false;
  bool integers = false;
  bool pointers = false;
  const auto collect = [&](const std::string& c, const Options& opts, bool returning) {
    auto type = lower(types, c, opts, returning);
    strings |= type.conversion == "string";
    integers |= type.conversion == "integer";
    pointers |= type.conversion == "pointer";
    return type;
  };
  std::vector<Binding> bindings;
  for (const auto& function : manifest.functions) {
    Binding binding{collect(function.returns, function.options, true), {}};
    for (const auto& param : function.params)
      binding.params.push_back(collect(param.c_type, param.options, false));
    bindings.push_back(std::move(binding));
  }
  std::ostringstream out;
  out << "/* Generated by XBind. Compile as C++20 with Tcl 8.6 headers and link Tcl's stub library. */\n"
      << "#ifndef USE_TCL_STUBS\n#define USE_TCL_STUBS\n#endif\n"
      << "#include <tcl.h>\n#if TCL_MAJOR_VERSION != 8 || TCL_MINOR_VERSION != 6\n"
      << "#error \"XBind Tcl stubs require the Tcl 8.6 SDK\"\n#endif\n"
      << "#include <charconv>\n#include <climits>\n#include <cmath>\n"
      << "#include <cstdint>\n#include <cstring>\n#include <limits>\n";
  if (integers) out << "#include <tclTomMath.h>\n#include <tclTomMathDecls.h>\n";
  out << emit_check(manifest) << tcl_runtime;
  if (integers) out << tcl_integer_runtime;
  if (strings) out << tcl_string_runtime;
  if (pointers) out << tcl_pointer_runtime;
  for (size_t i = 0; i < bindings.size(); ++i)
    emit_command(out, manifest.functions[i], bindings[i], i);
  out << "} // namespace\n"
      << "\nextern \"C\" DLLEXPORT int " << initializer << "_Init(Tcl_Interp* interp) {\n"
      << "    if (!Tcl_InitStubs(interp, \"8.6\", 0)) return TCL_ERROR;\n";
  if (integers) out << "    if (!Tcl_TomMath_InitStubs(interp, \"8.6\")) return TCL_ERROR;\n";
  out << "    Tcl_Namespace* ns = Tcl_CreateNamespace(interp, \"::" << package << "\", nullptr, nullptr);\n"
      << "    if (!ns) return TCL_ERROR;\n";
  for (size_t i = 0; i < bindings.size(); ++i)
    out << "    if (!Tcl_CreateObjCommand(interp, \"::" << package << "::" << manifest.functions[i].name
        << "\", xb_command_" << i << ", nullptr, nullptr)) {\n"
        << "        Tcl_DeleteNamespace(ns);\n        return TCL_ERROR;\n    }\n";
  out << "    if (Tcl_PkgProvide(interp, \"" << package << "\", \"" << manifest.version << "\") != TCL_OK) {\n"
      << "        Tcl_DeleteNamespace(ns);\n        return TCL_ERROR;\n    }\n"
      << "    return TCL_OK;\n}\n";
  return out.str();
}
} // namespace xbind::codegen
