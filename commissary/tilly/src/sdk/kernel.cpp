/*
 * kernel.cpp - bind millstone/kernels into the Tilly runtime.
 *
 * Two artefacts cooperate:
 *
 *   - `src/kernel_bind.c` is compiled by the host C compiler into a shared
 *     object that exports a versioned `tilly_kernel_table_v1`.
 *   - `src/kernel_manifest.c` is compiled by Cephyr with
 *     `--emit-interface=sexp`, producing a declaration catalogue of the same
 *     kernel symbols.
 *
 * `tilly_kernel_bind_library()` is the fast path: it dlsym()s the table and
 * registers every entry.  `tilly_kernel_bind_catalogue()` joins a catalogue
 * with a shim: when the shim exports the versioned table, that table is the
 * kernel surface and the declaration interface is verification metadata;
 * a table-less shim falls back to dlsym()ing the mulib_/tilly_kernel_
 * functions the interface proves.  `tilly_kernel_bind_cephyr()` runs Cephyr
 * to produce the catalogue on demand.
 *
 * Every kernel entry is registered as a Tilly intrinsic carrying
 * TILLY_INTRIN_KERNEL.  A TILLY_KERNEL_RAW symbol is registered with a NULL
 * invoke: the SDK exposes it for discovery and documentation, and
 * tilly_intrin_invoke() reports TILLY_UNSUPPORTED rather than guessing a
 * prototype.  A non-RAW entry is a genuine tilly_intrin_fn and is registered
 * with its address.
 */
#include "internal.hpp"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <string_view>
#include <vector>

#include <dlfcn.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {

using tilly_detail::as_view;
using tilly_detail::copy;
using tilly_detail::view;

using table_accessor_fn = const tilly_kernel_table_v1 *(*)();

/* A function declaration recovered from a Cephyr interface.  `offset` and
 * `length` locate the spelling in the caller's buffer so
 * tilly_kernel_catalogue_symbol() can return a borrowed slice; C identifiers
 * never need escapes, so the raw span is the decoded name. */
struct CatalogueFunction {
    std::string name;
    size_t offset = 0;
    size_t length = 0;
    bool external = false;
};

/* Closes a dlopen() handle unless it has been released into a registry. */
struct LibraryGuard {
    void *handle = nullptr;
    ~LibraryGuard() {
        if (handle != nullptr)
            ::dlclose(handle);
    }
    void *release() {
        void *released = handle;
        handle = nullptr;
        return released;
    }
};

bool is_space(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

/* A Cephyr interface declares every file-scope function it sees, including
 * libc and Tilly API entry points.  Only millstone kernels (and the Tilly
 * kernel accessors) belong in the kernel registry. */
bool is_kernel_symbol(const std::string &name) {
    return name.rfind("mulib_", 0) == 0 || name.rfind("tilly_kernel_", 0) == 0;
}

/* Scans `(function "name" ...)` forms in document order.  The linkage of a
 * form is the `(linkage external)` marker inside its own parentheses, so a
 * name mentioned in the trailing analysis relations is never mistaken for a
 * declaration. */
std::vector<CatalogueFunction> scan_catalogue(std::string_view text) {
    std::vector<CatalogueFunction> out;
    constexpr std::string_view marker = "(function";
    size_t pos = 0;
    while (pos < text.size()) {
        const char current = text[pos];
        /* Skip quoted atoms so a string that happens to contain a function
         * form (the interface embeds FactIR relations) is never misread. */
        if (current == '"') {
            ++pos;
            while (pos < text.size()) {
                if (text[pos] == '\\' && pos + 1 < text.size()) {
                    pos += 2;
                    continue;
                }
                if (text[pos] == '"') {
                    ++pos;
                    break;
                }
                ++pos;
            }
            continue;
        }
        if (current != '(' || text.substr(pos, marker.size()) != marker) {
            ++pos;
            continue;
        }

        size_t cursor = pos + marker.size();
        if (cursor < text.size() && !is_space(text[cursor]) && text[cursor] != '"') {
            ++pos;
            continue;
        }
        while (cursor < text.size() && is_space(text[cursor]))
            ++cursor;
        if (cursor >= text.size() || text[cursor] != '"') {
            ++pos;
            continue;
        }
        ++cursor;
        const size_t name_offset = cursor;
        std::string name;
        bool escaped = false;
        while (cursor < text.size() && text[cursor] != '"') {
            if (text[cursor] == '\\' && cursor + 1 < text.size()) {
                escaped = true;
                name.push_back(text[cursor + 1]);
                cursor += 2;
                continue;
            }
            name.push_back(text[cursor]);
            ++cursor;
        }
        if (cursor >= text.size())
            break; /* unterminated string */
        const size_t name_end = cursor;
        ++cursor;  /* closing quote */

        /* Find the matching close parenthesis, honouring strings. */
        size_t depth = 0;
        bool in_string = false;
        bool escape = false;
        size_t end = 0;
        bool closed = false;
        for (size_t i = pos; i < text.size(); ++i) {
            const char c = text[i];
            if (in_string) {
                if (escape)
                    escape = false;
                else if (c == '\\')
                    escape = true;
                else if (c == '"')
                    in_string = false;
                continue;
            }
            if (c == '"') {
                in_string = true;
            } else if (c == '(') {
                ++depth;
            } else if (c == ')') {
                if (depth > 0)
                    --depth;
                if (depth == 0) {
                    end = i;
                    closed = true;
                    break;
                }
            }
        }
        if (!closed)
            break;
        const std::string_view form = text.substr(cursor, end - cursor);
        if (!name.empty())
            out.push_back(CatalogueFunction{
                std::move(name), name_offset,
                escaped ? 0 : name_end - name_offset,
                form.find("(linkage external)") != std::string_view::npos});
        pos = end + 1;
    }
    return out;
}

void record_error(tilly_diagnostics_t *diagnostics, const char *code,
                  const std::string &message) {
    if (diagnostics)
        tilly_diagnostics_error(diagnostics, code, tilly_span_t{}, "%s",
                                message.c_str());
}

tilly_status_t fail(tilly_diagnostics_t *diagnostics, const char *code,
                    const std::string &message, tilly_status_t status) {
    record_error(diagnostics, code, message);
    return status;
}

/* Non-allocating failure reporting for catch blocks: building a std::string
 * there could throw a second bad_alloc out of the C ABI. */
tilly_status_t fail_literal(tilly_diagnostics_t *diagnostics, const char *code,
                            const char *message, tilly_status_t status) {
    if (diagnostics)
        tilly_diagnostics_error(diagnostics, code, tilly_span_t{}, "%s", message);
    return status;
}

/* Builds a kernel entry, registers the matching intrinsic, and hands ownership
 * to the caller.  `kernel_flags` are the TILLY_KERNEL_* bits from the table. */
tilly_status_t register_kernel_entry(tilly_kernel_registry_t *registry,
                                     std::unique_ptr<tilly_kernel_entry> entry,
                                     uint32_t kernel_flags, void *address) {
    entry->pub.struct_size = sizeof(tilly_kernel_symbol_t);
    entry->pub.name = view(entry->name);
    entry->pub.signature = view(entry->signature);
    entry->pub.flags = kernel_flags;
    entry->pub.address = address;

    tilly_intrin_desc_t descriptor{};
    descriptor.struct_size = sizeof(tilly_intrin_desc_t);
    descriptor.name = view(entry->name);
    descriptor.signature = view(entry->signature);
    descriptor.min_args = 0;
    descriptor.max_args = SIZE_MAX;
    descriptor.flags = TILLY_INTRIN_KERNEL;
    if (kernel_flags & TILLY_KERNEL_PURE)
        descriptor.flags |= TILLY_INTRIN_PURE;
    if (kernel_flags & TILLY_KERNEL_HOST)
        descriptor.flags |= TILLY_INTRIN_HOST;
    descriptor.invoke = (kernel_flags & TILLY_KERNEL_RAW)
                            ? nullptr
                            : reinterpret_cast<tilly_intrin_fn>(address);
    descriptor.user = nullptr;

    const tilly_status_t status =
        tilly_intrin_register(registry->intrinsics, &descriptor);
    if (status != TILLY_OK) {
        fail(registry->diagnostics, "tilly.kernel.register",
             "kernel symbol '" + entry->name + "' could not be registered",
             status);
        return status;
    }
    registry->entries.push_back(std::move(entry));
    return TILLY_OK;
}

/* Removes the entries registered since `first` from the intrinsic registry;
 * used to unwind a failed bind. */
void unregister_entries(tilly_kernel_registry_t *registry, size_t first) {
    for (size_t i = first; i < registry->entries.size(); ++i)
        tilly_intrin_unregister(registry->intrinsics, view(registry->entries[i]->name));
    registry->entries.resize(first);
}

std::string make_temp_file(const char *stem, bool &ok) {
    const char *dir = std::getenv("TMPDIR");
    if (!dir || !*dir)
        dir = "/tmp";
    std::string pattern = std::string(dir) + "/" + stem + "XXXXXX";
    std::vector<char> buffer(pattern.begin(), pattern.end());
    buffer.push_back('\0');
    const int fd = mkstemp(buffer.data());
    if (fd < 0) {
        ok = false;
        return std::string();
    }
    ::close(fd);
    ok = true;
    return std::string(buffer.data());
}

/* Returns `path` as an absolute path without requiring it to exist. */
std::string absolute_path(const char *path) {
    if (path[0] == '/')
        return std::string(path);
    char cwd[4096];
    if (::getcwd(cwd, sizeof(cwd)) == nullptr)
        return std::string(path);
    std::string result(cwd);
    if (result.back() != '/')
        result.push_back('/');
    result += path;
    return result;
}

bool toml_safe(const char *path) {
    for (const unsigned char *p = reinterpret_cast<const unsigned char *>(path);
         *p; ++p) {
        if (*p == '"' || *p == '\\' || *p < 0x20 || *p == 0x7f)
            return false;
    }
    return true;
}

} // namespace

extern "C" {

tilly_kernel_registry_t *tilly_kernel_registry_create(tilly_diagnostics_t *diagnostics,
                                                      tilly_intrin_t *intrinsics) {
    if (intrinsics == nullptr)
        return nullptr;
    try {
        auto *registry = new tilly_kernel_registry_t();
        registry->diagnostics = diagnostics;
        registry->intrinsics = intrinsics;
        return registry;
    } catch (...) {
        return nullptr;
    }
}

void tilly_kernel_registry_destroy(tilly_kernel_registry_t *registry) {
    if (registry == nullptr)
        return;
    try {
        if (registry->library != nullptr) {
            ::dlclose(registry->library);
            registry->library = nullptr;
        }
        delete registry;
    } catch (...) {
        /* Destructors must not propagate through the C ABI. */
    }
}

void *tilly_kernel_library(tilly_kernel_registry_t *registry) {
    return registry ? registry->library : nullptr;
}

size_t tilly_kernel_count(const tilly_kernel_registry_t *registry) {
    return registry ? registry->entries.size() : 0;
}

const tilly_kernel_symbol_t *tilly_kernel_at(const tilly_kernel_registry_t *registry,
                                             size_t index) {
    if (registry == nullptr || index >= registry->entries.size())
        return nullptr;
    return &registry->entries[index]->pub;
}

/* Registers the versioned table exported by `handle`.  Returns TILLY_OK with
 * `found == false` when the library exports no table.  Symbols that are
 * already registered by name are skipped, so binding a table after a
 * catalogue (or twice) stays idempotent. */
tilly_status_t register_table(tilly_kernel_registry_t *registry, void *handle,
                              bool &found) {
    found = false;
    void *raw = ::dlsym(handle, TILLY_KERNEL_TABLE_SYMBOL);
    if (raw == nullptr)
        return TILLY_OK;
    found = true;

    const tilly_kernel_table_v1 *table =
        reinterpret_cast<table_accessor_fn>(raw)();
    if (table == nullptr || table->struct_size < sizeof(tilly_kernel_table_v1)) {
        return fail(registry->diagnostics, "tilly.kernel.table",
                    "kernel table has an unexpected layout", TILLY_REJECT);
    }
    if (table->abi_version != TILLY_KERNEL_ABI_VERSION) {
        return fail(registry->diagnostics, "tilly.kernel.abi",
                    "kernel table ABI version " +
                        std::to_string(table->abi_version) + " is not " +
                        std::to_string(TILLY_KERNEL_ABI_VERSION),
                    TILLY_REJECT);
    }
    if (table->count > (1u << 16)) {
        return fail(registry->diagnostics, "tilly.kernel.limit",
                    "kernel table declares too many symbols", TILLY_LIMIT);
    }
    if (table->count != 0 && table->symbols == nullptr) {
        return fail(registry->diagnostics, "tilly.kernel.table",
                    "kernel table has no symbol array", TILLY_REJECT);
    }

    const size_t first = registry->entries.size();
    for (size_t i = 0; i < table->count; ++i) {
        const tilly_kernel_symbol_t &symbol = table->symbols[i];
        if (symbol.struct_size < sizeof(tilly_kernel_symbol_t) ||
            symbol.name.data == nullptr || symbol.name.size == 0) {
            unregister_entries(registry, first);
            return fail(registry->diagnostics, "tilly.kernel.symbol",
                        "kernel table contains an invalid symbol entry",
                        TILLY_REJECT);
        }
        /* Already exposed, for example by an earlier catalogue bind. */
        if (tilly_intrin_lookup(registry->intrinsics, symbol.name) != nullptr)
            continue;
        auto entry = std::make_unique<tilly_kernel_entry>();
        entry->name = copy(symbol.name);
        entry->signature = copy(symbol.signature);
        const tilly_status_t status =
            register_kernel_entry(registry, std::move(entry), symbol.flags,
                                  symbol.address);
        if (status != TILLY_OK) {
            unregister_entries(registry, first);
            return status;
        }
    }
    return TILLY_OK;
}

tilly_status_t tilly_kernel_bind_library(tilly_kernel_registry_t *registry,
                                         const char *path) {
    if (registry == nullptr)
        return TILLY_INVALID_ARGUMENT;
    if (path == nullptr || *path == '\0')
        return fail(registry->diagnostics, "tilly.kernel.path",
                    "a kernel library path is required", TILLY_INVALID_ARGUMENT);
    if (registry->library != nullptr)
        return fail(registry->diagnostics, "tilly.kernel.bound",
                    "a kernel library is already bound to this registry",
                    TILLY_REJECT);
    try {
        LibraryGuard guard;
        guard.handle = ::dlopen(path, RTLD_NOW | RTLD_LOCAL);
        if (guard.handle == nullptr) {
            const char *detail = ::dlerror();
            return fail(registry->diagnostics, "tilly.kernel.library",
                        std::string("cannot open kernel library: ") +
                            (detail ? detail : path),
                        TILLY_FAIL);
        }

        bool found = false;
        const tilly_status_t status = register_table(registry, guard.handle, found);
        if (status != TILLY_OK)
            return status;
        if (!found) {
            return fail(registry->diagnostics, "tilly.kernel.table",
                        std::string("kernel library does not export '") +
                            TILLY_KERNEL_TABLE_SYMBOL + "'",
                        TILLY_NOT_FOUND);
        }

        registry->library = guard.release();
        registry->library_path = path;
        return TILLY_OK;
    } catch (const std::bad_alloc &) {
        return fail_literal(registry->diagnostics, "tilly.kernel.memory",
                            "out of memory while binding kernel library",
                            TILLY_OUT_OF_MEMORY);
    } catch (...) {
        return fail_literal(registry->diagnostics, "tilly.kernel.bind",
                            "unexpected failure while binding kernel library",
                            TILLY_FAIL);
    }
}

tilly_status_t tilly_kernel_bind_catalogue(tilly_kernel_registry_t *registry,
                                           tilly_string_t catalogue,
                                           const char *library_path) {
    if (registry == nullptr || registry->intrinsics == nullptr)
        return TILLY_INVALID_ARGUMENT;
    if (catalogue.data == nullptr && catalogue.size != 0)
        return fail(registry->diagnostics, "tilly.kernel.catalogue",
                    "catalogue text is missing", TILLY_INVALID_ARGUMENT);
    try {
        const std::vector<CatalogueFunction> functions =
            scan_catalogue(as_view(catalogue));

        void *handle = registry->library;
        std::string opened_path;
        LibraryGuard guard;
        if (handle == nullptr) {
            if (library_path != nullptr && *library_path != '\0')
                opened_path = library_path;
            else
                opened_path = registry->library_path;
            if (opened_path.empty())
                return fail(registry->diagnostics, "tilly.kernel.path",
                            "a kernel library path is required to bind a catalogue",
                            TILLY_INVALID_ARGUMENT);
            guard.handle = ::dlopen(opened_path.c_str(), RTLD_NOW | RTLD_LOCAL);
            if (guard.handle == nullptr) {
                const char *detail = ::dlerror();
                return fail(registry->diagnostics, "tilly.kernel.library",
                            std::string("cannot open kernel library: ") +
                                (detail ? detail : opened_path.c_str()),
                            TILLY_FAIL);
            }
            handle = guard.handle;
        }

        /* A shim built by the host compiler exports the curated versioned
         * table; the catalogue then verifies the declarations but must not
         * re-expose every millstone C function as a separate kernel. */
        bool has_table = false;
        const tilly_status_t table_status = register_table(registry, handle, has_table);
        if (table_status != TILLY_OK)
            return table_status;
        if (has_table) {
            if (guard.handle != nullptr) {
                registry->library = guard.release();
                registry->library_path = opened_path;
            }
            return TILLY_OK;
        }

        const size_t first = registry->entries.size();
        size_t candidates = 0;
        size_t bound = 0;
        size_t skipped = 0;
        for (const CatalogueFunction &function : functions) {
            if (!function.external)
                continue;
            /* Skip libc/Tilly declarations silently: the interface is wider
             * than the kernel surface. */
            if (!is_kernel_symbol(function.name))
                continue;
            ++candidates;
            const std::string qualified = "kernel." + function.name;
            if (tilly_intrin_lookup(registry->intrinsics, view(qualified)) != nullptr) {
                ++skipped; /* already registered by an earlier bind */
                continue;
            }
            void *address = ::dlsym(handle, function.name.c_str());
            if (address == nullptr) {
                record_error(registry->diagnostics, "tilly.kernel.symbol",
                             "catalogue symbol '" + function.name +
                                 "' was not found in the kernel library");
                continue;
            }
            /* Skip functions already exposed by a table bind: the catalogue
             * and the table name the same native function differently.  Only
             * table entries are considered, so two catalogue aliases that
             * share an address keep both names. */
            bool present = false;
            for (const auto &entry : registry->entries) {
                if (entry->pub.address == address &&
                    as_view(entry->pub.signature) != "cephyr-interface") {
                    present = true;
                    break;
                }
            }
            if (present) {
                ++skipped;
                continue;
            }
            auto entry = std::make_unique<tilly_kernel_entry>();
            entry->name = qualified;
            entry->signature = "cephyr-interface";
            const tilly_status_t status = register_kernel_entry(
                registry, std::move(entry), TILLY_KERNEL_RAW, address);
            if (status != TILLY_OK) {
                unregister_entries(registry, first);
                return status;
            }
            ++bound;
        }

        if (bound == 0 && candidates != 0 && skipped == 0)
            return fail(registry->diagnostics, "tilly.kernel.catalogue",
                        "no catalogue symbol could be resolved from the kernel library",
                        TILLY_NOT_FOUND);
        if (guard.handle != nullptr) {
            registry->library = guard.release();
            registry->library_path = opened_path;
        }
        return TILLY_OK;
    } catch (const std::bad_alloc &) {
        return fail_literal(registry->diagnostics, "tilly.kernel.memory",
                            "out of memory while binding kernel catalogue",
                            TILLY_OUT_OF_MEMORY);
    } catch (...) {
        return fail_literal(registry->diagnostics, "tilly.kernel.bind",
                            "unexpected failure while binding kernel catalogue",
                            TILLY_FAIL);
    }
}

tilly_status_t tilly_kernel_bind_catalogue_file(tilly_kernel_registry_t *registry,
                                                const char *catalogue_path,
                                                const char *library_path) {
    if (registry == nullptr)
        return TILLY_INVALID_ARGUMENT;
    if (catalogue_path == nullptr || *catalogue_path == '\0')
        return fail(registry->diagnostics, "tilly.kernel.catalogue",
                    "a catalogue path is required", TILLY_INVALID_ARGUMENT);
    try {
        std::FILE *file = std::fopen(catalogue_path, "rb");
        if (file == nullptr)
            return fail(registry->diagnostics, "tilly.kernel.catalogue",
                        std::string("cannot read catalogue '") + catalogue_path +
                            "': " + std::strerror(errno),
                        TILLY_IO);
        std::string text;
        char chunk[4096];
        size_t read = 0;
        while ((read = std::fread(chunk, 1, sizeof(chunk), file)) != 0)
            text.append(chunk, read);
        const bool failed = std::ferror(file) != 0;
        std::fclose(file);
        if (failed)
            return fail(registry->diagnostics, "tilly.kernel.catalogue",
                        std::string("error while reading catalogue '") +
                            catalogue_path + "'",
                        TILLY_IO);
        return tilly_kernel_bind_catalogue(registry, view(text), library_path);
    } catch (const std::bad_alloc &) {
        return fail_literal(registry->diagnostics, "tilly.kernel.memory",
                            "out of memory while reading kernel catalogue",
                            TILLY_OUT_OF_MEMORY);
    } catch (...) {
        return fail_literal(registry->diagnostics, "tilly.kernel.bind",
                            "unexpected failure while reading kernel catalogue",
                            TILLY_FAIL);
    }
}

/* Both helpers report every external declaration in the interface, not just
 * the millstone kernels that tilly_kernel_bind_catalogue() accepts: a Cephyr
 * interface also declares libc and Tilly API functions, and callers use these
 * helpers to inspect the whole document. */
size_t tilly_kernel_catalogue_count(tilly_string_t catalogue) {
    try {
        size_t count = 0;
        for (const CatalogueFunction &function : scan_catalogue(as_view(catalogue)))
            if (function.external)
                ++count;
        return count;
    } catch (...) {
        return 0;
    }
}

int tilly_kernel_catalogue_symbol(tilly_string_t catalogue, size_t index,
                                   tilly_string_t *name) {
    if (name == nullptr)
        return 0;
    try {
        const std::vector<CatalogueFunction> functions =
            scan_catalogue(as_view(catalogue));
        size_t current = 0;
        for (const CatalogueFunction &function : functions) {
            if (!function.external)
                continue;
            if (current == index) {
                /* Borrowed from the caller's catalogue buffer. */
                if (catalogue.data == nullptr || function.length == 0)
                    return 0;
                name->data = catalogue.data + function.offset;
                name->size = function.length;
                return 1;
            }
            ++current;
        }
        return 0;
    } catch (...) {
        return 0;
    }
}

tilly_status_t tilly_kernel_bind_cephyr(tilly_kernel_registry_t *registry,
                                        const tilly_kernel_cephyr_options_t *options) {
    if (registry == nullptr || options == nullptr)
        return TILLY_INVALID_ARGUMENT;
    if (options->struct_size < sizeof(tilly_kernel_cephyr_options_t))
        return fail(registry->diagnostics, "tilly.kernel.options",
                    "cephyr options are smaller than the v1 layout",
                    TILLY_INVALID_ARGUMENT);
    if (options->source_path == nullptr || *options->source_path == '\0')
        return fail(registry->diagnostics, "tilly.kernel.source",
                    "a binding source path is required", TILLY_INVALID_ARGUMENT);
    try {
        const char *compiler = nullptr;
        if (options->cephyr_path != nullptr && *options->cephyr_path != '\0')
            compiler = options->cephyr_path;
        else if (const char *env = std::getenv("TILLY_CEPHYR"); env && *env)
            compiler = env;
        else
            compiler = "cephyr";

        /* Cephyr has no dedicated driver switches for the resource and Archon
         * roots; both live in the `[paths]` table of a configuration file.  A
         * temporary file carries them when the caller supplies either one. */
        std::string config_path;
        if (options->resource_root != nullptr || options->archon_root != nullptr) {
            bool ok = false;
            config_path = make_temp_file("tilly-cephyr-config-", ok);
            if (!ok)
                return fail(registry->diagnostics, "tilly.kernel.cephyr",
                            "cannot create a temporary Cephyr configuration",
                            TILLY_IO);
            std::FILE *config = std::fopen(config_path.c_str(), "wb");
            if (config == nullptr) {
                ::unlink(config_path.c_str());
                return fail(registry->diagnostics, "tilly.kernel.cephyr",
                            "cannot write the temporary Cephyr configuration",
                            TILLY_IO);
            }
            bool valid = true;
            std::fputs("[paths]\n", config);
            if (options->archon_root != nullptr) {
                if (!toml_safe(options->archon_root)) {
                    valid = false;
                } else {
                    const std::string root = absolute_path(options->archon_root);
                    std::fprintf(config, "archon_root = \"%s\"\n", root.c_str());
                }
            }
            if (options->resource_root != nullptr) {
                if (!toml_safe(options->resource_root)) {
                    valid = false;
                } else {
                    const std::string root = absolute_path(options->resource_root);
                    std::fprintf(config, "triple_dir = \"%s/triples\"\n", root.c_str());
                    std::fprintf(config, "stdlib_root = \"%s/stdlib\"\n", root.c_str());
                }
            }
            const bool wrote = std::ferror(config) == 0;
            std::fclose(config);
            if (!valid || !wrote) {
                ::unlink(config_path.c_str());
                return fail(registry->diagnostics, "tilly.kernel.options",
                            "the resource or Archon root contains unsupported characters",
                            TILLY_INVALID_ARGUMENT);
            }
        }

        /* Use the caller's catalogue path when given; otherwise mint one and
         * remove it on the way out. */
        std::string catalogue_path;
        bool owned_catalogue = false;
        if (options->catalogue_path != nullptr && *options->catalogue_path != '\0') {
            catalogue_path = options->catalogue_path;
        } else {
            catalogue_path = make_temp_file("tilly-kernel-catalogue-", owned_catalogue);
            if (!owned_catalogue) {
                if (!config_path.empty())
                    ::unlink(config_path.c_str());
                return fail(registry->diagnostics, "tilly.kernel.cephyr",
                            "cannot create a temporary catalogue file", TILLY_IO);
            }
        }

        std::vector<std::string> arguments;
        arguments.emplace_back(compiler);
        arguments.emplace_back("--emit-interface=sexp");
        if (!config_path.empty()) {
            arguments.emplace_back("--config");
            arguments.emplace_back(config_path);
        }
        for (size_t i = 0; i < options->include_dir_count; ++i) {
            const char *dir = options->include_dirs ? options->include_dirs[i] : nullptr;
            if (dir == nullptr || *dir == '\0')
                continue;
            arguments.emplace_back("-I");
            arguments.emplace_back(dir);
        }
        if (options->target != nullptr && *options->target != '\0') {
            arguments.emplace_back("--target");
            arguments.emplace_back(options->target);
        }
        arguments.emplace_back("-o");
        arguments.emplace_back(catalogue_path);
        arguments.emplace_back(options->source_path);

        std::vector<char *> argv;
        argv.reserve(arguments.size() + 1);
        for (std::string &argument : arguments)
            argv.push_back(argument.data());
        argv.push_back(nullptr);

        const pid_t child = ::fork();
        if (child < 0) {
            if (owned_catalogue)
                ::unlink(catalogue_path.c_str());
            if (!config_path.empty())
                ::unlink(config_path.c_str());
            return fail(registry->diagnostics, "tilly.kernel.cephyr",
                        std::string("cannot fork: ") + std::strerror(errno),
                        TILLY_FAIL);
        }
        if (child == 0) {
            /* Diagnostics from Cephyr share the process stderr. */
            ::execvp(argv[0], argv.data());
            _exit(127);
        }

        int status = 0;
        pid_t waited = -1;
        do {
            waited = ::waitpid(child, &status, 0);
        } while (waited < 0 && errno == EINTR);

        const bool succeeded = waited == child && WIFEXITED(status) &&
                               WEXITSTATUS(status) == 0;
        if (!succeeded) {
            std::string detail = "Cephyr failed";
            if (waited < 0)
                detail += std::string(": waitpid: ") + std::strerror(errno);
            else if (WIFSIGNALED(status))
                detail += ": terminated by signal " + std::to_string(WTERMSIG(status));
            else if (WIFEXITED(status))
                detail += ": exit status " + std::to_string(WEXITSTATUS(status));
            if (owned_catalogue)
                ::unlink(catalogue_path.c_str());
            if (!config_path.empty())
                ::unlink(config_path.c_str());
            return fail(registry->diagnostics, "tilly.kernel.cephyr", detail,
                        TILLY_FAIL);
        }
        if (!config_path.empty())
            ::unlink(config_path.c_str());

        const tilly_status_t bound = tilly_kernel_bind_catalogue_file(
            registry, catalogue_path.c_str(), options->library_path);
        if (owned_catalogue)
            ::unlink(catalogue_path.c_str());
        return bound;
    } catch (const std::bad_alloc &) {
        return fail_literal(registry->diagnostics, "tilly.kernel.memory",
                            "out of memory while running Cephyr",
                            TILLY_OUT_OF_MEMORY);
    } catch (...) {
        return fail_literal(registry->diagnostics, "tilly.kernel.cephyr",
                            "unexpected failure while running Cephyr",
                            TILLY_FAIL);
    }
}

} /* extern "C" */
