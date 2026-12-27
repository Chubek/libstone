#ifndef SHIBA30_FEATURES_H
#define SHIBA30_FEATURES_H
#include "shiba30.h"
#ifdef __cplusplus
extern "C" {
#endif

#define SH_PROVIDER_ABI_VERSION 1u

/* Independent provider and build capability negotiation. Unknown names
 * return zero. Current names: core, language.c23, script.lua, script.tcl,
 * native.plugins, parser.external, parser.tria, ast.asdl. A compiled
 * capability is not authorization to run an untrusted provider. */
unsigned sh_provider_abi_version(void);
int sh_has_capability(const char *name);

/* Creates a context with identity preparation, no parser, no semantic model.
 * This is the preferred constructor for a language-neutral host. The old
 * sh_new() keeps its historical C23 defaults when that provider is compiled. */
sh_context *sh_new_core(void);

#ifdef __cplusplus
}
#endif
#endif
