#include "xbind_codegen.hpp"
#include "xbind_codegen_common.hpp"
#include "xbind_java_runtime.hpp"

#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace xbind::codegen {
namespace {
using namespace qamrpp;
using detail::option;

enum class Kind { Void, Integer, Floating, Boolean, String, Pointer };

struct Type {
  Kind kind;
  std::string c;
  std::string java;
  std::string jni;
  bool nullable = false;
  bool nonnull = false;
};

struct Binding {
  std::string method;
  Type result;
  std::vector<Type> params;
};

struct Bindings {
  std::string package;
  std::string class_name;
  std::string library;
  std::vector<Binding> methods;
  bool strings = false;
};

bool java_identifier(const std::string& name) {
  static const std::regex syntax("[A-Za-z_][A-Za-z_0-9]*");
  static const std::set<std::string> reserved{
      "_", "abstract", "assert", "boolean", "break", "byte", "case", "catch", "char",
      "class", "const", "continue", "default", "do", "double", "else", "enum", "extends",
      "false", "final", "finally", "float", "for", "goto", "if", "implements", "import", "instanceof",
      "int", "interface", "long", "native", "new", "null", "package", "private", "protected",
      "public", "record", "return", "sealed", "short", "static", "strictfp", "super", "switch",
      "synchronized", "this", "throw", "throws", "transient", "true", "try", "var", "void",
      "volatile", "while", "yield", "permits"};
  return std::regex_match(name, syntax) && !reserved.count(name);
}

bool java_package(const std::string& package) {
  if (package.empty()) return true;
  if (package == "java" || package.starts_with("java.")) return false;
  size_t start = 0;
  for (;;) {
    const auto end = package.find('.', start);
    if (!java_identifier(package.substr(start, end - start))) return false;
    if (end == package.npos) return true;
    start = end + 1;
  }
}

std::string jni_name(const std::string& name) {
  std::string escaped;
  for (const char c : name) {
    if (c == '_') escaped += "_1";
    else escaped += c == '.' ? '_' : c;
  }
  return escaped;
}

std::string c_spelling(const std::string& original, bool cpp = false) {
  std::string tokens;
  for (char c : original) {
    if (c == '*') tokens += " * ";
    else tokens += c;
  }
  std::istringstream input(tokens);
  std::string result;
  for (std::string word; input >> word;) {
    if (!result.empty()) result += ' ';
    result += cpp && word == "_Bool" ? "bool" : word;
  }
  return result;
}

Type lower(const std::map<std::string, Typedef>& types, const std::string& original,
           const Options& overrides, bool returning) {
  const auto c = c_spelling(original);
  auto entry = types.find(original);
  if (entry == types.end()) entry = types.find(c);
  if (entry == types.end()) throw std::runtime_error("unmapped Java type: " + c);
  auto opts = entry->second.options;
  for (const auto& [key, value] : overrides) opts[key] = value;
  const auto ownership = option(opts, "ownership");
  const auto direction = option(opts, "direction");
  const auto nullable = option(opts, "nullable");
  if (ownership == "out_string" || (!direction.empty() && direction != (returning ? "return" : "in")))
    throw std::runtime_error("Java out-buffer or direction lowering is not supported: " + c);

  const auto star = c.find('*');
  const auto& native = entry->second.native_type;
  if (native == "byte[]" || native == "bytes")
    throw std::runtime_error("Java byte arrays require a pointer-length contract: " + c);
  if (native == "String" || native == "string") {
    if (ownership != "borrowed" || (c != "const char *" && !(returning && c == "char *")))
      throw std::runtime_error("Java strings require borrowed const char * input or borrowed char pointer output: " + c);
    const auto encoding = option(opts, "encoding");
    if (!encoding.empty() && encoding != "utf8" && encoding != "utf-8")
      throw std::runtime_error("unsupported Java string encoding: " + encoding);
    return {Kind::String, c, "java.lang.String", "jstring", nullable == "true", nullable != "true"};
  }
  if (native == "opaque" || (native == "long" && star != c.npos)) {
    if (star == c.npos || c.find('*', star + 1) != c.npos ||
        (ownership != "opaque" && ownership != "borrowed"))
      throw std::runtime_error("Java opaque mapping requires a borrowed or unmanaged single pointer: " + c);
    return {Kind::Pointer, c_spelling(c, true), "long", "jlong", nullable == "true", nullable == "false"};
  }
  static const std::map<std::string, Kind> scalars{
      {"void", Kind::Void}, {"boolean", Kind::Boolean}, {"bool", Kind::Boolean},
      {"byte", Kind::Integer}, {"short", Kind::Integer}, {"int", Kind::Integer}, {"long", Kind::Integer},
      {"float", Kind::Floating}, {"double", Kind::Floating}};
  const auto scalar = scalars.find(native);
  if (scalar == scalars.end()) throw std::runtime_error("unsupported Java native type: " + native);
  const auto kind = scalar->second;
  if (!ownership.empty() || nullable == "true" || star != c.npos ||
      (kind == Kind::Void ? c != "void" || !returning : c == "void"))
    throw std::runtime_error("incompatible Java scalar or void mapping: " + c);
  const auto java = kind == Kind::Boolean ? "boolean" : native;
  return {kind, c_spelling(c, true), java, kind == Kind::Void ? "void" : "j" + java};
}

Bindings lower_bindings(const Manifest& m, const std::string& root) {
  detail::check_direct_link(m, "Java");
  const auto& target = detail::require_target(m, "Java");
  detail::check_c_abi(m, target);
  if (m.headers.empty()) throw std::runtime_error("Java bindings require C headers for signature checks");
  Bindings bindings{option(target.options, "package"), option(target.options, "class"), m.name + "_jni", {}};
  if (!java_package(bindings.package)) throw std::runtime_error("invalid Java package name: " + bindings.package);
  if (bindings.class_name.empty()) {
    bindings.class_name = m.name;
    if (!bindings.class_name.empty() && bindings.class_name[0] >= 'a' && bindings.class_name[0] <= 'z')
      bindings.class_name[0] = static_cast<char>(bindings.class_name[0] - 'a' + 'A');
  }
  if (!java_identifier(bindings.class_name) || bindings.class_name == "java")
    throw std::runtime_error("invalid Java class name: " + bindings.class_name);
  static const std::regex library("[A-Za-z_0-9][A-Za-z_0-9.-]*");
  if (m.name.empty() || !std::regex_match(bindings.library, library))
    throw std::runtime_error("invalid Java native library name: " + m.name);

  const auto types = detail::target_types(m, target, root);
  static const std::set<std::string> object_methods{
      "clone", "equals", "finalize", "getClass", "hashCode", "notify", "notifyAll", "toString", "wait"};
  for (const auto& f : m.functions) {
    if (!java_identifier(f.name) || object_methods.count(f.name))
      throw std::runtime_error("unsupported Java method name: " + f.name);
    Binding binding{f.name, lower(types, f.returns, f.options, true), {}};
    bindings.strings |= binding.result.kind == Kind::String;
    size_t slots = 0;
    for (const auto& p : f.params) {
      auto type = lower(types, p.c_type, p.options, false);
      slots += type.jni == "jlong" || type.jni == "jdouble" ? 2 : 1;
      bindings.strings |= type.kind == Kind::String;
      binding.params.push_back(std::move(type));
    }
    if (slots > 255) throw std::runtime_error("Java native method exceeds the JVM parameter limit: " + f.name);
    bindings.methods.push_back(std::move(binding));
  }
  return bindings;
}

void emit_throw(std::ostream& out, bool void_result, std::string_view type, std::string_view message,
                std::string_view indent) {
  out << indent << "xb_throw(env, \"java/lang/" << type << "\", \"xbind: " << message << "\");\n"
      << indent << (void_result ? "return;\n" : "return {};\n");
}

void emit_input(std::ostream& out, const Type& p, size_t index, bool void_result) {
  const auto id = std::to_string(index);
  if (p.kind == Kind::String) {
    out << "        std::string text" << id << ";\n";
    if (p.nonnull) {
      out << "        if (!arg" << id << ") {\n";
      emit_throw(out, void_result, "NullPointerException", "NULL C string argument", "            ");
      out << "        }\n";
    }
    out << "        if (";
    if (p.nullable) out << "arg" << id << " && ";
    out << "!xb_get_string(env, arg" << id << ", text" << id << ")) "
        << (void_result ? "return;\n" : "return {};\n")
        << "        const char* p" << id << " = arg" << id << " ? text" << id << ".c_str() : nullptr;\n";
    return;
  }
  out << "        std::remove_cv_t<" << p.c << "> p" << id;
  if (p.kind == Kind::Boolean) {
    out << " = arg" << id << " != JNI_FALSE;\n"
        << "        static_assert(std::is_same_v<decltype(p" << id << "), bool>);\n";
    return;
  }
  out << "{};\n        if (";
  if (p.kind == Kind::Pointer) {
    if (!p.nullable) out << "!arg" << id << " || ";
    out << "!xb_get_pointer";
  } else {
    out << "!xb_convert_" << (p.kind == Kind::Integer ? "integer" : "float");
  }
  out << "(arg" << id << ", p" << id << ")) {\n";
  emit_throw(out, void_result, "IllegalArgumentException",
             p.kind == Kind::Pointer ? "invalid opaque pointer argument" :
             p.kind == Kind::Integer ? "C integer argument out of range" : "C floating-point argument out of range",
             "            ");
  out << "        }\n";
}

void emit_result(std::ostream& out, const Type& result) {
  if (result.kind == Kind::Void) return;
  if (result.kind == Kind::String || result.kind == Kind::Pointer) {
    if (result.nonnull) {
      out << "        if (!native) {\n";
      emit_throw(out, false, "IllegalStateException", "C function returned NULL", "            ");
      out << "        }\n";
    }
    if (result.kind == Kind::String) out << "        return native ? xb_put_string(env, native) : nullptr;\n";
    else out << "        return xb_put_pointer(native);\n";
  } else if (result.kind == Kind::Boolean) {
    out << "        static_assert(std::is_same_v<decltype(native), bool>);\n"
        << "        return native ? JNI_TRUE : JNI_FALSE;\n";
  } else {
    const bool integer = result.kind == Kind::Integer;
    out << "        " << result.jni << " result{};\n"
        << "        if (!xb_convert_" << (integer ? "integer" : "float") << "(native, result)) {\n";
    emit_throw(out, false, "ArithmeticException",
               integer ? "C integer result out of range" : "C floating-point result out of range", "            ");
    out << "        }\n        return result;\n";
  }
}

void emit_method(std::ostream& out, const Binding& binding, const std::string& prefix) {
  const bool void_result = binding.result.kind == Kind::Void;
  out << "\nextern \"C\" JNIEXPORT " << binding.result.jni << " JNICALL " << prefix << jni_name(binding.method)
      << "(JNIEnv* env, jclass";
  for (size_t i = 0; i < binding.params.size(); ++i) out << ", " << binding.params[i].jni << " arg" << i;
  out << ") {\n    try {\n";
  for (size_t i = 0; i < binding.params.size(); ++i) emit_input(out, binding.params[i], i, void_result);
  out << "        ";
  if (!void_result) out << "auto native = ";
  out << "(::" << binding.method << ")(";
  for (size_t i = 0; i < binding.params.size(); ++i) {
    if (i) out << ", ";
    out << 'p' << i;
  }
  out << ");\n";
  emit_result(out, binding.result);
  out << "    } catch (const std::bad_alloc&) {\n";
  emit_throw(out, void_result, "OutOfMemoryError", "native allocation failed", "        ");
  out << "    } catch (...) {\n";
  emit_throw(out, void_result, "RuntimeException", "native call failed", "        ");
  out << "    }\n}\n";
}
} // namespace

std::string emit_java(const Manifest& manifest, const std::string& root) {
  const auto bindings = lower_bindings(manifest, root);
  const auto qualified = bindings.package.empty() ? bindings.class_name : bindings.package + '.' + bindings.class_name;
  const auto prefix = "Java_" + jni_name(qualified) + '_';
  std::ostringstream out;
  out << "/* Generated by XBind. Compile as C++20 with JNI and the native C library's headers. */\n"
      << "#include <jni.h>\n#include <bit>\n#include <cmath>\n#include <cstdint>\n"
      << "#include <limits>\n#include <new>\n#include <string>\n#include <vector>\n"
      << emit_check(manifest) << detail::java_runtime;
  if (bindings.strings) out << detail::java_string_runtime;
  out << "} // namespace\n";
  for (const auto& binding : bindings.methods) emit_method(out, binding, prefix);
  return out.str();
}

std::string emit_java_class(const Manifest& manifest, const std::string& root) {
  const auto bindings = lower_bindings(manifest, root);
  std::ostringstream out;
  out << "// Generated by XBind. Save as " << bindings.class_name << ".java.\n";
  if (!bindings.package.empty()) out << "package " << bindings.package << ";\n\n";
  out << "public final class " << bindings.class_name << " {\n"
      << "    static { java.lang.System.loadLibrary(\"" << bindings.library << "\"); }\n"
      << "    private " << bindings.class_name << "() {}\n";
  for (const auto& binding : bindings.methods) {
    out << "    public static native " << binding.result.java << ' ' << binding.method << '(';
    for (size_t i = 0; i < binding.params.size(); ++i) {
      if (i) out << ", ";
      out << binding.params[i].java << " arg" << i;
    }
    out << ");\n";
  }
  out << "}\n";
  return out.str();
}
} // namespace xbind::codegen
