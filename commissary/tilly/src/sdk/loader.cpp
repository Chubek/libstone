/* loader.cpp - deterministic module catalogue, bundle scanner and Lua prelude.
 *
 * The loader is a pure catalogue: it copies every path and body, never runs a
 * Lua chunk, and never depends on host state.  `add_bundle` recognises exactly
 * the wrapper emitted by `src/bundle.pl`:
 *
 *     modules['std.system.core'] = (function()
 *     <source lines>
 *     end)()
 *
 * and stores the captured lines as the module body.
 *
 * Owned strings returned by `render_lua` are allocated with malloc(), matching
 * the ownership convention of tilly_owned_string_destroy() in value.cpp.
 */
#include "internal.hpp"

#include "tilly/TillyLoader.h"

#include <cctype>
#include <cstdlib>
#include <fstream>
#include <new>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using tilly_detail::as_view;
using tilly_detail::view;

constexpr const char *kCodeDuplicate = "tilly.loader.duplicate";
constexpr const char *kCodeBundle = "tilly.loader.bundle";
constexpr const char *kCodePrelude = "tilly.loader.prelude";
constexpr const char *kCodeAlias = "tilly.loader.alias";
constexpr const char *kCodeModule = "tilly.loader.module";
constexpr const char *kCodeArgument = "tilly.loader.argument";
constexpr const char *kCodePath = "tilly.loader.path";

struct PreludeDefault {
    const char *name;
    const char *path;
};

constexpr PreludeDefault kDefaultPreludes[] = {
    {"Proc", "std.imperative.proc"},
    {"Env", "std.system.env"},
    {"Type", "std.types.core"},
    {"Expr", "std.expr.arithmetic"},
    {"SExpr", "std.data.sexpr"},
};

bool span_ok(tilly_string_t text) { return text.data != nullptr || text.size == 0; }

std::string_view span_view(tilly_string_t text) {
    return as_view(text);
}

bool same_path(const std::string &stored, std::string_view path) {
    return std::string_view(stored.data(), stored.size()) == path;
}

bool kind_valid(tilly_module_kind_t kind) {
    return kind == TILLY_MODULE_FORMS || kind == TILLY_MODULE_SYMBOL_PACK ||
           kind == TILLY_MODULE_SCHEMA || kind == TILLY_MODULE_ENGINE;
}

bool is_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
}

std::string_view trim(std::string_view text) {
    size_t begin = 0;
    size_t end = text.size();
    while (begin < end && is_space(static_cast<unsigned char>(text[begin]))) ++begin;
    while (end > begin && is_space(static_cast<unsigned char>(text[end - 1]))) --end;
    return text.substr(begin, end - begin);
}

tilly_status_t reject(tilly_diagnostics_t *diagnostics, const char *code,
                      const std::string &message, tilly_status_t status) {
    return tilly_detail::fail(diagnostics, code, view(message), status);
}

tilly_module_entry *find_in(const std::vector<std::unique_ptr<tilly_module_entry>> &entries,
                            std::string_view path) {
    for (const auto &entry : entries) {
        if (entry && same_path(entry->path, path)) return entry.get();
    }
    return nullptr;
}

tilly_module_entry *find_module(tilly_loader_t *loader, std::string_view path) {
    return find_in(loader->modules, path);
}

const tilly_module_entry *find_pack(const tilly_loader_t *loader, std::string_view path) {
    return find_in(loader->packs, path);
}

/* Builds a stable catalogue entry.  The public record borrows the entry's
 * strings, so it is filled in only after the copies exist. */
void publish(tilly_module_entry &entry, tilly_module_kind_t kind) {
    entry.pub = tilly_module_t{};
    entry.pub.struct_size = sizeof(tilly_module_t);
    entry.pub.path = view(entry.path);
    entry.pub.source = view(entry.source);
    entry.pub.kind = kind;
    entry.pub.flags = 0;
}

tilly_status_t add_entry(tilly_loader_t *loader,
                         std::vector<std::unique_ptr<tilly_module_entry>> &entries,
                         tilly_string_t path, tilly_string_t source,
                         tilly_module_kind_t kind) {
    if (!span_ok(path) || !span_ok(source)) {
        return reject(loader->diagnostics, kCodeArgument,
                      "module path and source must be valid byte spans",
                      TILLY_INVALID_ARGUMENT);
    }
    const std::string_view path_view = span_view(path);
    const std::string_view source_view = span_view(source);
    if (path_view.empty()) {
        return reject(loader->diagnostics, kCodePath, "module path must not be empty",
                      TILLY_REJECT);
    }
    if (!kind_valid(kind)) {
        return reject(loader->diagnostics, kCodeArgument, "unknown module kind",
                      TILLY_INVALID_ARGUMENT);
    }
    /* Modules and packs share the Lua `modules` key space, so a path may only
     * occur once across the whole catalogue. */
    if (find_in(loader->modules, path_view) || find_in(loader->packs, path_view)) {
        return reject(loader->diagnostics, kCodeDuplicate,
                      "duplicate module path '" + std::string(path_view) + "'",
                      TILLY_REJECT);
    }
    auto entry = std::make_unique<tilly_module_entry>();
    entry->path.assign(path_view.data(), path_view.size());
    entry->source.assign(source_view.data(), source_view.size());
    publish(*entry, kind);
    entries.push_back(std::move(entry));
    return TILLY_OK;
}

struct BundleModule {
    std::string path;
    std::string source;
};

bool starts_with(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() && text.compare(0, prefix.size(), prefix) == 0;
}

/* Splits a generated bundle into modules.  Returns false for a malformed
 * bundle; the caller decides whether an empty result is acceptable (it is
 * not: an empty bundle is malformed). */
bool scan_bundle(std::string_view data, std::vector<BundleModule> &out) {
    constexpr std::string_view prefix = "modules['";
    constexpr std::string_view marker = "'] = (function()";
    constexpr std::string_view terminator = "end)()";

    bool in_module = false;
    BundleModule current;

    size_t pos = 0;
    while (pos < data.size()) {
        const size_t eol = data.find('\n', pos);
        std::string_view line =
            eol == std::string_view::npos ? data.substr(pos) : data.substr(pos, eol - pos);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);

        if (!in_module) {
            if (starts_with(line, prefix)) {
                const size_t close = line.find(marker, prefix.size());
                if (close == std::string_view::npos || close <= prefix.size()) return false;
                current.path.assign(line.data() + prefix.size(), close - prefix.size());
                current.source.clear();
                if (current.path.empty()) return false;
                in_module = true;
            }
            /* Anything before the first module (or between modules) is the
             * generated file's scaffolding and is ignored. */
        } else if (trim(line) == terminator) {
            out.push_back(std::move(current));
            current = BundleModule{};
            in_module = false;
        } else {
            current.source.append(line.data(), line.size());
            current.source.push_back('\n');
        }

        if (eol == std::string_view::npos) break;
        pos = eol + 1;
    }
    return !in_module;
}

void append_escaped(std::string &out, std::string_view text, char quote) {
    out.push_back(quote);
    for (const unsigned char c : text) {
        if (c == static_cast<unsigned char>(quote) || c == '\\') {
            out.push_back('\\');
            out.push_back(static_cast<char>(c));
        } else if (c < 32 || c == 127) {
            out.push_back('\\');
            out.push_back(static_cast<char>('0' + (c / 100) % 10));
            out.push_back(static_cast<char>('0' + (c / 10) % 10));
            out.push_back(static_cast<char>('0' + c % 10));
        } else {
            out.push_back(static_cast<char>(c));
        }
    }
    out.push_back(quote);
}

void append_module_lua(std::string &out, const tilly_module_entry &entry) {
    out += "modules[";
    append_escaped(out, std::string_view(entry.path.data(), entry.path.size()), '\'');
    out += "] = (function()\n";
    out.append(entry.source.data(), entry.source.size());
    if (entry.source.empty() || entry.source.back() != '\n') out.push_back('\n');
    out += "end)()\n";
}

} // namespace

extern "C" {

tilly_loader_t *tilly_loader_create(tilly_diagnostics_t *diagnostics) {
    try {
        auto loader = std::make_unique<tilly_loader>();
        loader->diagnostics = diagnostics;
        return loader.release();
    } catch (...) {
        return nullptr;
    }
}

void tilly_loader_destroy(tilly_loader_t *loader) {
    try {
        delete loader;
    } catch (...) {
        /* A destructor must not propagate across the ABI. */
    }
}

tilly_status_t tilly_loader_add_module(tilly_loader_t *loader, tilly_string_t path,
                                       tilly_string_t source, tilly_module_kind_t kind) {
    if (!loader) return TILLY_INVALID_ARGUMENT;
    try {
        return add_entry(loader, loader->modules, path, source, kind);
    } catch (const std::bad_alloc &) {
        return reject(loader->diagnostics, kCodeDuplicate,
                      "out of memory while adding module", TILLY_OUT_OF_MEMORY);
    } catch (...) {
        return TILLY_FAIL;
    }
}

tilly_status_t tilly_loader_add_bundle(tilly_loader_t *loader, const char *bundle,
                                       size_t size) {
    if (!loader || (!bundle && size != 0)) return TILLY_INVALID_ARGUMENT;
    try {
        const std::string_view data(bundle ? bundle : "", size);
        std::vector<BundleModule> scanned;
        if (!scan_bundle(data, scanned) || scanned.empty()) {
            return reject(loader->diagnostics, kCodeBundle,
                          "bundle does not contain the generated module format",
                          TILLY_REJECT);
        }
        /* Validate the whole bundle before inserting anything so a malformed
         * or ambiguous bundle leaves the catalogue untouched. */
        for (size_t i = 0; i < scanned.size(); ++i) {
            const std::string_view path = scanned[i].path;
            bool duplicate = find_in(loader->modules, path) || find_in(loader->packs, path);
            for (size_t j = 0; !duplicate && j < i; ++j) {
                if (same_path(scanned[j].path, path)) duplicate = true;
            }
            if (duplicate) {
                return reject(loader->diagnostics, kCodeDuplicate,
                              "duplicate module path '" + scanned[i].path + "'", TILLY_REJECT);
            }
        }
        for (const BundleModule &module : scanned) {
            /* Symbol packs share the generated `modules` table but live in a
             * separate loader catalogue so prelude binding can find them. */
            const bool is_pack =
                module.path.rfind("symbols.literals.", 0) == 0;
            const tilly_status_t status =
                add_entry(loader, is_pack ? loader->packs : loader->modules,
                          view(module.path), view(module.source),
                          is_pack ? TILLY_MODULE_SYMBOL_PACK : TILLY_MODULE_FORMS);
            if (status != TILLY_OK) return status;
        }
        return TILLY_OK;
    } catch (const std::bad_alloc &) {
        return reject(loader->diagnostics, kCodeDuplicate,
                      "out of memory while adding bundle", TILLY_OUT_OF_MEMORY);
    } catch (...) {
        return TILLY_FAIL;
    }
}

tilly_status_t tilly_loader_add_symbol_pack(tilly_loader_t *loader, tilly_string_t name,
                                            tilly_string_t source) {
    if (!loader) return TILLY_INVALID_ARGUMENT;
    try {
        return add_entry(loader, loader->packs, name, source, TILLY_MODULE_SYMBOL_PACK);
    } catch (const std::bad_alloc &) {
        return reject(loader->diagnostics, kCodeDuplicate,
                      "out of memory while adding symbol pack", TILLY_OUT_OF_MEMORY);
    } catch (...) {
        return TILLY_FAIL;
    }
}

size_t tilly_loader_module_count(const tilly_loader_t *loader) {
    return loader ? loader->modules.size() : 0;
}

const tilly_module_t *tilly_loader_module_at(const tilly_loader_t *loader, size_t index) {
    if (!loader || index >= loader->modules.size()) return nullptr;
    const auto &entry = loader->modules[index];
    return entry ? &entry->pub : nullptr;
}

const tilly_module_t *tilly_loader_find_module(const tilly_loader_t *loader,
                                               tilly_string_t path) {
    if (!loader || !span_ok(path)) return nullptr;
    const auto *entry = find_in(loader->modules, span_view(path));
    return entry ? &entry->pub : nullptr;
}

size_t tilly_loader_symbol_pack_count(const tilly_loader_t *loader) {
    return loader ? loader->packs.size() : 0;
}

const tilly_module_t *tilly_loader_symbol_pack_at(const tilly_loader_t *loader,
                                                  size_t index) {
    if (!loader || index >= loader->packs.size()) return nullptr;
    const auto &entry = loader->packs[index];
    return entry ? &entry->pub : nullptr;
}

tilly_status_t tilly_loader_set_preludes(tilly_loader_t *loader, tilly_string_t preludes) {
    if (!loader || !span_ok(preludes)) return TILLY_INVALID_ARGUMENT;
    try {
        loader->preludes.assign(preludes.data ? preludes.data : "", preludes.size);
        return TILLY_OK;
    } catch (...) {
        return TILLY_FAIL;
    }
}

tilly_string_t tilly_loader_preludes(const tilly_loader_t *loader) {
    if (!loader) return tilly_detail::empty_string();
    return view(loader->preludes);
}

tilly_status_t tilly_loader_bind(tilly_loader_t *loader, tilly_string_t alias,
                                 tilly_string_t path) {
    if (!loader || !span_ok(alias) || !span_ok(path)) return TILLY_INVALID_ARGUMENT;
    try {
        const std::string_view path_view = span_view(path);
        if (path_view.empty()) {
            return reject(loader->diagnostics, kCodeAlias,
                          "cannot bind an alias to an empty module path", TILLY_REJECT);
        }

        std::string alias_name;
        const std::string_view alias_view = span_view(alias);
        if (alias_view.empty()) {
            const size_t dot = path_view.rfind('.');
            const std::string_view component =
                dot == std::string_view::npos ? path_view : path_view.substr(dot + 1);
            if (component.empty()) {
                return reject(loader->diagnostics, kCodeAlias,
                              "cannot derive an alias from path '" +
                                  std::string(path_view) + "'",
                              TILLY_REJECT);
            }
            alias_name.assign(component.data(), component.size());
        } else {
            alias_name.assign(alias_view.data(), alias_view.size());
        }

        const auto *module = find_module(loader, path_view);
        if (!module || module->pub.kind != TILLY_MODULE_FORMS) {
            return reject(loader->diagnostics, kCodeModule,
                          "module '" + std::string(path_view) + "' is not in the catalogue",
                          TILLY_NOT_FOUND);
        }

        for (const auto &bound : loader->aliases) {
            if (bound.first != alias_name) continue;
            if (same_path(bound.second, path_view)) return TILLY_OK;
            return reject(loader->diagnostics, kCodeAlias,
                          "alias '" + alias_name + "' already names '" + bound.second + "'",
                          TILLY_REJECT);
        }
        loader->aliases.emplace_back(std::move(alias_name), std::string(path_view));
        return TILLY_OK;
    } catch (const std::bad_alloc &) {
        return reject(loader->diagnostics, kCodeAlias,
                      "out of memory while binding alias", TILLY_OUT_OF_MEMORY);
    } catch (...) {
        return TILLY_FAIL;
    }
}

tilly_status_t tilly_loader_bind_prelude_defaults(tilly_loader_t *loader) {
    if (!loader) return TILLY_INVALID_ARGUMENT;
    try {
        std::string_view remaining(loader->preludes);
        while (!remaining.empty()) {
            const size_t comma = remaining.find(',');
            std::string_view token =
                comma == std::string_view::npos ? remaining : remaining.substr(0, comma);
            remaining = comma == std::string_view::npos ? std::string_view{}
                                                        : remaining.substr(comma + 1);
            token = trim(token);
            if (token.empty()) continue;

            bool bound = false;
            for (const PreludeDefault &known : kDefaultPreludes) {
                if (token != known.name) continue;
                const auto *module = find_module(loader, known.path);
                if (!module || module->pub.kind != TILLY_MODULE_FORMS) {
                    return reject(loader->diagnostics, kCodePrelude,
                                  "prelude '" + std::string(token) + "' requires module '" +
                                      known.path + "'",
                                  TILLY_NOT_FOUND);
                }
                const tilly_status_t status =
                    tilly_loader_bind(loader, view(token), view(module->path));
                if (status != TILLY_OK) return status;
                bound = true;
                break;
            }
            if (bound) continue;

            /* Every other prelude name is a symbol pack path: packs decode
             * literal tokens and are not imported as namespaces. */
            std::string pack_path = "symbols.literals.";
            pack_path.append(token.data(), token.size());
            if (!find_pack(loader, pack_path)) {
                return reject(loader->diagnostics, kCodePrelude,
                              "unknown prelude '" + std::string(token) + "'", TILLY_NOT_FOUND);
            }
        }
        return TILLY_OK;
    } catch (const std::bad_alloc &) {
        return reject(loader->diagnostics, kCodePrelude,
                      "out of memory while binding preludes", TILLY_OUT_OF_MEMORY);
    } catch (...) {
        return TILLY_FAIL;
    }
}

tilly_string_t tilly_loader_resolve(const tilly_loader_t *loader, tilly_string_t alias) {
    if (!loader || !span_ok(alias)) return tilly_detail::empty_string();
    try {
        const std::string_view name = span_view(alias);
        for (const auto &bound : loader->aliases) {
            if (same_path(bound.first, name)) return view(bound.second);
        }
        return tilly_detail::empty_string();
    } catch (...) {
        return tilly_detail::empty_string();
    }
}

size_t tilly_loader_alias_count(const tilly_loader_t *loader) {
    return loader ? loader->aliases.size() : 0;
}

int tilly_loader_alias_at(const tilly_loader_t *loader, size_t index, tilly_string_t *alias,
                          tilly_string_t *path) {
    if (alias) *alias = tilly_detail::empty_string();
    if (path) *path = tilly_detail::empty_string();
    if (!loader || index >= loader->aliases.size() || !alias || !path) return 0;
    try {
        *alias = view(loader->aliases[index].first);
        *path = view(loader->aliases[index].second);
        return 1;
    } catch (...) {
        return 0;
    }
}

tilly_status_t tilly_loader_render_lua(const tilly_loader_t *loader,
                                       tilly_string_t manifest_json,
                                       tilly_owned_string_t *out) {
    if (out) {
        out->data = nullptr;
        out->size = 0;
        out->owned = 0;
    }
    if (!loader || !out || !span_ok(manifest_json)) return TILLY_INVALID_ARGUMENT;
    try {
        std::string text;
        text.reserve(64 + loader->preludes.size() + as_view(manifest_json).size());
        text += "local modules = {}\n";
        for (const auto &entry : loader->modules) {
            if (entry) append_module_lua(text, *entry);
        }
        for (const auto &entry : loader->packs) {
            if (entry) append_module_lua(text, *entry);
        }
        text += "local preludes = ";
        append_escaped(text, loader->preludes, '"');
        text += "\nlocal manifest_json = ";
        append_escaped(text, as_view(manifest_json), '"');
        text.push_back('\n');

        char *buffer = static_cast<char *>(std::malloc(text.size() + 1));
        if (!buffer) {
            return reject(loader->diagnostics, kCodeArgument,
                          "out of memory while rendering Lua prelude", TILLY_OUT_OF_MEMORY);
        }
        if (!text.empty()) std::memcpy(buffer, text.data(), text.size());
        buffer[text.size()] = '\0';
        out->data = buffer;
        out->size = text.size();
        out->owned = 1;
        return TILLY_OK;
    } catch (const std::bad_alloc &) {
        return reject(loader->diagnostics, kCodeArgument,
                      "out of memory while rendering Lua prelude", TILLY_OUT_OF_MEMORY);
    } catch (...) {
        return TILLY_FAIL;
    }
}

} // extern "C"

/* -------------------------------------------------------------------------
 * Domainlets
 * ------------------------------------------------------------------------- */

namespace {

constexpr const char *kCodeDomainlet = "tilly.loader.domainlet";

std::string domainlet_file_name(std::string_view path) {
    /* "domainlets.geometry" -> "geometry";
     * "domainlets.shapes.planar" -> "shapes/planar". */
    std::string name(path.substr(std::string("domainlets.").size()));
    for (char &c : name) {
        if (c == '.') c = '/';
    }
    return name;
}

bool safe_domainlet_component(std::string_view name) {
    if (name.empty()) return false;
    if (name.find("..") != std::string_view::npos) return false;
    if (name.front() == '/') return false;
    for (unsigned char c : name) {
        if (!(std::isalnum(c) || c == '_' || c == '-' || c == '/' || c == '.')) return false;
    }
    return true;
}

} // namespace

extern "C" {

tilly_status_t tilly_loader_set_domainlet_path(tilly_loader_t *loader,
                                               tilly_string_t paths) {
    if (!loader || !span_ok(paths)) return TILLY_INVALID_ARGUMENT;
    loader->domainlet_dirs.clear();
    std::string_view text = span_view(paths);
    size_t start = 0;
    while (start <= text.size()) {
        const size_t comma = text.find(',', start);
        const size_t end = comma == std::string_view::npos ? text.size() : comma;
        std::string_view piece = trim(text.substr(start, end - start));
        if (!piece.empty()) loader->domainlet_dirs.emplace_back(piece);
        if (comma == std::string_view::npos) break;
        start = comma + 1;
    }
    return TILLY_OK;
}

tilly_status_t tilly_loader_add_domainlet_directory(tilly_loader_t *loader,
                                                    tilly_string_t directory) {
    if (!loader || !span_ok(directory)) return TILLY_INVALID_ARGUMENT;
    std::string_view piece = trim(span_view(directory));
    if (!piece.empty()) loader->domainlet_dirs.emplace_back(piece);
    return TILLY_OK;
}

size_t tilly_loader_domainlet_directory_count(const tilly_loader_t *loader) {
    return loader ? loader->domainlet_dirs.size() : 0;
}

tilly_string_t tilly_loader_domainlet_directory_at(const tilly_loader_t *loader,
                                                   size_t index) {
    if (!loader || index >= loader->domainlet_dirs.size())
        return tilly_string_t{nullptr, 0};
    const std::string &dir = loader->domainlet_dirs[index];
    return tilly_string_t{dir.data(), dir.size()};
}

tilly_status_t tilly_loader_load_domainlet(tilly_loader_t *loader,
                                           tilly_string_t path) {
    if (!loader || !span_ok(path)) return TILLY_INVALID_ARGUMENT;
    const std::string_view full = span_view(path);
    const std::string_view prefix = "domainlets.";
    if (full.rfind(prefix, 0) != 0 || full.size() == prefix.size())
        return TILLY_NOT_FOUND;
    if (find_module(loader, full)) return TILLY_OK;

    const std::string name = domainlet_file_name(full);
    if (!safe_domainlet_component(name)) {
        return reject(loader->diagnostics, kCodeDomainlet,
                      "invalid domainlet name '" + std::string(full) + "'",
                      TILLY_INVALID_ARGUMENT);
    }

    std::string searched;
    for (const std::string &dir : loader->domainlet_dirs) {
        const std::string candidate = dir + "/" + name + ".lua";
        std::ifstream input(candidate, std::ios::binary);
        if (!input) {
            if (!searched.empty()) searched += ", ";
            searched += candidate;
            continue;
        }
        std::ostringstream body;
        body << input.rdbuf();
        if (input.bad()) {
            if (!searched.empty()) searched += ", ";
            searched += candidate;
            continue;
        }
        std::string source = "local tilly_domainlet_dir = ";
        append_escaped(source, dir, '"');
        source += "\n" + body.str();
        const tilly_status_t status =
            add_entry(loader, loader->modules, view(full),
                      tilly_string_t{source.data(), source.size()}, TILLY_MODULE_FORMS);
        if (status != TILLY_OK) return status;
        return TILLY_OK;
    }

    std::string message = "domainlet '" + std::string(full) + "' not found";
    if (!searched.empty()) message += "; searched " + searched;
    if (loader->domainlet_dirs.empty())
        message += "; set TILLY_DOMAINLET_PATH to a comma-separated directory list";
    return reject(loader->diagnostics, kCodeDomainlet, message, TILLY_NOT_FOUND);
}

} // extern "C"
