#pragma once
#include "shiba30_semantic.h"
#include <climits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

struct SemanticTypeFact {
    std::string spelling;
    unsigned pointers = 0;
    bool isUnsigned = false, readOnly = false;
    std::optional<size_t> extent;
};
struct SemanticFacts {
    bool incomplete = false;
    std::set<sh_id> valueReturning;
    std::map<sh_id, sh_id> switchTargets;
    std::map<sh_id, SemanticTypeFact> types;
    std::map<sh_id, sh_id> declarations;
    std::map<sh_id, std::vector<std::string>> visibleNames;
    std::map<sh_id, bool> constantTruth;
    std::map<sh_id, std::pair<uint64_t,bool>> namedIntegerValues;
    std::set<sh_id> runtimeIdentifiers;
    std::map<sh_id, std::pair<size_t,size_t>> ranges;
    sh_semantic_target target{CHAR_BIT, sizeof(short)*CHAR_BIT, sizeof(int)*CHAR_BIT,
        sizeof(long)*CHAR_BIT, sizeof(long long)*CHAR_BIT, sizeof(void*)*CHAR_BIT, CHAR_MIN < 0};
};
struct SemRegistration { sh_semantic_provider fn; void *user; };
