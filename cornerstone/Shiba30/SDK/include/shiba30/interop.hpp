#pragma once

// Tourchstone interoperability, as an optional Shiba30 frontend SDK.
// Export signatures are explicitly declared by trusted host code, never
// inferred from ELF/PE names or addresses.
#include <shiba30/frontend_core.hpp>
#include <filesystem>
#include <variant>

namespace shiba30::interop {
struct interop_error : shiba30::error { using shiba30::error::error; };

enum class value_kind { void_, boolean, i8, u8, i16, u16, i32, u32, i64, u64, f32, f64 };
using value = std::variant<std::monostate,bool,int8_t,uint8_t,int16_t,uint16_t,
                           int32_t,uint32_t,int64_t,uint64_t,float,double>;
value_kind type_of(const value&) noexcept;
const char* type_name(value_kind);
value_kind parse_type(std::string_view);

struct signature {
    value_kind result=value_kind::void_;
    std::vector<value_kind> parameters;
    std::string abi="host"; // explicit Tourchstone ABI name, or host
};

enum class export_kind { scalar, handler, pass, semantic };
struct export_spec {
    std::string symbol;
    export_kind kind=export_kind::scalar;
    signature scalar_signature{};
};
struct module_spec {
    std::string name, language;
    std::filesystem::path library;
    bool allow_execution=false; // offline-only unless explicitly opted in
    std::vector<export_spec> exports;
};
struct module_inspection {
    std::string path, format, architecture, abi;
    bool native_compatible=false;
    // A symbol match checks a defined, exported dynamic function only;
    // it does not establish that the C signature is actually implemented.
    std::map<std::string,bool> function_matches;
};
struct abi_slot {
    std::string location; // gpr, fpr, stack, void
    int reg=-1;
    size_t stack_offset=0,size=0,field_offset=0;
};
struct call_layout {
    std::string abi;
    bool native_execution=false;
    size_t stack_bytes=0;
    int gpr_used=0,fpr_used=0;
    std::vector<std::vector<abi_slot>> arguments;
    std::vector<abi_slot> result;
};
call_layout inspect_layout(const signature&);

// The foreign_function keeps its module and fixed-signature invocation
// interface alive. Calls take/return owning scalar values. No unchecked
// conversions, pointers, heap ownership or varargs cross this boundary.
class foreign_function {
    struct impl;
    std::shared_ptr<impl> data_;
    explicit foreign_function(std::shared_ptr<impl> d):data_(std::move(d)){}
    friend class registry;
public:
    const signature& declaration() const;
    call_layout layout() const;
    value invoke(const std::vector<value>&) const;
};

// Configuration only: trust_module declares an exact canonical file,
// explicit exports and policy, and does NOT load it. inspect is offline.
// bind is the explicit host-side scalar invocation access point. Services
// are immutable declarations; they load/retain modules only during their
// translation-scoped installer and obey the native context policy.
class registry {
    std::map<std::string,std::shared_ptr<const module_spec>> modules_;
    std::shared_ptr<const module_spec> find(std::string_view) const;
public:
    void trust_module(module_spec);
    module_inspection inspect(std::string_view module) const;
    foreign_function bind(std::string_view module,std::string_view symbol) const;
    frontend::service hook_service(std::string service_name,std::string_view module,
        std::string_view symbol,sh_hook hook,std::string hook_name,
        std::vector<std::string> dependencies={}) const;
    frontend::service pass_service(std::string service_name,std::string_view module,
        std::string_view symbol,sh_phase phase,std::vector<std::string> dependencies={}) const;
    frontend::service semantic_service(std::string service_name,std::string_view module,
        std::string_view symbol,std::string model_name,
        std::vector<std::string> dependencies={}) const;
    // A native pass may also define a named first-class pipeline stage, with
    // an explicit artifact contract and placement. Anchor must be builtin or
    // registered by an earlier service, not an as-yet-uninstalled plan.
    frontend::service stage_service(std::string service_name,std::string_view module,
        std::string_view symbol,std::string stage_name,frontend::artifact_level level,
        std::string anchor,bool after,std::vector<std::string> dependencies={}) const;
};

// Export declarations for the actual Tourchstone XBind and dynidl tools.
// Scalar-only: unsupported declarations fail explicitly; opaque native
// frontend callbacks are never disguised as scalar IDL methods.
// The caller supplies real header(s) and target names for XBind.
std::string xbind_spec(const module_spec&,std::vector<std::string> headers,
                       std::vector<std::string> targets);
std::string dynidl_spec(const module_spec&);
} // namespace shiba30::interop
