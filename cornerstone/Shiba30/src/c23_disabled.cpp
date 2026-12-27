// Retain the C ABI for consumers built against a full feature build, while
// removing the C23 parser, preprocessing engine and analyzer from the binary.
#include "semantic.hpp"

namespace {
[[noreturn]] void unavailable() {
    throw std::runtime_error("C23 frontend unavailable in this build");
}
}
void parse_c(sh_context &) { unavailable(); }
void register_atx(sh_context &, const sh_atx_spec &) { unavailable(); }
int sh_atx_at(const sh_context *, size_t, sh_atx_spec *) { return 0; }
void preprocess_c23(sh_context &, sh_preprocess_options) { unavailable(); }
void sh_semantic_types(const Tree &, const SemanticReport &, const SemanticReport &,
                       SemanticFacts &) { unavailable(); }
void sh_semantic_control(const Tree &, const SemanticReport &, SemanticFacts &) { unavailable(); }
void sh_semantic_constants(const Tree &, const SemanticReport &, SemanticFacts &) { unavailable(); }
void sh_semantic_flow(const Tree &, const SemanticReport &, const SemanticFacts &) { unavailable(); }
