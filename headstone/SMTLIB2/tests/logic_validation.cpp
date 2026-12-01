// Standalone validation for the SMT-LIB 2.6 logic catalog and its honest
// validate_logic / describe_logic report. Compiles with only the public headers
// and the C++17 standard library:
//   c++ -std=c++17 -O1 -I include tests/logic_validation.cpp -o gap_logic
#include "smtlib2/logic.hpp"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

using namespace smtlib2;

// ---- compile-time checks (ODR-safe constexpr data & additive preservation) --
static_assert(static_cast<int>(LogicMode::compatibility) == 0, "LogicMode preserved");
static_assert(static_cast<int>(LogicMode::require_explicit) == 1, "LogicMode preserved");
static_assert(logic_registry.size() == 3, "logic_registry stays the 3 executable fragments");
static_assert(find_logic("QF_UF") != nullptr, "find_logic QF_UF");
static_assert(find_logic("QF_BV") != nullptr, "find_logic QF_BV");
static_assert(find_logic("ALL") != nullptr, "find_logic ALL");
static_assert(find_logic("QF_LIA") == nullptr, "QF_LIA is wired via ints.hpp, not find_logic");
static_assert(find_logic("qf_bv") == nullptr, "find_logic is case-sensitive");
static_assert(logic_catalog.size() == 53, "catalog size is fixed and reproducible");
static_assert(logic_catalog.size() >= 50, "broad SMT-LIB 2.6 catalog coverage");
static_assert(find_catalog_logic("QF_UF") != nullptr, "catalog QF_UF");
static_assert(find_catalog_logic("QF_NOPE") == nullptr, "unknown name is not in catalog");
static_assert(find_catalog_logic("ALL") != nullptr, "catalog ALL");
static_assert((admitted_sorts(find_catalog_logic("QF_LRA")->features) & logic_feature::sort_real) != 0,
              "QF_LRA admits the Real sort");
static_assert((admitted_theories(find_catalog_logic("QF_BV")->features) & logic_feature::theory_bv) != 0,
              "QF_BV admits the bit-vector theory");
static_assert(admits_quantifiers(find_catalog_logic("ALL")->features) != 0,
              "ALL admits quantifiers");
static_assert(admits_quantifiers(find_catalog_logic("QF_UF")->features) == 0,
              "QF_UF is quantifier-free");
static_assert(executable_fragments.size() == 4, "exactly four bounded executable fragments");

// ---- compile-time checks for the small additive constexpr query API ---------
static_assert(is_known_logic("QF_BV"), "is_known_logic QF_BV");
static_assert(is_known_logic("ALL"), "is_known_logic ALL");
static_assert(!is_known_logic("QF_NOPE"), "is_known_logic rejects unknown names");
static_assert(!is_known_logic("qf_bv"), "is_known_logic is case-sensitive");
static_assert(has_executable_fragment("QF_UF"), "has_executable_fragment QF_UF");
static_assert(has_executable_fragment("QF_BV"), "has_executable_fragment QF_BV");
static_assert(has_executable_fragment("QF_LIA"), "has_executable_fragment QF_LIA");
static_assert(has_executable_fragment("ALL"), "has_executable_fragment ALL");
static_assert(!has_executable_fragment("QF_LRA"), "QF_LRA has no wired fragment");
static_assert(!has_executable_fragment("QF_NOPE"), "unknown name has no wired fragment");
static_assert(classify_logic("QF_NOPE") == LogicStatus::unknown_logic, "classify unknown");
static_assert(classify_logic("QF_LRA") == LogicStatus::unsupported_logic, "classify unsupported");
static_assert(classify_logic("QF_BV") == LogicStatus::partial_fragment, "classify partial");
static_assert(logic_required_features("QF_NOPE") == 0, "unknown has no required features");
static_assert((logic_required_features("QF_LRA") & logic_feature::sort_real) != 0,
              "logic_required_features exposes admitted sorts");
static_assert(!logic_is_fully_decided("ALL"), "no logic is fully decided");
static_assert(!logic_is_fully_decided("QF_BV"), "QF_BV is never fully decided");
static_assert(catalog_logic_count() == logic_catalog.size(), "catalog count is consistent");

static bool has(const std::vector<std::string_view>& v, std::string_view needle) {
    return std::any_of(v.begin(), v.end(), [needle](std::string_view s) {
        return s.find(needle) != std::string_view::npos;
    });
}

namespace {

void test_catalog_coverage() {
    // All names from the task's example list, plus representative extra logics.
    const std::vector<std::string_view> examples = {
        "QF_UF", "QF_LRA", "QF_LIA", "QF_RDL", "QF_IDL", "QF_BV", "QF_AX",
        "QF_AUFLIA", "QF_AUFBV", "QF_FP", "QF_S", "AUFLIA", "LIA", "LRA",
        "UF", "ALL", "QF_NIA", "QF_NRA", "QF_LIRA", "QF_NIRA", "QF_EIA",
        "QF_UFBV", "QF_UFIDL", "QF_UFLIA", "QF_UFLRA", "QF_UFNIA", "QF_UFNRA",
        "QF_ABV", "QF_ALIA", "QF_ANIA", "QF_AUFLRA", "QF_AUFNIA", "QF_FPBV",
        "QF_BVFP", "QF_UFBVFP", "QF_UFFP", "LIRA", "IDL", "NIA", "NRA", "NIRA",
        "UFLIA", "UFLRA", "UFIDL", "UFNIA", "UFNRA", "AUFLIRA", "AUFNIRA",
        "BV", "UFBV", "ABV", "FP",
    };
    for (const auto name : examples) {
        assert(find_catalog_logic(name) != nullptr && "catalog entry missing");
        const LogicValidation v = validate_logic(name);
        assert(v.known && "catalog entry must be reported as known");
        assert(v.name == name && "validate_logic echoes the queried name");
    }

    // No duplicate names and every entry is well-formed metadata.
    for (std::size_t i = 0; i < logic_catalog.size(); ++i) {
        const auto& a = logic_catalog[i];
        assert(!a.name.empty());
        assert(!a.family.empty());
        assert(!a.description.empty());
        assert((a.features & logic_feature::theory_core) && "every logic includes Core");
        assert((a.features & logic_feature::sort_bool) && "every logic admits Bool");
        for (std::size_t j = 0; j < i; ++j)
            assert(logic_catalog[j].name != a.name && "duplicate catalog name");
    }

    // Spot-check sort / theory / function metadata dimensions.
    const auto* qf_bv = find_catalog_logic("QF_BV");
    assert((admitted_sorts(qf_bv->features) & logic_feature::sort_bitvec) != 0);
    assert((admitted_functions(qf_bv->features) & logic_feature::fn_bv) != 0);
    const auto* ax = find_catalog_logic("QF_AX");
    assert((admitted_sorts(ax->features) & logic_feature::sort_array) != 0);
    assert((admitted_theories(ax->features) & logic_feature::theory_arrays) != 0);
    const auto* fp = find_catalog_logic("QF_FP");
    assert((admitted_sorts(fp->features) & logic_feature::sort_fp) != 0);
    const auto* s = find_catalog_logic("QF_S");
    assert((admitted_sorts(s->features) & logic_feature::sort_string) != 0);
    // ALL admits every feature tag.
    assert(find_catalog_logic("ALL")->features == logic_feature::all);
}

void test_find_logic_regression() {
    // STRICTLY ADDITIVE: find_logic / logic_registry unchanged. This matches
    // the existing tests/session.cpp regression contract.
    assert(find_logic("QF_UF"));
    assert(find_logic("QF_BV"));
    assert(find_logic("ALL"));
    assert(!find_logic("QF_LIA"));   // still wired via ints.hpp, not find_logic
    assert(!find_logic("QF_LRA"));
    assert(!find_logic("qf_bv"));
    assert(!find_logic("QF_NOPE"));
    assert(find_logic("QF_BV")->bitvector_functions);
    assert(!find_logic("QF_UF")->bitvector_sort);
    assert(!find_logic("ALL")->quantifiers);
    // find_logic returns pointers into logic_registry (Session relies on this).
    assert(find_logic("QF_UF") == &logic_registry[0]);
    assert(find_logic("QF_BV") == &logic_registry[1]);
    assert(find_logic("ALL") == &logic_registry[2]);
    // A catalog-only name must NOT become executable through find_logic.
    assert(find_logic("QF_LRA") == nullptr && find_catalog_logic("QF_LRA") != nullptr);
}

void test_unknown_logic() {
    const LogicValidation v = validate_logic("QF_NOPE");
    assert(v.status == LogicStatus::unknown_logic);
    assert(!v.known);
    assert(!v.executable_fragment);
    assert(!v.full_logic_supported);
    assert(v.required_features == 0);
    assert(v.implemented.empty() && "unknown logic must not claim implemented features");
    assert(v.unsupported.empty() && "unknown logic must not assert unsupported features");
    assert(!v.unknown.empty() && "unknown logic reports indeterminate features");
    const std::string text = describe_logic("QF_NOPE");
    assert(text.find("known catalog logic: no") != std::string::npos);
    assert(text.find("unknown") != std::string::npos);
    assert(text.find("full logic decided: no") != std::string::npos);

    // Case sensitivity: lowercase is also unknown.
    assert(validate_logic("qf_bv").status == LogicStatus::unknown_logic);
    assert(!validate_logic("qf_bv").known);
}

void test_unsupported_logic() {
    // A known catalog logic with NO executable fragment: all required features
    // are honestly unsupported, none implemented.
    const LogicValidation v = validate_logic("QF_LRA");
    assert(v.status == LogicStatus::unsupported_logic);
    assert(v.known);
    assert(!v.executable_fragment);
    assert(!v.full_logic_supported);
    assert(v.implemented.empty() && "unsupported logic has no executable features");
    assert(!v.unsupported.empty());
    assert(v.unknown.empty());
    assert(has(v.unsupported, "linear real arithmetic"));
    assert(has(v.unsupported, "Real sort"));
    const std::string text = describe_logic("QF_LRA");
    assert(text.find("known, not executable") != std::string::npos);
    assert(text.find("full logic decided: no") != std::string::npos);

    // Other unsupported families (arrays, FP, strings, quantifiers, reals).
    for (auto name : {"QF_AX", "QF_FP", "QF_S", "AUFLIA", "LRA", "UF", "QF_NIA", "QF_AUFLIA"}) {
        const LogicValidation r = validate_logic(name);
        assert(r.known);
        assert(r.status == LogicStatus::unsupported_logic);
        assert(!r.executable_fragment);
        assert(!r.full_logic_supported);
        assert(r.implemented.empty());
        assert(!r.unsupported.empty());
        assert(r.unknown.empty());
    }
}

void test_partial_fragments() {
    // QF_UF: bounded Boolean fragment; UF-with-arguments honestly unsupported.
    {
        const LogicValidation v = validate_logic("QF_UF");
        assert(v.status == LogicStatus::partial_fragment);
        assert(v.known && v.executable_fragment);
        assert(!v.full_logic_supported);
        assert(!v.implemented.empty());
        assert(has(v.implemented, "Bool sort"));
        assert(has(v.implemented, "Core"));
        assert(has(v.unsupported, "uninterpreted functions with arguments"));
        assert(has(v.unsupported, "free"));
        assert(v.unknown.empty());
    }
    // QF_BV: even though its broad required features all have a path, the
    // explicit known gaps keep it honestly NOT fully decided.
    {
        const LogicValidation v = validate_logic("QF_BV");
        assert(v.status == LogicStatus::partial_fragment);
        assert(v.known && v.executable_fragment);
        assert(!v.full_logic_supported && "QF_BV is not claimed as decided");
        assert(has(v.implemented, "BitVec sort"));
        assert(has(v.implemented, "fixed-size bit-vector theory"));
        assert(!v.unsupported.empty() && "QF_BV must report its known gaps");
        assert(has(v.unsupported, "arbitrary-width"));
        assert(has(v.unsupported, "bv2nat"));
        assert(v.unknown.empty());
    }
    // QF_LIA: executable via the ints.hpp plugin even though find_logic is null.
    {
        const LogicValidation v = validate_logic("QF_LIA");
        assert(v.status == LogicStatus::partial_fragment);
        assert(v.known && v.executable_fragment);
        assert(find_logic("QF_LIA") == nullptr && "find_logic unchanged");
        assert(!v.full_logic_supported && "QF_LIA is not claimed as decided");
        assert(has(v.implemented, "Int sort"));
        assert(has(v.implemented, "linear integer arithmetic"));
        assert(!v.unsupported.empty());
        assert(has(v.unsupported, "unbounded"));
        assert(v.unknown.empty());
    }
    // ALL: Boolean-only; the rest of the main logic is honestly unsupported.
    {
        const LogicValidation v = validate_logic("ALL");
        assert(v.status == LogicStatus::partial_fragment);
        assert(v.known && v.executable_fragment);
        assert(!v.full_logic_supported && "ALL is NOT decided in full");
        assert(!v.implemented.empty());
        assert(has(v.implemented, "Bool sort"));
        assert(!has(v.implemented, "quantifiers"));
        assert(has(v.unsupported, "quantifiers") && "ALL admits but does not implement quantifiers");
        assert(has(v.unsupported, "arrays"));
        assert(v.unsupported.size() > 10 && "ALL must report it decides only a fragment");
        assert(v.unknown.empty());
        const std::string text = describe_logic("ALL");
        assert(text.find("full logic decided: no") != std::string::npos);
    }
}

void test_no_catalog_entry_claims_a_decided_theory() {
    // THE core honesty invariant: no catalog entry ever claims full decision,
    // and only the four genuinely wired fragments report executable_fragment.
    std::size_t wired = 0;
    for (const auto& entry : logic_catalog) {
        const LogicValidation v = validate_logic(entry.name);
        assert(!v.full_logic_supported && "a catalog entry falsely claims a decided theory");
        assert(v.known);
        assert(v.unknown.empty() && "known logic has no indeterminate features");

        const bool is_wired = find_logic(entry.name) != nullptr || entry.name == "QF_LIA";
        assert(v.executable_fragment == is_wired &&
               "executable_fragment must equal the Session-wired set only");
        if (is_wired) {
            assert(v.status == LogicStatus::partial_fragment);
            ++wired;
        } else {
            assert(v.status == LogicStatus::unsupported_logic);
            assert(v.implemented.empty() && "unwired logic must not claim implemented features");
            assert(!v.unsupported.empty());
        }
    }
    assert(wired == 4 && "exactly QF_UF, QF_BV, QF_LIA, ALL are wired");

    // describe_logic never says the full logic is decided, for any name.
    for (const auto& entry : logic_catalog) {
        const std::string text = describe_logic(entry.name);
        assert(text.find("full logic decided: no") != std::string::npos);
        assert(text.find("implemented features") != std::string::npos);
        assert(text.find("unsupported features") != std::string::npos);
        assert(text.find("unknown features") != std::string::npos);
    }
}

void test_determinism() {
    // validate_logic is deterministic and allocation-safe across repeated calls.
    for (auto name : {"QF_UF", "QF_BV", "QF_LIA", "QF_LRA", "ALL", "QF_NOPE"}) {
        const LogicValidation a = validate_logic(name);
        const LogicValidation b = validate_logic(name);
        assert(a.status == b.status);
        assert(a.known == b.known && a.executable_fragment == b.executable_fragment);
        assert(a.full_logic_supported == b.full_logic_supported);
        assert(a.implemented == b.implemented);
        assert(a.unsupported == b.unsupported);
        assert(a.unknown == b.unknown);
        assert(describe_logic(name) == describe_logic(name));
    }
}

void test_query_api_consistency() {
    // The small constexpr query surface agrees with the authoritative
    // validate_logic report for EVERY catalog name, plus unknown names, and
    // never claims a fully decided logic. This exercises "query many names".
    std::size_t seen = 0;
    for (const auto& entry : logic_catalog) {
        const LogicValidation v = validate_logic(entry.name);
        assert(is_known_logic(entry.name) && "every catalog name is known");
        assert(is_known_logic(entry.name) == v.known);
        assert(has_executable_fragment(entry.name) == v.executable_fragment);
        assert(classify_logic(entry.name) == v.status);
        assert(logic_required_features(entry.name) == v.required_features);
        assert(!logic_is_fully_decided(entry.name) && "honesty invariant holds");
        assert(!v.full_logic_supported);
        ++seen;
    }
    assert(seen == catalog_logic_count() && "query iterated the whole catalog");

    // Unknown names: no features, unknown classification, never decided.
    for (auto name : {"QF_NOPE", "qf_bv", "", "NOT_A_LOGIC"}) {
        const LogicValidation v = validate_logic(name);
        assert(!is_known_logic(name));
        assert(!has_executable_fragment(name));
        assert(classify_logic(name) == LogicStatus::unknown_logic);
        assert(classify_logic(name) == v.status);
        assert(logic_required_features(name) == 0);
        assert(logic_required_features(name) == v.required_features);
        assert(!logic_is_fully_decided(name));
    }

    // Exactly four wired fragments are reported by the query API too.
    std::size_t wired = 0;
    for (const auto& entry : logic_catalog)
        if (has_executable_fragment(entry.name)) ++wired;
    assert(wired == 4 && "query API reports the four wired fragments only");
}

} // namespace

int main() {
    test_catalog_coverage();
    test_find_logic_regression();
    test_unknown_logic();
    test_unsupported_logic();
    test_partial_fragments();
    test_no_catalog_entry_claims_a_decided_theory();
    test_determinism();
    test_query_api_consistency();
    std::puts("logic_validation: all assertions passed");
    return 0;
}
