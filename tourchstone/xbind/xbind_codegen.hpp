#ifndef XBIND_CODEGEN_HPP
#define XBIND_CODEGEN_HPP

#include "xbind_qamrpp.hpp"

namespace xbind::codegen {
// Deterministic, target-neutral spec IR. This does not imply header parsing.
std::string dump_ir(const qamrpp::Manifest& manifest);
// Compile the returned C++20 translation unit to verify exact C signatures.
std::string emit_check(const qamrpp::Manifest& manifest);
// Lua 5.4 scalar/string/explicit opaque-pointer bindings via DomLuaBind.
std::string emit_lua(const qamrpp::Manifest& manifest, const std::string& root);
// Direct-link CPython and CRuby extensions through their respective DomBind APIs.
std::string emit_python(const qamrpp::Manifest& manifest, const std::string& root);
std::string emit_ruby(const qamrpp::Manifest& manifest, const std::string& root);
// Direct-link Go cgo source and Rust FFI declarations.
std::string emit_go(const qamrpp::Manifest& manifest, const std::string& root);
std::string emit_rust(const qamrpp::Manifest& manifest, const std::string& root);
// OCaml native stubs and corresponding ML declarations.
std::string emit_ocaml(const qamrpp::Manifest& manifest, const std::string& root);
std::string emit_ocaml_ml(const qamrpp::Manifest& manifest, const std::string& root);
// Standard ML of New Jersey bindings.
std::string emit_smlnj(const qamrpp::Manifest& manifest, const std::string& root);
std::string emit_smlnj_c(const qamrpp::Manifest& manifest, const std::string& root);
// Crystal lib declarations for the native C ABI.
std::string emit_crystal(const qamrpp::Manifest& manifest, const std::string& root);
// Free Pascal cdecl units.
std::string emit_pascal(const qamrpp::Manifest& manifest, const std::string& root);
// Tcl 8.6 loadable C++ extension.
std::string emit_tcl(const qamrpp::Manifest& manifest, const std::string& root);
// D extern(C) module.
std::string emit_d(const qamrpp::Manifest& manifest, const std::string& root);
// Java JNI C++ stubs and the matching Java class declaring native methods.
std::string emit_java(const qamrpp::Manifest& manifest, const std::string& root);
std::string emit_java_class(const qamrpp::Manifest& manifest, const std::string& root);
// Node-API C++ addon.
std::string emit_nodejs(const qamrpp::Manifest& manifest, const std::string& root);
}

#endif
