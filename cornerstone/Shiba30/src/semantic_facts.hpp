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
struct SemanticAlignmentCheck {
    sh_id declaration;
    std::vector<sh_id> requests;
    std::optional<size_t> required;
};
struct SemanticFacts {
    bool incomplete = false;
    std::set<sh_id> valueReturning;
    // Deferred checks that depend on the constants/control pass.
    std::vector<sh_id> pointerNullComparands, staticArrayBounds;
    std::vector<std::pair<sh_id, sh_id>> repeatedEnumeratorValues, repeatedBitfieldWidths;
    std::map<sh_id, std::pair<uint64_t,bool>> enumeratorValues;
    std::map<sh_id, size_t> typeAlignments;
    std::vector<SemanticAlignmentCheck> alignments;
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
    sh_semantic_alignments abiAlignments{alignof(bool), alignof(short), alignof(int), alignof(long),
        alignof(long long), alignof(void*), alignof(void(*)()), alignof(float), alignof(double), alignof(long double)};

};
struct SemRegistration { sh_semantic_provider fn; void *user; };
