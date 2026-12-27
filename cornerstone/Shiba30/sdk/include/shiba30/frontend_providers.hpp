#ifndef SHIBA30_FRONTEND_PROVIDERS_HPP
#define SHIBA30_FRONTEND_PROVIDERS_HPP

#include <shiba30.h>
#include <chrono>
#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace shiba30::frontend {

/* Link Shiba30::providers. Installers own their configuration; retain the
   installer (or a copy thereof) until the last bound context is destroyed.
   The frontend registry does this automatically. Use a fresh context and
   preprocessing::none for languages whose syntax is not C. */
using provider_install = std::function<int(sh_context *)>;

struct provider_limits {
    std::size_t input_bytes = 8u << 20;
    std::size_t output_bytes = 16u << 20;
    std::size_t nodes = 100000;
    std::size_t depth = 256;
    std::chrono::milliseconds timeout{30000};
};

/* Compile the actual Tria PEG grammar once, parse the named start rule
   (empty means the first), and project owned named-rule trees to AST/CST.
   Invalid grammars throw std::invalid_argument. Parse errors become Shiba
   diagnostics; no partial parser tree is admitted. */
provider_install tria_parser(std::string name, std::string grammar,
                             std::string start = {}, provider_limits limits = {});

/* Execute an explicitly configured, trusted parser using argv, not a shell.
   Standard input is prepared source; stdout is SHIBA30-TREE/1; stderr is
   captured for failure diagnostics. POSIX process group and I/O budgets
   bound the transport, NOT arbitrary executable side effects. */
provider_install process_parser(std::string name, std::vector<std::string> argv,
                                provider_limits limits = {});
/* Run a trusted standalone semantic checker against prepared source.
   The checker reports status and diagnostics via SHIBA30-CHECK/1. */
provider_install process_checker(std::string name, std::vector<std::string> argv,
                                 provider_limits limits = {});
provider_install aurocks_parser(std::string name, std::string executable,
                                 provider_limits limits = {});
/* The NeoTMG grammar path must be nonempty; plugin_path is optional. */
provider_install neotmg_parser(std::string name, std::string executable,
                               std::string grammar_path, std::string plugin_path = {},
                               provider_limits limits = {});

/* Parse and validate a self-contained schema using the actual ASDL schema
   model. Install immediate node/child cardinality contracts and structural
   validation passes. Nodes use constructor names (products: type names),
   ordered field wrapper kinds "field.<nodekind>.<fieldname>", and typed
   primitive leaves. See adapters/asdl/README.md. No execution of ASDL
   logistics, refinement expressions or foreign type semantics is implied. */
provider_install asdl_contract(std::string schema_text, std::string root_type);

/* Direct validator for embedding clients, e.g. after manually replacing
   nodes or after custom passes in their own pipeline. Throws on an invalid
   schema; returns false and sets error for a tree violating the schema. */
bool validate_asdl(const sh_context *, std::string_view schema_text,
                   std::string_view root_type, std::string &error);

} // namespace shiba30::frontend
#endif
