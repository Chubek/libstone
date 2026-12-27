#pragma once
#include <shiba30/frontend.hpp> // retain the header-only facade for existing callers
#include <filesystem>
namespace shiba30::frontend {
/* Load the shipped language manifests alongside the language-neutral core.
 * Profiles whose required build capabilities are disabled are omitted. */
registry standard_registry();
/* Parse a strict YAML manifest into a trial registry, resolving the resulting
 * profile before publishing it. Relative paths resolve against the manifest.
 * Providers and scripts are trusted project code; no shell is invoked.
 * Returns the newly registered language name. */
std::string load_manifest(registry&, const std::filesystem::path&);
/* A complete semantic provider, not a post-analysis lint script. The script
 * receives the read-only AST and must produce the JSON result contract in
 * core/README.md. Each callback uses a fresh language interpreter. */
service script_semantic(std::string name, std::string engine, std::string script,
                        std::string filename="<semantic-model>");
std::string read_profile_file(const std::filesystem::path&, std::size_t limit=64u<<20);
}
