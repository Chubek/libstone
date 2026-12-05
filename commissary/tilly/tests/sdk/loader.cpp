/* loader tests - catalogue, bundle scanner, aliases and Lua rendering. */
#include "tilly/TillyCore.h"
#include "tilly/TillyDiagnostics.h"
#include "tilly/TillyLoader.h"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>

namespace {

tilly_string_t str(const char *text) {
    return tilly_string_t{text, std::strlen(text)};
}

tilly_string_t span(const std::string &text) {
    return tilly_string_t{text.data(), text.size()};
}

std::string text_of(tilly_string_t value) {
    return value.data ? std::string(value.data, value.size) : std::string();
}

const char *last_code(const tilly_diagnostics_t *diagnostics) {
    const size_t count = tilly_diagnostics_count(diagnostics, TILLY_SEVERITY_ERROR);
    if (count == 0) return "";
    const tilly_diagnostic_t *record = tilly_diagnostics_at(diagnostics, count - 1);
    return record && record->code ? record->code : "";
}

bool contains(const tilly_owned_string_t &text, const char *needle) {
    const std::string haystack(text.data ? text.data : "", text.size);
    return haystack.find(needle) != std::string::npos;
}

size_t find_in(const tilly_owned_string_t &text, const char *needle) {
    const std::string haystack(text.data ? text.data : "", text.size);
    return haystack.find(needle);
}

void test_catalogue() {
    tilly_loader_t *loader = tilly_loader_create(nullptr);
    assert(loader);

    std::string path = "std.alpha";
    std::string source = "return { value = 1 }";
    assert(tilly_loader_add_module(loader, span(path), span(source), TILLY_MODULE_FORMS) ==
           TILLY_OK);

    /* The loader owns copies: mutating the input must not change the entry. */
    path.assign("changed.path");
    source.assign("changed source");

    assert(tilly_loader_module_count(loader) == 1);
    const tilly_module_t *module = tilly_loader_module_at(loader, 0);
    assert(module);
    assert(module->struct_size == sizeof(tilly_module_t));
    assert(text_of(module->path) == "std.alpha");
    assert(text_of(module->source) == "return { value = 1 }");
    assert(module->kind == TILLY_MODULE_FORMS);
    assert(module->flags == 0);

    /* The public record borrows catalogue storage, which stays stable as more
     * modules are appended. */
    const char *borrowed = module->source.data;
    const size_t borrowed_size = module->source.size;
    assert(tilly_loader_add_module(loader, str("std.beta"), str("return {}"),
                                   TILLY_MODULE_FORMS) == TILLY_OK);
    assert(module->source.data == borrowed);
    assert(module->source.size == borrowed_size);

    const tilly_module_t *found = tilly_loader_find_module(loader, str("std.beta"));
    assert(found && text_of(found->source) == "return {}");
    assert(tilly_loader_find_module(loader, str("std.missing")) == nullptr);
    assert(tilly_loader_module_at(loader, 2) == nullptr);

    /* Embedded NUL bytes are preserved exactly. */
    std::string binary("a\0b", 3);
    assert(tilly_loader_add_module(loader, str("std.binary"), span(binary),
                                   TILLY_MODULE_FORMS) == TILLY_OK);
    const tilly_module_t *binary_module = tilly_loader_find_module(loader, str("std.binary"));
    assert(binary_module && binary_module->source.size == 3);
    assert(std::memcmp(binary_module->source.data, "a\0b", 3) == 0);

    tilly_diagnostics_t *diagnostics = tilly_diagnostics_create();
    assert(diagnostics);
    tilly_loader_t *strict = tilly_loader_create(diagnostics);
    assert(strict);
    assert(tilly_loader_add_module(strict, str("std.dup"), str("x"),
                                   TILLY_MODULE_FORMS) == TILLY_OK);
    assert(tilly_loader_add_module(strict, str("std.dup"), str("y"),
                                   TILLY_MODULE_FORMS) == TILLY_REJECT);
    assert(std::strcmp(last_code(diagnostics), "tilly.loader.duplicate") == 0);
    assert(tilly_loader_module_count(strict) == 1);

    /* Invalid arguments do not throw and do not mutate the catalogue. */
    assert(tilly_loader_add_module(nullptr, str("a"), str("b"), TILLY_MODULE_FORMS) ==
           TILLY_INVALID_ARGUMENT);
    assert(tilly_loader_add_module(loader, str(""), str("b"), TILLY_MODULE_FORMS) ==
           TILLY_REJECT);

    tilly_loader_destroy(strict);
    tilly_loader_destroy(loader);
    tilly_diagnostics_destroy(diagnostics);
}

void test_bundle() {
    const std::string bundle =
        "local modules = {}\n"
        "modules['std.alpha'] = (function()\n"
        "local forms = {}\n"
        "function forms.Add(a)\n"
        "  return a + 1\n"
        "end\n"
        "return { forms = forms }\n"
        "end)()\n"
        "some trailing scaffolding\n"
        "modules['std.beta'] = (function()\n"
        "return {}\n"
        "end)()\n";

    tilly_diagnostics_t *diagnostics = tilly_diagnostics_create();
    assert(diagnostics);
    tilly_loader_t *loader = tilly_loader_create(diagnostics);
    assert(loader);

    assert(tilly_loader_add_bundle(loader, bundle.data(), bundle.size()) == TILLY_OK);
    assert(tilly_loader_module_count(loader) == 2);

    const tilly_module_t *alpha = tilly_loader_module_at(loader, 0);
    const tilly_module_t *beta = tilly_loader_module_at(loader, 1);
    assert(alpha && beta);
    assert(text_of(alpha->path) == "std.alpha");
    assert(text_of(alpha->source) ==
           "local forms = {}\n"
           "function forms.Add(a)\n"
           "  return a + 1\n"
           "end\n"
           "return { forms = forms }\n");
    assert(text_of(beta->path) == "std.beta");
    assert(text_of(beta->source) == "return {}\n");
    assert(alpha->kind == TILLY_MODULE_FORMS);

    /* A duplicate inside a bundle is rejected with the catalogue code. */
    tilly_diagnostics_clear(diagnostics);
    assert(tilly_loader_add_bundle(loader, bundle.data(), bundle.size()) == TILLY_REJECT);
    assert(std::strcmp(last_code(diagnostics), "tilly.loader.duplicate") == 0);
    assert(tilly_loader_module_count(loader) == 2);

    /* Empty and malformed bundles are rejected and add nothing. */
    tilly_diagnostics_clear(diagnostics);
    assert(tilly_loader_add_bundle(loader, "", 0) == TILLY_REJECT);
    assert(std::strcmp(last_code(diagnostics), "tilly.loader.bundle") == 0);

    const std::string malformed =
        "modules['std.truncated'] = (function()\n"
        "return {}\n";
    tilly_diagnostics_clear(diagnostics);
    assert(tilly_loader_add_bundle(loader, malformed.data(), malformed.size()) ==
           TILLY_REJECT);
    assert(std::strcmp(last_code(diagnostics), "tilly.loader.bundle") == 0);
    assert(tilly_loader_module_count(loader) == 2);
    assert(tilly_loader_find_module(loader, str("std.truncated")) == nullptr);

    const std::string garbage = "not a bundle at all\n";
    assert(tilly_loader_add_bundle(loader, garbage.data(), garbage.size()) == TILLY_REJECT);

    /* A duplicate inside one bundle is atomic: nothing is inserted. */
    const std::string self_duplicate =
        "modules['std.once'] = (function()\nreturn {}\nend)()\n"
        "modules['std.once'] = (function()\nreturn {}\nend)()\n";
    tilly_diagnostics_clear(diagnostics);
    assert(tilly_loader_add_bundle(loader, self_duplicate.data(), self_duplicate.size()) ==
           TILLY_REJECT);
    assert(std::strcmp(last_code(diagnostics), "tilly.loader.duplicate") == 0);
    assert(tilly_loader_find_module(loader, str("std.once")) == nullptr);

    /* An empty module body is legal. */
    const std::string empty_body =
        "modules['std.empty'] = (function()\n"
        "end)()\n";
    assert(tilly_loader_add_bundle(loader, empty_body.data(), empty_body.size()) == TILLY_OK);
    const tilly_module_t *empty = tilly_loader_find_module(loader, str("std.empty"));
    assert(empty && empty->source.size == 0);

    tilly_loader_destroy(loader);
    tilly_diagnostics_destroy(diagnostics);
}

void test_symbol_packs() {
    tilly_loader_t *loader = tilly_loader_create(nullptr);
    assert(loader);

    assert(tilly_loader_add_symbol_pack(loader, str("symbols.literals.booleans"),
                                        str("return { decode = true }")) == TILLY_OK);
    assert(tilly_loader_add_symbol_pack(loader, str("symbols.literals.string"),
                                        str("return {}")) == TILLY_OK);

    /* Packs are not form modules. */
    assert(tilly_loader_module_count(loader) == 0);
    assert(tilly_loader_find_module(loader, str("symbols.literals.booleans")) == nullptr);
    assert(tilly_loader_symbol_pack_count(loader) == 2);

    const tilly_module_t *first = tilly_loader_symbol_pack_at(loader, 0);
    const tilly_module_t *second = tilly_loader_symbol_pack_at(loader, 1);
    assert(first && second);
    assert(text_of(first->path) == "symbols.literals.booleans");
    assert(first->kind == TILLY_MODULE_SYMBOL_PACK);
    assert(text_of(second->path) == "symbols.literals.string");
    assert(tilly_loader_symbol_pack_at(loader, 2) == nullptr);

    tilly_diagnostics_t *diagnostics = tilly_diagnostics_create();
    tilly_loader_t *strict = tilly_loader_create(diagnostics);
    assert(tilly_loader_add_symbol_pack(strict, str("symbols.literals.booleans"),
                                        str("a")) == TILLY_OK);
    assert(tilly_loader_add_symbol_pack(strict, str("symbols.literals.booleans"),
                                        str("b")) == TILLY_REJECT);
    assert(std::strcmp(last_code(diagnostics), "tilly.loader.duplicate") == 0);

    tilly_loader_destroy(strict);
    tilly_loader_destroy(loader);
    tilly_diagnostics_destroy(diagnostics);
}

void test_preludes_and_aliases() {
    const char *defaults[] = {"std.imperative.proc", "std.system.env", "std.types.core",
                              "std.expr.arithmetic", "std.data.sexpr"};
    tilly_diagnostics_t *diagnostics = tilly_diagnostics_create();
    assert(diagnostics);
    tilly_loader_t *loader = tilly_loader_create(diagnostics);
    assert(loader);

    for (const char *path : defaults)
        assert(tilly_loader_add_module(loader, str(path), str("return {}"),
                                       TILLY_MODULE_FORMS) == TILLY_OK);
    assert(tilly_loader_add_symbol_pack(loader, str("symbols.literals.booleans"),
                                        str("return {}")) == TILLY_OK);

    assert(tilly_loader_set_preludes(
               loader, str("Proc,Env,Type,Expr,SExpr,booleans")) == TILLY_OK);
    assert(text_of(tilly_loader_preludes(loader)) == "Proc,Env,Type,Expr,SExpr,booleans");
    assert(tilly_loader_bind_prelude_defaults(loader) == TILLY_OK);

    assert(tilly_loader_alias_count(loader) == 5);
    assert(text_of(tilly_loader_resolve(loader, str("Proc"))) == "std.imperative.proc");
    assert(text_of(tilly_loader_resolve(loader, str("Env"))) == "std.system.env");
    assert(text_of(tilly_loader_resolve(loader, str("Type"))) == "std.types.core");
    assert(text_of(tilly_loader_resolve(loader, str("Expr"))) == "std.expr.arithmetic");
    assert(text_of(tilly_loader_resolve(loader, str("SExpr"))) == "std.data.sexpr");
    /* Symbol packs are added, not aliased. */
    assert(text_of(tilly_loader_resolve(loader, str("booleans"))).empty());

    /* Prelude binding is idempotent. */
    assert(tilly_loader_bind_prelude_defaults(loader) == TILLY_OK);
    assert(tilly_loader_alias_count(loader) == 5);

    /* Unknown preludes name symbol packs; missing ones are NOT_FOUND. */
    tilly_diagnostics_clear(diagnostics);
    assert(tilly_loader_set_preludes(loader, str("Proc,integers")) == TILLY_OK);
    assert(tilly_loader_bind_prelude_defaults(loader) == TILLY_NOT_FOUND);
    assert(std::strcmp(last_code(diagnostics), "tilly.loader.prelude") == 0);

    assert(tilly_loader_add_symbol_pack(loader, str("symbols.literals.integers"),
                                        str("return {}")) == TILLY_OK);
    assert(tilly_loader_bind_prelude_defaults(loader) == TILLY_OK);

    /* Unknown alias and empty path. */
    assert(tilly_loader_resolve(loader, str("missing")).data == nullptr);
    assert(tilly_loader_bind(loader, str("X"), str("")) == TILLY_REJECT);
    assert(tilly_loader_bind(loader, str("X"), str("std.missing")) == TILLY_NOT_FOUND);
    assert(std::strcmp(last_code(diagnostics), "tilly.loader.module") == 0);

    /* An empty alias names the final dotted component. */
    assert(tilly_loader_bind(loader, str(""), str("std.types.core")) == TILLY_OK);
    assert(text_of(tilly_loader_resolve(loader, str("core"))) == "std.types.core");

    /* Rebinding the same pair is idempotent; a different path conflicts. */
    const size_t before = tilly_loader_alias_count(loader);
    assert(tilly_loader_bind(loader, str("core"), str("std.types.core")) == TILLY_OK);
    assert(tilly_loader_alias_count(loader) == before);
    assert(tilly_loader_bind(loader, str("core"), str("std.system.env")) == TILLY_REJECT);
    assert(std::strcmp(last_code(diagnostics), "tilly.loader.alias") == 0);

    /* Only form modules are aliasable. */
    assert(tilly_loader_bind(loader, str("P"), str("symbols.literals.booleans")) ==
           TILLY_NOT_FOUND);

    /* alias_at preserves insertion order. */
    assert(tilly_loader_alias_at(loader, 0, nullptr, nullptr) == 0);
    tilly_string_t alias{};
    tilly_string_t path{};
    assert(tilly_loader_alias_at(loader, 0, &alias, &path) == 1);
    assert(text_of(alias) == "Proc" && text_of(path) == "std.imperative.proc");
    assert(tilly_loader_alias_at(loader, before - 1, &alias, &path) == 1);
    assert(text_of(alias) == "core" && text_of(path) == "std.types.core");
    assert(tilly_loader_alias_at(loader, before, &alias, &path) == 0);

    tilly_loader_destroy(loader);
    tilly_diagnostics_destroy(diagnostics);
}

void test_render_lua() {
    tilly_loader_t *loader = tilly_loader_create(nullptr);
    assert(loader);

    assert(tilly_loader_add_module(loader, str("std.alpha"), str("return {a = 1}"),
                                   TILLY_MODULE_FORMS) == TILLY_OK);
    assert(tilly_loader_add_module(loader, str("weird'path"),
                                   str("local x = \"a\tb\"\n"), TILLY_MODULE_FORMS) ==
           TILLY_OK);
    assert(tilly_loader_add_symbol_pack(loader, str("symbols.literals.booleans"),
                                        str("return {b = 2}")) == TILLY_OK);
    assert(tilly_loader_set_preludes(loader, str("Proc,\"quoted\",line\nnext\ttab\x7f")) ==
           TILLY_OK);

    const std::string manifest = "{\n\"x\": \"a\\\\b\"}";
    tilly_owned_string_t rendered{};
    assert(tilly_loader_render_lua(loader, span(manifest), &rendered) == TILLY_OK);
    assert(rendered.owned && rendered.data && rendered.size > 0);
    assert(rendered.data[rendered.size] == '\0');

    assert(contains(rendered, "local modules = {}\n"));
    assert(contains(rendered, "modules['std.alpha'] = (function()\nreturn {a = 1}\nend)()\n"));
    /* Single quotes in a module key are escaped. */
    assert(contains(rendered, "modules['weird\\'path']"));
    /* A module body is Lua source and is emitted verbatim. */
    assert(contains(rendered, "modules['weird\\'path'] = (function()\nlocal x = \"a\tb\"\n"));
    /* Prelude and manifest strings escape quotes, backslashes, newlines, tabs
     * and control bytes with decimal escapes. */
    assert(contains(rendered, "local preludes = \"Proc,\\\"quoted\\\",line\\010next\\009tab\\127\"\n"));
    assert(contains(rendered, "local manifest_json = \"{\\010\\\"x\\\": \\\"a\\\\\\\\b\\\"}\"\n"));
    assert(contains(rendered, "end)()\n"));

    /* Form modules precede symbol packs; both are present. */
    const size_t alpha = find_in(rendered, "modules['std.alpha']");
    const size_t pack = find_in(rendered, "modules['symbols.literals.booleans']");
    assert(alpha != std::string::npos);
    assert(pack != std::string::npos);
    assert(alpha < pack);
    const size_t preludes = find_in(rendered, "local preludes = ");
    assert(preludes != std::string::npos && pack < preludes);

    /* No raw control bytes survived into the escaped prelude/manifest
     * literals (the module body is verbatim Lua on purpose). */
    const std::string raw(rendered.data, rendered.size);
    const size_t prelude_line = find_in(rendered, "local preludes = ");
    const size_t manifest_line = find_in(rendered, "local manifest_json = ");
    assert(prelude_line != std::string::npos && manifest_line != std::string::npos);
    const std::string escaped_tail = raw.substr(prelude_line);
    assert(escaped_tail.find('\t') == std::string::npos);
    assert(escaped_tail.find('\x7f') == std::string::npos);
    assert(escaped_tail.find("\\127") != std::string::npos);

    tilly_owned_string_destroy(&rendered);

    /* An empty manifest renders an empty string. */
    assert(tilly_loader_render_lua(loader, tilly_string_t{nullptr, 0}, &rendered) == TILLY_OK);
    assert(contains(rendered, "local manifest_json = \"\"\n"));
    tilly_owned_string_destroy(&rendered);

    assert(tilly_loader_render_lua(nullptr, span(manifest), &rendered) ==
           TILLY_INVALID_ARGUMENT);
    assert(rendered.data == nullptr && rendered.size == 0 && rendered.owned == 0);

    tilly_loader_destroy(loader);
}

} // namespace

int main() {
    test_catalogue();
    test_bundle();
    test_symbol_packs();
    test_preludes_and_aliases();
    test_render_lua();
    std::puts("loader tests passed");
    return 0;
}
