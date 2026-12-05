/* internal.hpp - private layout shared by the SDK translation units.
 *
 * The public headers expose opaque handles.  This file is the single place
 * that defines those handles so independently developed modules agree on the
 * layout.  It is not installed and is not part of the ABI.
 */
#ifndef TILLY_SDK_INTERNAL_HPP
#define TILLY_SDK_INTERNAL_HPP

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <deque>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "tilly/TillyCore.h"
#include "tilly/TillyDiagnostics.h"
#include "tilly/TillyDirective.h"
#include "tilly/TillyEnviron.h"
#include "tilly/TillyExecutor.h"
#include "tilly/TillyFFI.h"
#include "tilly/TillyFrontend.h"
#include "tilly/TillyIntrin.h"
#include "tilly/TillyKernel.h"
#include "tilly/TillyLoader.h"

namespace tilly_detail {

using Clock = std::chrono::steady_clock;

inline tilly_string_t view(const std::string &text) {
    return tilly_string_t{text.data(), text.size()};
}
inline tilly_string_t view(std::string_view text) {
    return tilly_string_t{text.data(), text.size()};
}
inline std::string_view as_view(tilly_string_t text) {
    return std::string_view(text.data ? text.data : "", text.size);
}
inline std::string copy(tilly_string_t text) { return std::string(as_view(text)); }

/* Stable storage for one diagnostic record. */
struct DiagnosticRecord {
    std::string code;
    std::string message;
    std::string source;
    tilly_diagnostic_t pub{};
};

struct FormOwned;

} // namespace tilly_detail

struct tilly_diagnostics {
    std::vector<std::unique_ptr<tilly_detail::DiagnosticRecord>> records;
    tilly_diag_sink_t sink{};
    bool has_sink = false;
    std::string source;
};

struct tilly_form {
    std::string head;
    std::string arguments;
    std::string payload;
    size_t offset = 0;
    std::vector<std::unique_ptr<tilly_form>> children;
    std::unique_ptr<tilly_forms> child_view;
};

struct tilly_forms {
    std::string source_name;  /* populated on the root forest */
    std::vector<const tilly_form *> items;
};

struct tilly_frontend {
    tilly_diagnostics_t *diagnostics = nullptr;
    std::string source;
    std::string source_name;
    std::vector<std::unique_ptr<tilly_form>> owned;
    std::unique_ptr<tilly_forms> forest;
    size_t error_offset = 0;
};

struct tilly_binding_entry {
    std::string name;
    std::string type_name;
    tilly_value_t value{};
    uint32_t flags = 0;
};

struct tilly_environ {
    tilly_environ_t *parent = nullptr;
    tilly_diagnostics_t *diagnostics = nullptr;
    std::vector<std::unique_ptr<tilly_binding_entry>> order;
    std::unordered_map<std::string, tilly_binding_entry *> index;

    tilly_binding_entry *find(std::string_view name);
    const tilly_binding_entry *find(std::string_view name) const;
};

struct tilly_frame {
    tilly_environ_t *globals = nullptr;
    tilly_diagnostics_t *diagnostics = nullptr;
    std::vector<std::unique_ptr<tilly_environ_t>> stack;
};

struct tilly_directive_entry {
    std::string name_space;
    std::string name;
    std::vector<std::string> option_names;
    std::vector<tilly_option_spec_t> options;
    tilly_directive_desc_t pub{};
};

struct tilly_directive {
    tilly_diagnostics_t *diagnostics = nullptr;
    std::vector<std::unique_ptr<tilly_directive_entry>> entries;
};

struct tilly_arg_storage {
    std::vector<tilly_arg_t> args;
    std::vector<std::string> names;
};

struct tilly_intrin_entry {
    std::string name;
    std::string signature;
    tilly_intrin_desc_t pub{};
};

struct tilly_intrin {
    tilly_diagnostics_t *diagnostics = nullptr;
    std::vector<std::unique_ptr<tilly_intrin_entry>> entries;
};

struct tilly_module_entry {
    std::string path;
    std::string source;
    tilly_module_t pub{};
};

struct tilly_loader {
    tilly_diagnostics_t *diagnostics = nullptr;
    std::vector<std::unique_ptr<tilly_module_entry>> modules;
    std::vector<std::unique_ptr<tilly_module_entry>> packs;
    std::string preludes;
    std::vector<std::pair<std::string, std::string>> aliases;
    std::vector<std::string> module_names_for_aliases;
    std::vector<std::string> domainlet_dirs;
};

struct tilly_kernel_entry {
    std::string name;
    std::string signature;
    tilly_kernel_symbol_t pub{};
};

struct tilly_kernel_registry {
    tilly_diagnostics_t *diagnostics = nullptr;
    tilly_intrin_t *intrinsics = nullptr;
    void *library = nullptr;
    std::string library_path;
    std::vector<std::unique_ptr<tilly_kernel_entry>> entries;
};

struct tilly_executor {
    tilly_diagnostics_t *diagnostics = nullptr;
    bool owns_diagnostics = false;
    tilly_loader_t *loader = nullptr;
    tilly_directive_t *directives = nullptr;
    tilly_intrin_t *intrinsics = nullptr;
    tilly_kernel_registry_t *kernels = nullptr;

    std::string engine;
    std::string library_bundle;
    std::string manifest_json;
    std::string preludes;

    std::unique_ptr<tilly_environ_t> globals;
    std::string output;
    const tilly_output_sink_t *sink = nullptr;
    void *sink_user = nullptr;
    void *host = nullptr;

    tilly_executor_mode_t mode = TILLY_MODE_CHECK;
    int exit_code = 0;
    size_t form_count = 0;
    size_t call_count = 0;
    size_t max_forms = 1u << 20;
    size_t max_call_depth = 256;
    size_t max_output_bytes = 64u << 20;
    size_t max_value_bytes = 16u << 20;
    void *runtime = nullptr; /* executor.cpp owns the host runtime */
    void *host_state = nullptr; /* host.cpp owns markup and scratch state */
};

struct tilly_ffi_library {
    void *handle = nullptr;
    std::string path;
};

namespace tilly_detail {

inline tilly_status_t fail(tilly_diagnostics_t *diagnostics, const char *code,
                           tilly_string_t message, tilly_status_t status) {
    if (diagnostics)
        tilly_diagnostics_error(diagnostics, code, tilly_span_t{},
                                "%.*s", static_cast<int>(message.size),
                                message.data ? message.data : "");
    return status;
}

inline tilly_string_t empty_string() { return tilly_string_t{nullptr, 0}; }

} // namespace tilly_detail

#endif /* TILLY_SDK_INTERNAL_HPP */
