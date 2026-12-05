/*
 * tests/sdk/kernel.cpp - standalone tests for the millstone kernel binding.
 *
 * The test links against `src/sdk/kernel.cpp` only.  The intrinsic and
 * diagnostics registries are provided by Jasper and Quartz, so this file
 * supplies weak fallbacks: when the real translation units are part of the
 * link their strong definitions win, and when the test is built on its own
 * the fallbacks keep it self-contained.
 */
#include "internal.hpp"

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

/* ------------------------------------------------------------------ */
/* Weak SDK fallbacks (overridden by the real registries when linked). */
/* ------------------------------------------------------------------ */

extern "C" {

__attribute__((weak)) tilly_diagnostics_t *tilly_diagnostics_create(void) {
    return new (std::nothrow) tilly_diagnostics();
}

__attribute__((weak)) void tilly_diagnostics_destroy(tilly_diagnostics_t *diagnostics) {
    delete diagnostics;
}

__attribute__((weak)) int tilly_diagnostics_error(tilly_diagnostics_t *,
                                                  const char *, tilly_span_t,
                                                  const char *, ...) {
    return 1;
}

__attribute__((weak)) tilly_intrin_t *
tilly_intrin_registry_create(tilly_diagnostics_t *diagnostics) {
    auto *registry = new (std::nothrow) tilly_intrin();
    if (registry != nullptr)
        registry->diagnostics = diagnostics;
    return registry;
}

__attribute__((weak)) void tilly_intrin_registry_destroy(tilly_intrin_t *registry) {
    delete registry;
}

__attribute__((weak)) tilly_status_t
tilly_intrin_register(tilly_intrin_t *registry, const tilly_intrin_desc_t *descriptor) {
    if (registry == nullptr || descriptor == nullptr || descriptor->name.data == nullptr)
        return TILLY_INVALID_ARGUMENT;
    const std::string_view name = tilly_detail::as_view(descriptor->name);
    for (const auto &entry : registry->entries)
        if (entry->name == name)
            return TILLY_REJECT;
    auto entry = std::make_unique<tilly_intrin_entry>();
    entry->name = std::string(name);
    entry->signature = std::string(tilly_detail::as_view(descriptor->signature));
    entry->pub = *descriptor;
    entry->pub.name = tilly_detail::view(entry->name);
    entry->pub.signature = tilly_detail::view(entry->signature);
    registry->entries.push_back(std::move(entry));
    return TILLY_OK;
}

__attribute__((weak)) tilly_status_t
tilly_intrin_unregister(tilly_intrin_t *registry, tilly_string_t name) {
    if (registry == nullptr)
        return TILLY_INVALID_ARGUMENT;
    const std::string_view wanted = tilly_detail::as_view(name);
    for (auto it = registry->entries.begin(); it != registry->entries.end(); ++it) {
        if ((*it)->name == wanted) {
            registry->entries.erase(it);
            return TILLY_OK;
        }
    }
    return TILLY_NOT_FOUND;
}

__attribute__((weak)) const tilly_intrin_desc_t *
tilly_intrin_lookup(const tilly_intrin_t *registry, tilly_string_t name) {
    if (registry == nullptr)
        return nullptr;
    const std::string_view wanted = tilly_detail::as_view(name);
    for (const auto &entry : registry->entries)
        if (entry->name == wanted)
            return &entry->pub;
    return nullptr;
}

__attribute__((weak)) size_t tilly_intrin_count(const tilly_intrin_t *registry) {
    return registry ? registry->entries.size() : 0;
}

__attribute__((weak)) const tilly_intrin_desc_t *
tilly_intrin_at(const tilly_intrin_t *registry, size_t index) {
    if (registry == nullptr || index >= registry->entries.size())
        return nullptr;
    return &registry->entries[index]->pub;
}

} /* extern "C" */

namespace {

std::string shell_quote(const std::string &text) {
    std::string quoted;
    quoted.push_back('\'');
    for (const char c : text) {
        if (c == '\'')
            quoted += "'\\''";
        else
            quoted.push_back(c);
    }
    quoted.push_back('\'');
    return quoted;
}

std::string repository_root() {
    const std::string file = __FILE__;
    const std::string suffix = "tests/sdk/kernel.cpp";
    if (file.size() >= suffix.size() &&
        file.compare(file.size() - suffix.size(), suffix.size(), suffix) == 0) {
        std::string root = file.substr(0, file.size() - suffix.size());
        while (!root.empty() && root.back() == '/')
            root.pop_back();
        return root.empty() ? "." : root;
    }
    return std::filesystem::current_path().string();
}

bool intrinsic_named(const tilly_intrin_t *intrinsics, const char *name) {
    return tilly_intrin_lookup(intrinsics, tilly_string_t{name, std::strlen(name)}) !=
           nullptr;
}

void test_catalogue_parser() {
    const char *text =
        "(interface 1\n"
        "  (target \"x86_64-linux-gnu\")\n"
        "  (data-model LP64)\n"
        "  (function \"kernel_demo_add\" (linkage external) (storage none)\n"
        "    (definition defined) (calling-convention sysv))\n"
        "  (function \"kernel_demo_hidden\" (linkage internal) (storage static)\n"
        "    (definition defined))\n"
        "  (function \"kernel_demo_close\" (linkage external) (storage extern)\n"
        "    (definition declaration))\n"
        "  (native-analysis 1 (relation \"(function \\\"not-a-declaration\\\")\"))\n"
        "  (note \"(function \\\"decoy\\\" (linkage external))\")\n"
        ")\n";
    const tilly_string_t catalogue{text, std::strlen(text)};

    assert(tilly_kernel_catalogue_count(catalogue) == 2);
    assert(tilly_kernel_catalogue_count(tilly_string_t{nullptr, 0}) == 0);

    tilly_string_t name{};
    assert(tilly_kernel_catalogue_symbol(catalogue, 0, &name) == 1);
    assert(std::string_view(name.data, name.size) == "kernel_demo_add");
    assert(tilly_kernel_catalogue_symbol(catalogue, 1, &name) == 1);
    assert(std::string_view(name.data, name.size) == "kernel_demo_close");
    assert(tilly_kernel_catalogue_symbol(catalogue, 2, &name) == 0);
    assert(tilly_kernel_catalogue_symbol(catalogue, 99, &name) == 0);
    assert(tilly_kernel_catalogue_symbol(catalogue, 0, nullptr) == 0);
}

void test_registry_lifecycle(tilly_diagnostics_t *diagnostics,
                             tilly_intrin_t *intrinsics) {
    assert(tilly_kernel_registry_create(diagnostics, nullptr) == nullptr);

    tilly_kernel_registry_t *registry =
        tilly_kernel_registry_create(diagnostics, intrinsics);
    assert(registry != nullptr);
    assert(tilly_kernel_count(registry) == 0);
    assert(tilly_kernel_at(registry, 0) == nullptr);
    assert(tilly_kernel_library(registry) == nullptr);

    /* No library yet: a catalogue bind without a path is an argument error. */
    assert(tilly_kernel_bind_catalogue(registry, tilly_string_t{nullptr, 0}, nullptr) ==
           TILLY_INVALID_ARGUMENT);
    assert(tilly_kernel_bind_library(registry, nullptr) == TILLY_INVALID_ARGUMENT);

    assert(tilly_kernel_count(nullptr) == 0);
    assert(tilly_kernel_at(nullptr, 0) == nullptr);
    assert(tilly_kernel_library(nullptr) == nullptr);
    tilly_kernel_registry_destroy(nullptr);
    tilly_kernel_registry_destroy(registry);
}

void test_shared_binding(tilly_diagnostics_t *diagnostics,
                         const std::string &library_path) {
    tilly_intrin_t *intrinsics = tilly_intrin_registry_create(diagnostics);
    assert(intrinsics != nullptr);
    tilly_kernel_registry_t *registry =
        tilly_kernel_registry_create(diagnostics, intrinsics);
    assert(registry != nullptr);

    const tilly_status_t status =
        tilly_kernel_bind_library(registry, library_path.c_str());
    assert(status == TILLY_OK);
    assert(tilly_kernel_library(registry) != nullptr);
    assert(tilly_kernel_count(registry) >= 15);

    bool saw_compiler = false;
    bool saw_syscall = false;
    for (size_t i = 0; i < tilly_kernel_count(registry); ++i) {
        const tilly_kernel_symbol_t *symbol = tilly_kernel_at(registry, i);
        assert(symbol != nullptr);
        assert(symbol->struct_size == sizeof(tilly_kernel_symbol_t));
        assert(symbol->name.data != nullptr && symbol->name.size != 0);
        assert(symbol->signature.data != nullptr && symbol->signature.size != 0);
        assert((symbol->flags & TILLY_KERNEL_RAW) != 0);
        assert(symbol->address != nullptr);

        const std::string_view name(symbol->name.data, symbol->name.size);
        if (name == "kernel.peg.compile")
            saw_compiler = true;
        if (name == "kernel.syscall.read") {
            saw_syscall = true;
            assert((symbol->flags & TILLY_KERNEL_HOST) != 0);
        }
    }
    assert(saw_compiler && saw_syscall);
    assert(tilly_kernel_at(registry, tilly_kernel_count(registry)) == nullptr);

    /* Raw symbols are discoverable but not directly invocable. */
    const tilly_intrin_desc_t *descriptor = tilly_intrin_lookup(
        intrinsics, tilly_string_t{"kernel.peg.compile", 18});
    assert(descriptor != nullptr);
    assert((descriptor->flags & TILLY_INTRIN_KERNEL) != 0);
    assert(descriptor->invoke == nullptr);
    assert((descriptor->flags & TILLY_INTRIN_PURE) != 0);

    const tilly_intrin_desc_t *host = tilly_intrin_lookup(
        intrinsics, tilly_string_t{"kernel.syscall.read", 19});
    assert(host != nullptr);
    assert((host->flags & TILLY_INTRIN_HOST) != 0);

    /* A second bind is rejected rather than silently replacing the table. */
    assert(tilly_kernel_bind_library(registry, library_path.c_str()) == TILLY_REJECT);

    tilly_kernel_registry_destroy(registry);
    tilly_intrin_registry_destroy(intrinsics);
}

/* A shim that exports the versioned table is the curated kernel surface: the
 * declaration interface is verification metadata, so libc and raw millstone
 * declarations are not re-exposed as separate kernels. */
void test_catalogue_with_table(tilly_diagnostics_t *diagnostics,
                               const std::string &library_path) {
    tilly_intrin_t *intrinsics = tilly_intrin_registry_create(diagnostics);
    assert(intrinsics != nullptr);
    tilly_kernel_registry_t *registry =
        tilly_kernel_registry_create(diagnostics, intrinsics);
    assert(registry != nullptr);

    const char *text =
        "(interface 1\n"
        "  (target \"x86_64-linux-gnu\")\n"
        "  (function \"mulib_peg_compile\" (linkage external) (storage none)\n"
        "    (definition defined))\n"
        "  (function \"memcpy\" (linkage external) (storage none)\n"
        "    (definition defined))\n"
        ")\n";
    const tilly_string_t catalogue{text, std::strlen(text)};
    /* The count helpers report every external declaration in the document. */
    assert(tilly_kernel_catalogue_count(catalogue) == 2);

    assert(tilly_kernel_bind_catalogue(registry, catalogue, library_path.c_str()) ==
           TILLY_OK);
    assert(tilly_kernel_count(registry) >= 15);
    assert(!intrinsic_named(intrinsics, "kernel.memcpy"));
    assert(!intrinsic_named(intrinsics, "kernel.mulib_peg_compile"));
    assert(intrinsic_named(intrinsics, "kernel.peg.compile"));

    const tilly_kernel_symbol_t *first = tilly_kernel_at(registry, 0);
    assert(first != nullptr);
    assert(std::string_view(first->name.data, first->name.size) ==
           "kernel.peg.compile");
    /* Table rows keep their human-readable signature. */
    assert(std::string_view(first->signature.data, first->signature.size) !=
           "cephyr-interface");

    tilly_kernel_registry_destroy(registry);
    tilly_intrin_registry_destroy(intrinsics);
}

/* A table-less shim falls back to the millstone declarations the interface
 * proves; everything else in the interface is ignored. */
void test_catalogue_fallback(tilly_diagnostics_t *diagnostics,
                             const std::string &fallback_path) {
    tilly_intrin_t *intrinsics = tilly_intrin_registry_create(diagnostics);
    assert(intrinsics != nullptr);
    tilly_kernel_registry_t *registry =
        tilly_kernel_registry_create(diagnostics, intrinsics);
    assert(registry != nullptr);

    const char *text =
        "(interface 1\n"
        "  (function \"mulib_demo\" (linkage external) (storage none)\n"
        "    (definition defined))\n"
        "  (function \"memcpy\" (linkage external) (storage none)\n"
        "    (definition defined))\n"
        "  (function \"mulib_absent\" (linkage internal) (storage static)\n"
        "    (definition defined))\n"
        ")\n";
    const tilly_string_t catalogue{text, std::strlen(text)};
    assert(tilly_kernel_catalogue_count(catalogue) == 2);

    assert(tilly_kernel_bind_catalogue(registry, catalogue, fallback_path.c_str()) ==
           TILLY_OK);
    assert(tilly_kernel_count(registry) == 1);
    assert(intrinsic_named(intrinsics, "kernel.mulib_demo"));
    assert(!intrinsic_named(intrinsics, "kernel.memcpy"));
    assert(!intrinsic_named(intrinsics, "kernel.mulib_absent"));

    const tilly_kernel_symbol_t *symbol = tilly_kernel_at(registry, 0);
    assert(symbol != nullptr);
    assert(std::string_view(symbol->name.data, symbol->name.size) == "kernel.mulib_demo");
    assert(std::string_view(symbol->signature.data, symbol->signature.size) ==
           "cephyr-interface");
    assert((symbol->flags & TILLY_KERNEL_RAW) != 0);

    /* Re-binding the same catalogue is idempotent. */
    assert(tilly_kernel_bind_catalogue(registry, catalogue, fallback_path.c_str()) ==
           TILLY_OK);
    assert(tilly_kernel_count(registry) == 1);

    /* An unresolved millstone declaration is reported, not silently dropped. */
    tilly_intrin_t *other_intrinsics = tilly_intrin_registry_create(diagnostics);
    assert(other_intrinsics != nullptr);
    tilly_kernel_registry_t *missing =
        tilly_kernel_registry_create(diagnostics, other_intrinsics);
    assert(missing != nullptr);
    const char *unresolved =
        "(interface 1\n"
        "  (function \"mulib_missing\" (linkage external))\n"
        ")\n";
    assert(tilly_kernel_bind_catalogue(
               missing, tilly_string_t{unresolved, std::strlen(unresolved)},
               fallback_path.c_str()) == TILLY_NOT_FOUND);
    assert(tilly_kernel_count(missing) == 0);
    tilly_kernel_registry_destroy(missing);
    tilly_intrin_registry_destroy(other_intrinsics);

    /* A catalogue that names only internal functions proves nothing to bind. */
    const char *internal_only =
        "(interface 1\n"
        "  (function \"kernel_local_helper\" (linkage internal) (storage static))\n"
        ")\n";
    assert(tilly_kernel_bind_catalogue(
               registry, tilly_string_t{internal_only, std::strlen(internal_only)},
               fallback_path.c_str()) == TILLY_OK);
    assert(tilly_kernel_count(registry) == 1);

    tilly_kernel_registry_destroy(registry);
    tilly_intrin_registry_destroy(intrinsics);
}

bool build_shim(const std::string &root, std::string &library_path) {
    const std::string build_dir = root + "/build";
    std::error_code error;
    std::filesystem::create_directories(build_dir, error);
    library_path = build_dir + "/tilly-kernels.so";

    if (std::system("cc --version >/dev/null 2>&1") != 0) {
        std::fprintf(stderr,
                     "kernel tests: cc is unavailable, skipping the shared-object "
                     "binding checks\n");
        return false;
    }

    const std::string command = "cc -std=c11 -fPIC -shared -I " +
                                shell_quote(root + "/include") + " -I " +
                                shell_quote(root + "/../../millstone/kernels") + " " +
                                shell_quote(root + "/src/kernel_bind.c") + " -o " +
                                shell_quote(library_path);
    if (std::system(command.c_str()) != 0) {
        std::fprintf(stderr,
                     "kernel tests: could not build %s, skipping the shared-object "
                     "binding checks\n",
                     library_path.c_str());
        return false;
    }
    return true;
}

/* Builds a tiny shim with no versioned table, for the catalogue fallback. */
bool build_fallback_shim(const std::string &root, std::string &library_path) {
    const std::string build_dir = root + "/build";
    std::error_code error;
    std::filesystem::create_directories(build_dir, error);
    const std::string source = build_dir + "/tilly-kernels-fallback.c";
    {
        std::ofstream out(source);
        out << "int mulib_demo(int value) { return value + 1; }\n"
               "int other_helper(void) { return 0; }\n";
        if (!out)
            return false;
    }
    library_path = build_dir + "/tilly-kernels-fallback.so";
    const std::string command = "cc -std=c11 -fPIC -shared " +
                                shell_quote(source) + " -o " +
                                shell_quote(library_path);
    return std::system(command.c_str()) == 0;
}

} // namespace

int main() {
    test_catalogue_parser();

    tilly_diagnostics_t *diagnostics = tilly_diagnostics_create();
    assert(diagnostics != nullptr);

    tilly_intrin_t *intrinsics = tilly_intrin_registry_create(diagnostics);
    assert(intrinsics != nullptr);
    test_registry_lifecycle(diagnostics, intrinsics);
    tilly_intrin_registry_destroy(intrinsics);

    const std::string root = repository_root();
    std::string library_path;
    if (build_shim(root, library_path)) {
        test_shared_binding(diagnostics, library_path);
        test_catalogue_with_table(diagnostics, library_path);
        std::string fallback_path;
        if (build_fallback_shim(root, fallback_path)) {
            test_catalogue_fallback(diagnostics, fallback_path);
        } else {
            std::fprintf(stderr,
                         "kernel tests: could not build the table-less shim, "
                         "skipping the catalogue fallback checks\n");
        }
    }

    tilly_diagnostics_destroy(diagnostics);

    std::printf("kernel tests passed\n");
    return 0;
}
