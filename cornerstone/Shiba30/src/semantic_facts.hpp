#pragma once
#include "shiba30_semantic.h"
#include <climits>
#include <type_traits>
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
struct C23MemberFact {
    std::string name;
    sh_c23_member_info info{};
};
struct C23TypeFact {
    std::string spelling, tag;
    sh_c23_type_info info{};
    std::vector<sh_c23_type_id> parameters;
    std::vector<C23MemberFact> members;
};
struct SemanticFacts {
    bool incomplete = false;
    std::set<sh_id> valueReturning;
    // Deferred checks that depend on the constants/control pass.
    std::vector<sh_id> pointerNullComparands, staticArrayBounds, memberArrayBounds;
    std::vector<std::pair<sh_id, sh_id>> repeatedEnumeratorValues, repeatedBitfieldWidths;
    std::map<sh_id, std::pair<uint64_t,bool>> enumeratorValues;
    std::map<sh_id, size_t> typeAlignments;
    std::map<sh_id, sh_c23_layout> c23Layouts;
    std::map<sh_id, sh_c23_type_id> c23NodeTypes;
    std::map<sh_id, std::pair<sh_c23_value_category, bool>> c23Values;
    std::map<sh_id, sh_c23_declaration_info> c23Declarations;
    std::vector<C23TypeFact> c23Types;
    bool c23TypesAvailable = false;
    std::vector<SemanticAlignmentCheck> alignments;
    std::map<sh_id, sh_id> switchTargets;
    std::map<sh_id, SemanticTypeFact> types;
    std::map<sh_id, sh_id> declarations;
    std::map<sh_id, std::vector<std::string>> visibleNames;
    std::map<sh_id, bool> constantTruth;
    std::map<sh_id, std::pair<uint64_t,bool>> namedIntegerValues;
    std::map<sh_id, std::string> namedIntegerSpellings;
    std::map<sh_id, uint64_t> knownArrayBounds;
    std::set<sh_id> runtimeIdentifiers;
    std::map<sh_id, std::pair<size_t,size_t>> ranges;
    sh_semantic_target target{CHAR_BIT, sizeof(short)*CHAR_BIT, sizeof(int)*CHAR_BIT,
        sizeof(long)*CHAR_BIT, sizeof(long long)*CHAR_BIT, sizeof(void*)*CHAR_BIT, CHAR_MIN < 0};
    sh_semantic_alignments abiAlignments{alignof(bool), alignof(short), alignof(int), alignof(long),
        alignof(long long), alignof(void*), alignof(void(*)()), alignof(float), alignof(double), alignof(long double)};
    sh_c23_representations representations{sizeof(bool), sizeof(float), sizeof(double),
        sizeof(long double), sizeof(void(*)()),
        std::is_same_v<size_t, unsigned int> ? SH_C23_SIZE_T_UINT :
        std::is_same_v<size_t, unsigned long> ? SH_C23_SIZE_T_ULONG :
        std::is_same_v<size_t, unsigned long long> ? SH_C23_SIZE_T_ULLONG :
        SH_C23_SIZE_T_UNKNOWN,
#if defined(__x86_64__) || defined(__aarch64__) || defined(__riscv) || defined(_M_X64) || defined(_M_ARM64)
        SH_C23_RECORD_NATURAL
#else
        SH_C23_RECORD_UNKNOWN
#endif
    };

};
struct SemRegistration { sh_semantic_provider fn; void *user; };
