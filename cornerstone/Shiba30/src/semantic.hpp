#pragma once
#include "internal.hpp"

using SemanticReport = std::function<void(sh_id, string_view)>;

struct SemanticFacts {
    std::set<sh_id> valueReturning;
    // Missing entry: unknown dispatch. SH_NONE: no matching label.
    std::map<sh_id, sh_id> switchTargets;
};

void sh_semantic_types(const Tree &, const SemanticReport &, const SemanticReport &warning,
                       SemanticFacts &);
void sh_semantic_control(const Tree &, const SemanticReport &, SemanticFacts &);
void sh_semantic_constants(const Tree &, const SemanticReport &);
void sh_semantic_flow(const Tree &, const SemanticReport &, const SemanticFacts &);
