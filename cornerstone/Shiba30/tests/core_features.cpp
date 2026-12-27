#include <shiba30/frontend_manifest.hpp>
#include <shiba30/frontend_providers.hpp>
#include <shiba30_features.h>
#include <shiba30_lua.h>
#include <shiba30_semantic.h>
#include <cassert>
#include <cstring>
#include <memory>
#include <string>
using namespace shiba30::frontend;

static int word(sh_context* c, const sh_request* r, void*) {
    const std::string text(static_cast<const char*>(r->data), r->size);
    sh_node node{"word", text.c_str(), 0, r->size, nullptr, 0};
    auto id = sh_add(c, SH_AST, &node);
    return id != SH_NONE && sh_set_root(c, SH_AST, id);
}
static int discard(void*, const void*, size_t) { return 1; }

int main() {
    assert(sh_provider_abi_version() == SH_PROVIDER_ABI_VERSION);
    assert(sh_has_capability("core") && sh_has_capability("parser.tria"));
    assert(sh_has_capability("language.c23") == SHIBA30_ENABLE_C23);
    assert(sh_has_capability("script.lua") == SHIBA30_ENABLE_LUA);
    assert(sh_has_capability("script.tcl") == SHIBA30_ENABLE_TCL);
    assert(sh_has_capability("native.plugins") == SHIBA30_ENABLE_NATIVE_PLUGINS);
    assert(sh_has_capability("parser.external") == SHIBA30_ENABLE_EXTERNAL_PARSERS);
    assert(!sh_has_capability(nullptr) && !sh_has_capability("unknown"));
    const auto release = &sh_free;
    std::unique_ptr<sh_context, decltype(release)> c(sh_new_core(), release);
    assert(c && std::string(sh_language_selected(c.get())) == "none");
    assert(std::string(sh_preparer_selected(c.get())) == "identity");
    assert(std::string(sh_semantic_selected(c.get())) == "none");
    assert(sh_register(c.get(), SH_LANGUAGE, "word", word, nullptr));
    assert(sh_set_language(c.get(), "word"));
    sh_options raw{};
    const char* text="word";
    assert(sh_compile(c.get(), text, std::strlen(text), "input.word", &raw));
    assert(sh_semantic_status(c.get()) == SH_SEMANTIC_NOT_RUN);
    if (!SHIBA30_ENABLE_C23) {
        assert(!sh_set_language(c.get(), "c23"));
        assert(!sh_set_preparer(c.get(), "c23"));
        assert(!sh_parse_c(c.get(), text, std::strlen(text), "input.c"));
    }
    char err[128]{};
    const sh_script_data script{"test", "", "", 1, nullptr, "", 0};
    if (!SHIBA30_ENABLE_LUA) {
        assert(!sh_lua("print('x')", &script, discard, nullptr, err, sizeof err));
        assert(std::string(err).find("unavailable") != std::string::npos);
        assert(!sh_lua_stage(c.get(), SH_ANALYZE, ""));
    }
    if (!SHIBA30_ENABLE_TCL) {
        assert(!sh_tcl("puts x", &script, discard, nullptr, err, sizeof err));
        assert(std::string(err).find("unavailable") != std::string::npos);
    }
    if (!SHIBA30_ENABLE_NATIVE_PLUGINS)
        assert(!sh_load_shard(c.get(), "nonexistent"));
    // The full profile registry is independently usable without the C23 native
    // implementation or either interpreter.
    auto r = standard_registry();
    assert(r.compile("pascal", "program Test; var x: integer; begin x:=2 end.").ok());
    assert(r.compile("scheme", "(define x 1) (+ x 2)").ok());
    auto bare = language_neutral_registry();
    bare.add_service({"word.parser", role::parser, {}, [](sh_context* x) {
        return sh_register(x, SH_LANGUAGE, "word", word, nullptr) && sh_set_language(x, "word");
    }});
    profile p; p.name = "word"; p.base = "ShibaCore"; p.services[role::parser] = "word.parser";
    bare.add_profile(p);
    auto result = bare.compile("word", "non-C syntax");
    assert(result.ok() && result.semantic_status() == SH_SEMANTIC_NOT_RUN);
    if (SHIBA30_ENABLE_C23) assert(r.compile("c23", "int x;").ok());
    else {
        bool fail=false;
        try { (void)r.resolve("c23"); } catch (const profile_error&) { fail=true; }
        assert(fail);
    }
}
