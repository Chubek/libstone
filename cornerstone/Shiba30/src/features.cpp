#include "internal.hpp"
#include "shiba30_features.h"

unsigned sh_provider_abi_version(void) { return SH_PROVIDER_ABI_VERSION; }
int sh_has_capability(const char *name) {
    if (!name) return 0;
    const string_view n(name);
    if (n == "core" || n == "parser.tria" || n == "ast.asdl") return 1;
    if (n == "language.c23") return SHIBA30_ENABLE_C23;
    if (n == "script.lua") return SHIBA30_ENABLE_LUA;
    if (n == "script.tcl") return SHIBA30_ENABLE_TCL;
    if (n == "native.plugins") return SHIBA30_ENABLE_NATIVE_PLUGINS;
    if (n == "parser.external") return SHIBA30_ENABLE_EXTERNAL_PARSERS;
    return 0;
}
sh_context *sh_new_core(void) {
    auto* c = sh_new();
    if (!c) return nullptr;
    if (c->protect([&]{
        c->language = "none";
        c->preparer = "identity";
        c->semanticProvider = "none";
        c->semanticAnalysis = false;
    })) return c;
    sh_free(c);
    return nullptr;
}
