#ifndef MLVM_CATALOG_SERVICES_HPP
#define MLVM_CATALOG_SERVICES_HPP

#include "../ir/compiler_detail.hpp"

namespace mlvm::ilkern::detail {

Value extension_compiler(std::string_view, std::string_view, const mlvm_k_value *);
Value concurrency_operations(std::string_view, std::string_view, const mlvm_k_value *);
Value foreign_interface(std::string_view, std::string_view, const mlvm_k_value *);
Value extension_phase_pipeline(const mlvm_k_value *);

inline bool has_catalog_services(std::string_view kernel)
{
    return kernel.starts_with("langsys.extcc.") || kernel.starts_with("langsys.ffi.") ||
           kernel.starts_with("langsys.concurrency.");
}

inline Value catalog_services(std::string_view kernel, std::string_view operation,
                              const mlvm_k_value *payload)
{
    const auto *source = data(payload);
    if (kernel.starts_with("langsys.extcc."))
        return extension_compiler(kernel.substr(sizeof("langsys.extcc.") - 1), operation, source);
    if (kernel.starts_with("langsys.ffi."))
        return foreign_interface(kernel.substr(sizeof("langsys.ffi.") - 1), operation, source);
    if (kernel.starts_with("langsys.concurrency."))
        return concurrency_operations(kernel.substr(sizeof("langsys.concurrency.") - 1), operation, source);
    return {};
}

} // namespace mlvm::ilkern::detail

#endif
