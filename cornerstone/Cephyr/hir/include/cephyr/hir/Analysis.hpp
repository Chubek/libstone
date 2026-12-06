#pragma once

#include <cephyr/hir/HIR.hpp>
#include <cephyr/hir/Verify.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace cephyr::hir {

enum class AnalysisKind {
    UseDef,
    Dominance,
    Liveness,
    ConstantPropagation,
    KnownBits,
    Range,
    LoopInfo,
    Alias,
    RegisterPressure,
    Statistics,
};

[[nodiscard]] std::optional<AnalysisKind> parse_analysis_kind(std::string_view name);
[[nodiscard]] const char *analysis_kind_name(AnalysisKind kind);

struct KnownBits {
    std::uint64_t zero = 0; // Bits known to be zero.
    std::uint64_t one = 0;  // Bits known to be one.

    [[nodiscard]] bool known_constant() const { return (zero & one) == 0 && (zero | one) != 0; }
    [[nodiscard]] std::uint64_t value_if_constant() const { return one; }
};

struct Range {
    bool defined = false;
    std::uint64_t low = 0;
    std::uint64_t high = ~0ull;
};

struct BlockLiveness {
    std::vector<unsigned> use;
    std::vector<unsigned> def;
    std::vector<unsigned> live_in;
    std::vector<unsigned> live_out;
};

struct Facts {
    FunctionShape shape;
    std::vector<unsigned> use_count;
    std::vector<std::optional<std::uint64_t>> constants;
    std::vector<KnownBits> known_bits;
    std::vector<Range> ranges;
    std::vector<BlockLiveness> liveness;
    std::vector<std::pair<unsigned, unsigned>> back_edges;
    std::vector<unsigned> loop_headers;
    std::vector<unsigned> pointer_roots; // Conservative alias class per value.
    unsigned max_live = 0;
    unsigned instruction_count = 0;
    unsigned memory_operations = 0;

    [[nodiscard]] std::optional<std::uint64_t> constant(unsigned value) const;
    [[nodiscard]] bool may_alias(unsigned left, unsigned right) const;
};

struct AnalysisOptions {
    std::vector<AnalysisKind> enabled;
    bool all = true;
};

[[nodiscard]] Facts analyze_function(const Function &function, const FunctionShape &shape,
                                     AnalysisOptions options = {});

} // namespace cephyr::hir
