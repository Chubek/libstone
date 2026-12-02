#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace smtlib2 {

/// Opt-in requirement for an explicit set-logic before context commands.
enum class LogicMode { compatibility, require_explicit };

/// Executable fragment capabilities, not a claim of full logic support.
struct LogicCapabilities {
    std::string_view name;
    bool bool_sort;
    bool bitvector_sort;
    bool core_functions;
    bool bitvector_functions;
    bool nullary_declarations;
    bool nonnullary_declarations;
    bool boolean_definitions;
    bool quantifiers;
};

/// @implstring Registry of the accepted logic names and the executable subset
/// of each. ALL selects the union of the executable scalar fragments; it
/// does not claim support for all SMT-LIB theories. QF_UF permits nullary
/// declarations but UF with arguments is not implemented. QF_BV admits the
/// implemented fixed-width BV operators, not every SMT-LIB BV operation.
/// The backend type checkers enforce operator signatures and width bounds;
/// unsupported syntax and unimplemented commands are never solved silently.
///
/// `logic_registry` / `find_logic` remain the authoritative *executable-fragment*
/// registry consumed by Session::set_logic (QF_LIA is wired separately through
/// `lia_logic_capabilities` in ints.hpp). They are intentionally NOT extended
/// with the wider catalog below: returning a non-null pointer from find_logic
/// is what makes a logic executable, so catalog-only names must never appear
/// here. Three distinct concepts are kept separate:
///   (1) `logic_registry` / `find_logic` - logics with a wired executable
///       fragment (a *bounded subset*, never the whole SMT-LIB logic);
///   (2) `logic_catalog` / `find_catalog_logic` - metadata describing what a
///       name *means* in the SMT-LIB 2.6 logic catalog (sorts, theories,
///       function-symbol families, quantifiers), with no support claim;
///   (3) `validate_logic` / `describe_logic` - an honest report that cross-
///       checks (2) against the implementation's actual executable fragments
///       and lists implemented / unsupported / unknown features.
///   (4) the `is_known_logic` / `has_executable_fragment` / `classify_logic` /
///       `logic_required_features` constexpr query surface - allocation-free
///       wrappers for hot-path wiring; `logic_is_fully_decided` is always false
///       by construction (no catalog logic is decided in full).
/// No catalog entry claims that this implementation decides its logic; in
/// fact `full_logic_supported` is always false, including for QF_UF, QF_BV,
/// QF_LIA and ALL, whose executable fragments are explicitly bounded.
inline constexpr std::array<LogicCapabilities, 3> logic_registry{{
    {"QF_UF", true, false, true, false, true, false, true, false},
    {"QF_BV", true, true, true, true, true, false, true, false},
    {"ALL", true, true, true, true, true, false, true, false},
}};

inline constexpr const LogicCapabilities* find_logic(std::string_view name) noexcept {
    for (const auto& logic : logic_registry)
        if (logic.name == name) return &logic;
    return nullptr;
}

// ---------------------------------------------------------------------------
// Unified feature vocabulary. A catalog entry and an executable fragment are
// both described as a bit set over these orthogonal tags. They are grouped so
// that admitted sorts / theories / function-symbol families can be reported
// independently (the "theory metadata" surface of the language).
// ---------------------------------------------------------------------------
namespace logic_feature {
// Admitted sorts (bits 0..7).
inline constexpr std::uint32_t sort_bool    = 1u << 0;
inline constexpr std::uint32_t sort_int     = 1u << 1;
inline constexpr std::uint32_t sort_real    = 1u << 2;
inline constexpr std::uint32_t sort_bitvec  = 1u << 3;
inline constexpr std::uint32_t sort_array   = 1u << 4;
inline constexpr std::uint32_t sort_fp      = 1u << 5;
inline constexpr std::uint32_t sort_string  = 1u << 6;
inline constexpr std::uint32_t sort_free    = 1u << 7;  // uninterpreted / free sorts (UF)
// Theories (bits 8..19).
inline constexpr std::uint32_t theory_core    = 1u << 8;
inline constexpr std::uint32_t theory_uf      = 1u << 9;
inline constexpr std::uint32_t theory_lia     = 1u << 10;
inline constexpr std::uint32_t theory_lra     = 1u << 11;
inline constexpr std::uint32_t theory_idl     = 1u << 12;
inline constexpr std::uint32_t theory_rdl     = 1u << 13;
inline constexpr std::uint32_t theory_nia     = 1u << 14;
inline constexpr std::uint32_t theory_nra     = 1u << 15;
inline constexpr std::uint32_t theory_arrays  = 1u << 16;
inline constexpr std::uint32_t theory_bv      = 1u << 17;
inline constexpr std::uint32_t theory_fp      = 1u << 18;
inline constexpr std::uint32_t theory_strings = 1u << 19;
// Function-symbol families (bits 20..28).
inline constexpr std::uint32_t fn_core       = 1u << 20;
inline constexpr std::uint32_t fn_nullary    = 1u << 21;
inline constexpr std::uint32_t fn_nonnullary = 1u << 22;
inline constexpr std::uint32_t fn_arith      = 1u << 23;
inline constexpr std::uint32_t fn_bv         = 1u << 24;
inline constexpr std::uint32_t fn_arrays     = 1u << 25;
inline constexpr std::uint32_t fn_fp         = 1u << 26;
inline constexpr std::uint32_t fn_strings    = 1u << 27;
inline constexpr std::uint32_t fn_indexed    = 1u << 28;
// Quantifiers (bit 29).
inline constexpr std::uint32_t quantifiers   = 1u << 29;

inline constexpr std::uint32_t sort_mask      = 0x000000FFu;
inline constexpr std::uint32_t theory_mask    = 0x000FFF00u;
inline constexpr std::uint32_t function_mask  = 0x1FF00000u;
inline constexpr std::uint32_t quantifier_mask= 0x20000000u;
inline constexpr std::uint32_t all =
    sort_bool | sort_int | sort_real | sort_bitvec | sort_array | sort_fp |
    sort_string | sort_free | theory_core | theory_uf | theory_lia | theory_lra |
    theory_idl | theory_rdl | theory_nia | theory_nra | theory_arrays | theory_bv |
    theory_fp | theory_strings | fn_core | fn_nullary | fn_nonnullary | fn_arith |
    fn_bv | fn_arrays | fn_fp | fn_strings | fn_indexed | quantifiers;
} // namespace logic_feature

constexpr std::uint32_t admitted_sorts(std::uint32_t features) noexcept {
    return features & logic_feature::sort_mask;
}
constexpr std::uint32_t admitted_theories(std::uint32_t features) noexcept {
    return features & logic_feature::theory_mask;
}
constexpr std::uint32_t admitted_functions(std::uint32_t features) noexcept {
    return features & logic_feature::function_mask;
}
constexpr std::uint32_t admits_quantifiers(std::uint32_t features) noexcept {
    return features & logic_feature::quantifier_mask;
}

/// @implstring Metadata-only description of an SMT-LIB 2.6 logic. `features`
/// is the union of the logic_feature tags the logic's language admits. This
/// struct makes NO claim about what the implementation can solve; the three
/// `admitted_*` helpers split it into sort / theory / function metadata, and
/// `admits_quantifiers` reports the quantifier restriction. `find_catalog_logic`
/// answers only "is this a recognized catalog name".
struct LogicCatalogEntry {
    std::string_view name;
    std::string_view family;
    std::string_view description;
    std::uint32_t features;
};

namespace logic_detail {
namespace F = logic_feature;
// Reusable building blocks for the catalog. `core` is the Boolean/Core
// skeleton every logic shares; the rest name the theories a logic adds.
inline constexpr std::uint32_t core =
    F::sort_bool | F::theory_core | F::fn_core | F::fn_nullary;
inline constexpr std::uint32_t uf = F::sort_free | F::theory_uf | F::fn_nonnullary;
inline constexpr std::uint32_t lia = F::sort_int | F::theory_lia | F::fn_arith;
inline constexpr std::uint32_t lra = F::sort_real | F::theory_lra | F::fn_arith;
inline constexpr std::uint32_t idl = F::sort_int | F::theory_idl | F::fn_arith;
inline constexpr std::uint32_t rdl = F::sort_real | F::theory_rdl | F::fn_arith;
inline constexpr std::uint32_t nia = F::sort_int | F::theory_nia | F::fn_arith;
inline constexpr std::uint32_t nra = F::sort_real | F::theory_nra | F::fn_arith;
inline constexpr std::uint32_t bv = F::sort_bitvec | F::theory_bv | F::fn_bv | F::fn_indexed;
inline constexpr std::uint32_t ax = F::sort_array | F::theory_arrays | F::fn_arrays;
inline constexpr std::uint32_t fp = F::sort_fp | F::theory_fp | F::fn_fp;
inline constexpr std::uint32_t str = F::sort_string | F::theory_strings | F::fn_strings;
inline constexpr std::uint32_t q = F::quantifiers;
} // namespace logic_detail

/// @implstring The SMT-LIB 2.6 logic catalog (metadata only). Names follow
/// the compositional SMT-LIB nomenclature described on smtlib.cs.uiowa.edu;
/// this list covers the officially described logics, the widely used FP and
/// Strings logics and the `ALL` umbrella. Being present here means "recognized
/// catalog name", never "decided by this implementation". The set is closed
/// for lookups: an unlisted name is reported as unknown by validate_logic.
inline constexpr std::array<LogicCatalogEntry, 53> logic_catalog{{
    // ---- Quantifier-free logics ------------------------------------------
    {"QF_UF",   "QF", "Unquantified uninterpreted functions and free sorts", logic_detail::core | logic_detail::uf},
    {"QF_LIA",  "QF", "Quantifier-free linear integer arithmetic", logic_detail::core | logic_detail::lia},
    {"QF_LRA",  "QF", "Quantifier-free linear real arithmetic", logic_detail::core | logic_detail::lra},
    {"QF_LIRA", "QF", "Quantifier-free mixed linear integer/real arithmetic", logic_detail::core | logic_detail::lia | logic_detail::lra},
    {"QF_IDL",  "QF", "Quantifier-free integer difference logic", logic_detail::core | logic_detail::idl},
    {"QF_RDL",  "QF", "Quantifier-free (rational) real difference logic", logic_detail::core | logic_detail::rdl},
    {"QF_NIA",  "QF", "Quantifier-free nonlinear integer arithmetic", logic_detail::core | logic_detail::nia},
    {"QF_NRA",  "QF", "Quantifier-free nonlinear real arithmetic", logic_detail::core | logic_detail::nra},
    {"QF_NIRA", "QF", "Quantifier-free nonlinear mixed integer/real arithmetic", logic_detail::core | logic_detail::nia | logic_detail::nra},
    {"QF_EIA",  "QF", "Quantifier-free integer arithmetic with exponentiation", logic_detail::core | logic_detail::nia},
    {"QF_BV",   "QF", "Quantifier-free fixed-size bit vectors", logic_detail::core | logic_detail::bv},
    {"QF_UFBV", "QF", "Quantifier-free bit vectors with UF", logic_detail::core | logic_detail::uf | logic_detail::bv},
    {"QF_UFIDL","QF", "Quantifier-free integer difference logic with UF", logic_detail::core | logic_detail::uf | logic_detail::idl},
    {"QF_UFLIA","QF", "Quantifier-free linear integer arithmetic with UF", logic_detail::core | logic_detail::uf | logic_detail::lia},
    {"QF_UFLRA","QF", "Quantifier-free linear real arithmetic with UF", logic_detail::core | logic_detail::uf | logic_detail::lra},
    {"QF_UFNIA","QF", "Quantifier-free nonlinear integer arithmetic with UF", logic_detail::core | logic_detail::uf | logic_detail::nia},
    {"QF_UFNRA","QF", "Quantifier-free nonlinear real arithmetic with UF", logic_detail::core | logic_detail::uf | logic_detail::nra},
    {"QF_AX",   "QF", "Quantifier-free arrays with extensionality", logic_detail::core | logic_detail::ax},
    {"QF_ABV",  "QF", "Quantifier-free bit vectors and bit-vector arrays", logic_detail::core | logic_detail::ax | logic_detail::bv},
    {"QF_ALIA", "QF", "Quantifier-free arrays and linear integer arithmetic", logic_detail::core | logic_detail::ax | logic_detail::lia},
    {"QF_ANIA", "QF", "Quantifier-free arrays and nonlinear integer arithmetic", logic_detail::core | logic_detail::ax | logic_detail::nia},
    {"QF_AUFLIA","QF","Quantifier-free arrays, UF and linear integer arithmetic", logic_detail::core | logic_detail::ax | logic_detail::uf | logic_detail::lia},
    {"QF_AUFLRA","QF","Quantifier-free arrays, UF and linear real arithmetic", logic_detail::core | logic_detail::ax | logic_detail::uf | logic_detail::lra},
    {"QF_AUFBV","QF", "Quantifier-free arrays, UF and bit vectors", logic_detail::core | logic_detail::ax | logic_detail::uf | logic_detail::bv},
    {"QF_AUFNIA","QF","Quantifier-free arrays, UF and nonlinear integer arithmetic", logic_detail::core | logic_detail::ax | logic_detail::uf | logic_detail::nia},
    {"QF_FP",   "QF", "Quantifier-free floating-point arithmetic", logic_detail::core | logic_detail::fp},
    {"QF_FPBV", "QF", "Quantifier-free floating point and bit vectors", logic_detail::core | logic_detail::fp | logic_detail::bv},
    {"QF_BVFP", "QF", "Quantifier-free bit vectors and floating point", logic_detail::core | logic_detail::bv | logic_detail::fp},
    {"QF_UFBVFP","QF","Quantifier-free UF, bit vectors and floating point", logic_detail::core | logic_detail::uf | logic_detail::bv | logic_detail::fp},
    {"QF_UFFP", "QF", "Quantifier-free UF and floating point", logic_detail::core | logic_detail::uf | logic_detail::fp},
    {"QF_S",    "QF", "Quantifier-free strings", logic_detail::core | logic_detail::str},
    // ---- Quantified logics -----------------------------------------------
    {"UF",     "Q", "Uninterpreted functions with quantifiers", logic_detail::core | logic_detail::uf | logic_detail::q},
    {"LIA",    "Q", "Linear integer arithmetic with quantifiers", logic_detail::core | logic_detail::lia | logic_detail::q},
    {"LRA",    "Q", "Linear real arithmetic with quantifiers", logic_detail::core | logic_detail::lra | logic_detail::q},
    {"LIRA",   "Q", "Mixed linear integer/real arithmetic with quantifiers", logic_detail::core | logic_detail::lia | logic_detail::lra | logic_detail::q},
    {"IDL",    "Q", "Integer difference logic with quantifiers", logic_detail::core | logic_detail::idl | logic_detail::q},
    {"RDL",    "Q", "Real difference logic with quantifiers", logic_detail::core | logic_detail::rdl | logic_detail::q},
    {"NIA",    "Q", "Nonlinear integer arithmetic with quantifiers", logic_detail::core | logic_detail::nia | logic_detail::q},
    {"NRA",    "Q", "Nonlinear real arithmetic with quantifiers", logic_detail::core | logic_detail::nra | logic_detail::q},
    {"NIRA",   "Q", "Nonlinear mixed integer/real arithmetic with quantifiers", logic_detail::core | logic_detail::nia | logic_detail::nra | logic_detail::q},
    {"UFIDL",  "Q", "Integer difference logic with UF and quantifiers", logic_detail::core | logic_detail::uf | logic_detail::idl | logic_detail::q},
    {"UFLIA",  "Q", "Linear integer arithmetic with UF and quantifiers", logic_detail::core | logic_detail::uf | logic_detail::lia | logic_detail::q},
    {"UFLRA",  "Q", "Linear real arithmetic with UF and quantifiers", logic_detail::core | logic_detail::uf | logic_detail::lra | logic_detail::q},
    {"UFNIA",  "Q", "Nonlinear integer arithmetic with UF and quantifiers", logic_detail::core | logic_detail::uf | logic_detail::nia | logic_detail::q},
    {"UFNRA",  "Q", "Nonlinear real arithmetic with UF and quantifiers", logic_detail::core | logic_detail::uf | logic_detail::nra | logic_detail::q},
    {"AUFLIA", "Q", "Arrays, UF and linear integer arithmetic with quantifiers", logic_detail::core | logic_detail::ax | logic_detail::uf | logic_detail::lia | logic_detail::q},
    {"AUFLIRA","Q", "Arrays, UF and mixed integer/real arithmetic with quantifiers", logic_detail::core | logic_detail::ax | logic_detail::uf | logic_detail::lia | logic_detail::lra | logic_detail::q},
    {"AUFNIRA","Q", "Arrays, UF and nonlinear integer/real arithmetic with quantifiers", logic_detail::core | logic_detail::ax | logic_detail::uf | logic_detail::nia | logic_detail::nra | logic_detail::q},
    {"BV",     "Q", "Fixed-size bit vectors with quantifiers", logic_detail::core | logic_detail::bv | logic_detail::q},
    {"UFBV",   "Q", "UF and bit vectors with quantifiers", logic_detail::core | logic_detail::uf | logic_detail::bv | logic_detail::q},
    {"ABV",    "Q", "Arrays and bit vectors with quantifiers", logic_detail::core | logic_detail::ax | logic_detail::bv | logic_detail::q},
    {"FP",     "Q", "Floating-point arithmetic with quantifiers", logic_detail::core | logic_detail::fp | logic_detail::q},
    // ---- Umbrella --------------------------------------------------------
    {"ALL", "ALL", "Solver-specific most general supported logic (SMT-LIB 2.6 section 4.2.1)",
     logic_feature::sort_bool | logic_feature::sort_int | logic_feature::sort_bitvec | logic_feature::theory_core |
     logic_feature::theory_lia | logic_feature::theory_bv | logic_feature::fn_core | logic_feature::fn_arith |
     logic_feature::fn_bv | logic_feature::fn_indexed | logic_feature::fn_nullary},
}};

inline constexpr const LogicCatalogEntry* find_catalog_logic(std::string_view name) noexcept {
    for (const auto& entry : logic_catalog)
        if (entry.name == name) return &entry;
    return nullptr;
}

// Stable human-readable names for every feature tag (used by the report).
inline constexpr std::array<std::pair<std::uint32_t, std::string_view>, 30> logic_feature_names{{
    {logic_feature::sort_bool,    "Bool sort"},
    {logic_feature::sort_int,     "Int sort"},
    {logic_feature::sort_real,    "Real sort"},
    {logic_feature::sort_bitvec,  "BitVec sort"},
    {logic_feature::sort_array,   "Array sort"},
    {logic_feature::sort_fp,      "FloatingPoint sort"},
    {logic_feature::sort_string,  "String sort"},
    {logic_feature::sort_free,    "free (uninterpreted) sorts"},
    {logic_feature::theory_core,  "Core / Boolean theory"},
    {logic_feature::theory_uf,    "uninterpreted-functions theory"},
    {logic_feature::theory_lia,   "linear integer arithmetic"},
    {logic_feature::theory_lra,   "linear real arithmetic"},
    {logic_feature::theory_idl,   "integer difference logic"},
    {logic_feature::theory_rdl,   "real difference logic"},
    {logic_feature::theory_nia,   "nonlinear integer arithmetic"},
    {logic_feature::theory_nra,   "nonlinear real arithmetic"},
    {logic_feature::theory_arrays,"arrays / extensionality"},
    {logic_feature::theory_bv,    "fixed-size bit-vector theory"},
    {logic_feature::theory_fp,    "floating-point theory"},
    {logic_feature::theory_strings,"string theory"},
    {logic_feature::fn_core,      "Core connectives / equality / ite"},
    {logic_feature::fn_nullary,   "nullary function declarations"},
    {logic_feature::fn_nonnullary,"non-nullary function declarations (UF with arguments)"},
    {logic_feature::fn_arith,     "arithmetic function symbols"},
    {logic_feature::fn_bv,        "bit-vector function symbols"},
    {logic_feature::fn_arrays,    "array select/store symbols"},
    {logic_feature::fn_fp,        "floating-point function symbols"},
    {logic_feature::fn_strings,   "string function symbols"},
    {logic_feature::fn_indexed,   "indexed operators"},
    {logic_feature::quantifiers,  "quantifiers"},
}};

inline void append_feature_names(std::vector<std::string_view>& out, std::uint32_t mask) {
    for (const auto& item : logic_feature_names)
        if (mask & item.first) out.push_back(item.second);
}

inline void append_feature_names_std(std::string& out, std::uint32_t mask) {
    bool first = true;
    for (const auto& item : logic_feature_names) {
        if (mask & item.first) {
            if (!first) out += ", ";
            out += std::string(item.second);
            first = false;
        }
    }
    if (first) out += "(none)";
}

// ---------------------------------------------------------------------------
// Honest executable-fragment layer. Only these four names have a *bounded*
// fragment wired into Session (three via find_logic, QF_LIA via the LIA plugin
// in ints.hpp). This table states exactly which features the fragment executes
// and the known gaps; it deliberately does not claim full-logic decision.
// ---------------------------------------------------------------------------
struct ExecutableFragment {
    std::string_view name;
    std::uint32_t implemented_features;
    std::string_view summary;
    std::array<std::string_view, 8> gaps;
    std::size_t gap_count;
};

inline constexpr std::array<ExecutableFragment, 4> executable_fragments{{
    {"QF_UF",
     logic_feature::sort_bool | logic_feature::theory_core | logic_feature::fn_core | logic_feature::fn_nullary,
     "bounded Boolean fragment with nullary declarations only",
     {"uninterpreted functions with arguments", "free/uninterpreted sorts",
      "the full UF theory", "quantifiers", "", "", "", ""}, 4},
    {"QF_BV",
     logic_feature::sort_bool | logic_feature::sort_bitvec | logic_feature::theory_core |
     logic_feature::fn_core | logic_feature::theory_bv | logic_feature::fn_bv |
     logic_feature::fn_indexed | logic_feature::fn_nullary,
     "checked subset of Bool and 1-4096 bit fixed-width operators",
     {"script-level bit vectors above 4096 bits",
      "bv2nat and (_ int2bv w) (Int-crossing)",
      "indexed operators outside the checked subset",
      "QF_BV recursion", "the full FixedSizeBitVectors theory", "", "", ""}, 5},
    {"QF_LIA",
     logic_feature::sort_bool | logic_feature::sort_int | logic_feature::theory_core |
     logic_feature::fn_core | logic_feature::theory_lia | logic_feature::fn_arith |
     logic_feature::fn_nullary,
     "bounded finite-box conjunction fragment of linear integer arithmetic",
     {"unbounded linear integer arithmetic", "non-conjunctive Boolean combinations",
      "mixed Int/Real arithmetic", "the full Ints theory", "", "", "", ""}, 4},
    {"ALL",
     find_catalog_logic("ALL")->features,
     "combined Bool, bounded bit-vector and linear integer fragments",
     {"incomplete mixed-theory search", "quantifiers", "uninterpreted functions with arguments",
      "arrays, reals, FP, strings and datatypes", "bit-vector widths above 4096", "", "", ""}, 5},
}};

inline constexpr const ExecutableFragment* find_executable_fragment(std::string_view name) noexcept {
    for (const auto& fragment : executable_fragments)
        if (fragment.name == name) return &fragment;
    return nullptr;
}

/// Tri-state honesty classification of a logic name.
enum class LogicStatus {
    unknown_logic,      // not a recognized SMT-LIB 2.6 catalog name
    unsupported_logic,  // recognized catalog logic, no executable fragment wired
    partial_fragment    // recognized catalog logic, a BOUNDED executable fragment exists
};

/// @implstring Result of validate_logic: an honest, per-feature report. The
/// `known` flag is a pure metadata fact; `executable_fragment` says whether a
/// bounded fragment is wired into Session; `full_logic_supported` is ALWAYS
/// false because no catalog logic is decided in full. The three feature lists
/// are mutually exclusive: `implemented` = features with a validated execution
/// path in this fragment, `unsupported` = required features with no path plus
/// explicit known gaps, `unknown` = indeterminate (populated only when the
/// name itself is not in the catalog). `describe_logic` renders the same facts
/// as a human-readable string. None of this makes Session accept more logics:
/// set-logic gating still comes from find_logic / the QF_LIA plugin.
struct LogicValidation {
    std::string_view name;
    LogicStatus status;
    bool known;                 // present in the SMT-LIB 2.6 catalog (metadata only)
    bool executable_fragment;   // some bounded fragment is wired into Session
    bool full_logic_supported;  // NEVER true: no catalog logic is decided in full
    std::uint32_t required_features;  // what the logic's language admits
    std::string_view family;
    std::string_view description;
    std::vector<std::string_view> implemented;
    std::vector<std::string_view> unsupported;
    std::vector<std::string_view> unknown;
    std::string_view note;
};

inline LogicValidation validate_logic(std::string_view name) {
    LogicValidation result{};
    result.name = name;
    result.full_logic_supported = false; // invariant, never a decided theory

    const LogicCatalogEntry* entry = find_catalog_logic(name);
    if (!entry) {
        result.status = LogicStatus::unknown_logic;
        result.known = false;
        result.executable_fragment = false;
        result.required_features = 0;
        result.family = {};
        result.description = {};
        result.unknown.push_back("unrecognized SMT-LIB 2.6 logic name (feature set indeterminate)");
        result.note = "unknown logic name; no support or feature claims are made";
        return result;
    }

    result.known = true;
    result.required_features = entry->features;
    result.family = entry->family;
    result.description = entry->description;

    const ExecutableFragment* fragment = find_executable_fragment(name);
    result.executable_fragment = fragment != nullptr;
    result.status = fragment ? LogicStatus::partial_fragment
                             : LogicStatus::unsupported_logic;

    if (fragment) {
        const std::uint32_t implemented_mask =
            entry->features & fragment->implemented_features;
        append_feature_names(result.implemented, implemented_mask);
        append_feature_names(result.unsupported, entry->features & ~implemented_mask);
        for (std::size_t i = 0; i < fragment->gap_count; ++i)
            result.unsupported.push_back(fragment->gaps[i]);
        result.note = fragment->summary;
    } else {
        // Known catalog logic, but Session wires no executable fragment for it:
        // none of its required features are executable here.
        append_feature_names(result.unsupported, entry->features);
        result.note = "recognized catalog logic; no executable fragment is implemented";
    }
    return result;
}

inline std::string describe_logic(std::string_view name) {
    const LogicValidation v = validate_logic(name);
    std::string out;
    out += "logic: ";
    out += std::string(v.name);
    out += "\n";
    out += "known catalog logic: ";
    out += v.known ? "yes" : "no";
    out += "\n";
    out += "executable fragment wired: ";
    out += v.executable_fragment ? "yes (bounded subset)" : "no";
    out += "\n";
    out += "full logic decided: ";
    out += v.full_logic_supported ? "yes" : "no";
    out += " (never claimed by this implementation)\n";
    out += "status: ";
    out += v.status == LogicStatus::unknown_logic ? "unknown"
         : v.status == LogicStatus::unsupported_logic ? "known, not executable"
         : "known, partial executable fragment";
    out += "\n";
    if (v.known) {
        out += "family: "; out += std::string(v.family); out += "\n";
        out += "description: "; out += std::string(v.description); out += "\n";
        out += "admitted sorts: ";
        append_feature_names_std(out, admitted_sorts(v.required_features));
        out += "\ntheories: ";
        append_feature_names_std(out, admitted_theories(v.required_features));
        out += "\nfunction-symbol families: ";
        append_feature_names_std(out, admitted_functions(v.required_features));
        out += "\nquantifiers admitted: ";
        out += admits_quantifiers(v.required_features) ? "yes" : "no";
        out += "\n";
    }
    out += "note: "; out += std::string(v.note); out += "\n";
    out += "implemented features ("; out += std::to_string(v.implemented.size()); out += "):\n";
    for (const auto& f : v.implemented) { out += "  + "; out += std::string(f); out += "\n"; }
    out += "unsupported features ("; out += std::to_string(v.unsupported.size()); out += "):\n";
    for (const auto& f : v.unsupported) { out += "  - "; out += std::string(f); out += "\n"; }
    out += "unknown features ("; out += std::to_string(v.unknown.size()); out += "):\n";
    for (const auto& f : v.unknown) { out += "  ? "; out += std::string(f); out += "\n"; }
    return out;
}

// ---------------------------------------------------------------------------
// Small, allocation-free query surface (additive). These constexpr/noexcept
// wrappers are intended for hot-path wiring (e.g. gating `set-logic` or
// building diagnostics) where constructing a full LogicValidation report would
// be wasteful. They are HONEST by construction: `logic_is_fully_decided` is
// always false, `classify_logic` never yields a "supported" state, and
// `logic_required_features` returns 0 for unrecognized names. They are pure
// metadata queries - none of them makes Session accept a logic, and executable
// status is derived solely from the wired fragments. They do not mutate or
// extend the catalog or the registry.
// ---------------------------------------------------------------------------

/// @implstring Named convenience queries over the SMT-LIB 2.6 catalog. All are
/// constexpr-evaluable, noexcept and deterministic; they never claim full
/// support and never turn a metadata-only name into an executable logic.
/// `is_known_logic` mirrors `LogicValidation::known`, `has_executable_fragment`
/// mirrors `LogicValidation::executable_fragment`, `classify_logic` mirrors
/// `LogicValidation::status`, and `logic_required_features` mirrors
/// `LogicValidation::required_features` (0 for unknown names). Keeping these
/// as distinct allocated-nothing helpers lets a coordinator query many logic
/// names cheaply while `validate_logic` remains the authoritative report.

/// True iff `name` is a recognized SMT-LIB 2.6 catalog logic (metadata only).
constexpr bool is_known_logic(std::string_view name) noexcept {
    return find_catalog_logic(name) != nullptr;
}

/// True iff a bounded executable fragment is wired for `name` in Session.
constexpr bool has_executable_fragment(std::string_view name) noexcept {
    return find_executable_fragment(name) != nullptr;
}

/// Cheap tri-state honesty classification without building a report.
constexpr LogicStatus classify_logic(std::string_view name) noexcept {
    if (!is_known_logic(name)) return LogicStatus::unknown_logic;
    return has_executable_fragment(name) ? LogicStatus::partial_fragment
                                         : LogicStatus::unsupported_logic;
}

/// Feature tags the logic's language admits; 0 for unrecognized names.
constexpr std::uint32_t logic_required_features(std::string_view name) noexcept {
    const LogicCatalogEntry* entry = find_catalog_logic(name);
    return entry ? entry->features : 0u;
}

/// Honesty invariant: this implementation NEVER fully decides a catalog logic.
constexpr bool logic_is_fully_decided(std::string_view /*name*/) noexcept {
    return false;
}

/// Number of recognized SMT-LIB 2.6 catalog logic names.
constexpr std::size_t catalog_logic_count() noexcept {
    return logic_catalog.size();
}

} // namespace smtlib2
