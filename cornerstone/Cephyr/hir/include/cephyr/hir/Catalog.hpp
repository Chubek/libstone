#pragma once

#include <cephyr/diagnostics.hpp>
#include <cephyr/hir/Analysis.hpp>
#include <cephyr/hir/HIR.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cephyr::hir {

enum class GuardKind {
    IsConstant,
    IsZero,
    IsOne,
    IsAllOnes,
    IsPowerOfTwo,
    IsNonZero,
    SameValue,
    FitsUnsigned,
    FitsSigned,
    TypeBitsAtMost,
    TypeBitsAtLeast,
    SameType,
};

struct Guard {
    GuardKind kind = GuardKind::IsConstant;
    std::string var;
    std::string other;
    unsigned bits = 0;
};

struct Pattern {
    enum class Kind {
        Bind,
        Integer,
        Op,
        Any,
        Log2,
        Mask,
        AllOnes,
        Fold,
        Neg,
    };

    Kind kind = Kind::Any;
    std::string binding;
    std::uint64_t integer = 0;
    Op op = Op::Invalid;
    std::vector<Pattern> args;
    Op fold_op = Op::Invalid;
};

struct Rule {
    std::string name;
    Pattern match;
    std::vector<Guard> guards;
    Pattern replace;
    std::string summary;
};

struct RewritePass {
    std::string id;
    std::string summary;
    std::string phase = "canonicalize";
    unsigned min_opt = 1;
    std::vector<Rule> rules;
};

struct AnalysisSpec {
    std::string id;
    std::string summary;
    AnalysisKind kind = AnalysisKind::ConstantPropagation;
};

struct ScheduleConfig {
    unsigned window = 16;
    unsigned alu_latency = 1;
    unsigned mul_latency = 3;
    unsigned div_latency = 20;
    unsigned load_latency = 4;
    unsigned store_latency = 1;
    unsigned branch_latency = 1;
    unsigned call_latency = 8;
    unsigned alu_ports = 2;
    unsigned mul_ports = 1;
    unsigned div_ports = 1;
    unsigned load_ports = 1;
    unsigned store_ports = 1;
    unsigned branch_ports = 1;
    unsigned call_ports = 1;
    bool enabled = true;
};

struct LoweringStage {
    std::string id;
    std::string summary;
    std::string kind;
    std::string input;
    std::string output;
    ScheduleConfig schedule;
};

struct Catalog {
    std::vector<RewritePass> passes;
    std::vector<AnalysisSpec> analyses;
    std::vector<LoweringStage> lowerings;
    std::string content_hash; // FNV-1a over every loaded catalog file.

    [[nodiscard]] const RewritePass *find_pass(std::string_view id) const;
    [[nodiscard]] const AnalysisSpec *find_analysis(std::string_view id) const;
    [[nodiscard]] const LoweringStage *find_lowering(std::string_view id) const;
};

// Load and validate every *.hirpass, *.hiranalyze and *.hirlower file in the
// directory. File names and identifiers must agree. Errors use stable
// hir.catalog.* codes and never leave a partially accepted catalog.
[[nodiscard]] bool load_catalog(const std::string &directory, Catalog &catalog,
                                cephyr::Diagnostics &diagnostics);

// Load a single JSON document. `expected_id` is optional; when present the
// document id must equal it.
[[nodiscard]] bool load_document(std::string_view text, std::string_view filename,
                                 std::string_view expected_id, Catalog &catalog,
                                 cephyr::Diagnostics &diagnostics);

[[nodiscard]] std::vector<const RewritePass *> select_passes(const Catalog &catalog, unsigned opt,
                                                             const std::vector<std::string> &only);

[[nodiscard]] std::string catalog_fingerprint(const Catalog &catalog);

} // namespace cephyr::hir
