#ifndef CEPHYR_FACT_IR_HPP
#define CEPHYR_FACT_IR_HPP

#include "src/mir_verify.h"
#include "src/rewrite_passes.hpp"

#include <cephyr/diagnostics.hpp>
#include <cephyr/target.hpp>
#include <novostone/Datalog/Datalog.hpp>
#include <SatieCDCL.hpp>
#include <SatieTheoryUtils.hpp>
#include <weighstone/support/KnownBitMasks.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <exception>
#include <memory>
#include <locale>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <tuple>

namespace cephyr::factir {
namespace dl = novostone::datalog;

inline constexpr std::string_view schema = "cephyr-factir-v2";
inline constexpr dl::Limits relation_limits{150'000, 1'500'000};

using Bits = weighstone::support::KnownBitMasks<std::uint64_t>;
struct KnownBitsRow {
    std::size_t function;
    ArchonValue value;
    Bits bits;
};

// ---------------------------------------------------------------------------
// Typed relations
//
// Every row carries an explicit ProofStatus. The three statuses are never
// merged: `proven` facts are exact structural consequences of the verified
// MIR, `conservative` facts are sound over-approximations, and `statistical`
// facts are profile evidence that no proof may consume. Rows are stored in a
// deterministic order (status first, then the relation's key fields) and carry
// a content hash (`stable_id`) that does not depend on insertion order.
// ---------------------------------------------------------------------------
enum class ProofStatus : std::uint8_t { proven = 0, conservative = 1, statistical = 2 };

inline constexpr std::string_view proof_status_name(ProofStatus status) noexcept
{
    switch (status) {
    case ProofStatus::proven: return "proven";
    case ProofStatus::conservative: return "conservative";
    case ProofStatus::statistical: return "statistical";
    }
    return "statistical";
}

// Only `proven` may authorize a transformation. A `conservative` fact may be
// consumed only in the direction where its over-approximation is safe, and a
// `statistical` fact may only influence a heuristic.
inline constexpr bool authorizes_rewrite(ProofStatus status) noexcept
{
    return status == ProofStatus::proven;
}

namespace detail {
inline constexpr std::uint64_t fnv_basis = 1469598103934665603ULL;
inline constexpr std::uint64_t fnv_prime = 1099511628211ULL;

inline std::uint64_t hash_byte(std::uint64_t h, std::uint64_t byte) noexcept
{
    return (h ^ (byte & 0xffu)) * fnv_prime;
}
inline std::uint64_t hash_u64(std::uint64_t h, std::uint64_t value) noexcept
{
    for (unsigned i = 0; i < 8; ++i)
        h = hash_byte(h, value >> (i * 8));
    return h;
}
inline std::uint64_t hash_text(std::uint64_t h, std::string_view text) noexcept
{
    for (const unsigned char c : text)
        h = hash_byte(h, c);
    return h;
}
inline std::uint64_t hash_status(std::uint64_t h, ProofStatus status) noexcept
{
    return hash_u64(h, static_cast<std::uint64_t>(status));
}
} // namespace detail

enum class CallKind : std::uint8_t { direct = 0, indirect = 1 };
enum class EscapeKind : std::uint8_t { returned = 0, stored = 1, call_argument = 2 };

inline constexpr std::string_view call_kind_name(CallKind kind) noexcept
{
    return kind == CallKind::direct ? "direct" : "indirect";
}
inline constexpr std::string_view escape_kind_name(EscapeKind kind) noexcept
{
    switch (kind) {
    case EscapeKind::returned: return "returned";
    case EscapeKind::stored: return "stored";
    case EscapeKind::call_argument: return "call_argument";
    }
    return "call_argument";
}

// A natural loop header discovered from the CFG: `block` dominates one of its
// predecessors and is the target of that back edge. `latches` counts the back
// edges and `body_size` counts the blocks in the union of their natural loops.
struct LoopHeaderRow {
    std::size_t function = 0;
    std::uint32_t block = 0;
    std::uint32_t depth = 0;
    std::uint32_t latches = 0;
    std::uint32_t body_size = 0;
    ProofStatus status = ProofStatus::conservative;

    auto tie() const noexcept
    {
        return std::tie(status, function, block, depth, latches, body_size);
    }
    std::uint64_t stable_id() const noexcept
    {
        auto h = detail::hash_text(detail::fnv_basis, "loop_header");
        h = detail::hash_status(h, status);
        h = detail::hash_u64(h, function);
        h = detail::hash_u64(h, block);
        h = detail::hash_u64(h, depth);
        h = detail::hash_u64(h, latches);
        return detail::hash_u64(h, body_size);
    }
};

// A block-parameter phi at a loop header whose latch updates it by adding or
// subtracting a value. `step` is meaningful only when `constant_step` holds.
struct InductionVariableRow {
    std::size_t function = 0;
    std::uint32_t header = 0;
    ArchonValue phi = ARCHON_MIR_NONE;
    std::int64_t step = 0;
    bool constant_step = false;
    ProofStatus status = ProofStatus::conservative;

    auto tie() const noexcept
    {
        return std::tie(status, function, header, phi, constant_step, step);
    }
    std::uint64_t stable_id() const noexcept
    {
        auto h = detail::hash_text(detail::fnv_basis, "induction_variable");
        h = detail::hash_status(h, status);
        h = detail::hash_u64(h, function);
        h = detail::hash_u64(h, header);
        h = detail::hash_u64(h, phi);
        h = detail::hash_u64(h, constant_step ? 1u : 0u);
        return detail::hash_u64(h, static_cast<std::uint64_t>(step));
    }
};

// A call site. `callee` is non-empty only for a direct call, where the symbol
// is an exact property of the verified MIR; an indirect call records only that
// a call exists and is therefore conservative.
struct CallTargetRow {
    std::size_t function = 0;
    std::uint32_t block = 0;
    ArchonValue dst = ARCHON_MIR_NONE;
    std::string callee;
    CallKind kind = CallKind::direct;
    ProofStatus status = ProofStatus::proven;

    auto tie() const noexcept
    {
        return std::tie(status, function, block, dst, kind, callee);
    }
    std::uint64_t stable_id() const noexcept
    {
        auto h = detail::hash_text(detail::fnv_basis, "call_target");
        h = detail::hash_status(h, status);
        h = detail::hash_u64(h, function);
        h = detail::hash_u64(h, block);
        h = detail::hash_u64(h, dst);
        h = detail::hash_u64(h, static_cast<std::uint64_t>(kind));
        return detail::hash_text(h, callee);
    }
};

// A whole-function effect summary. Every flag is a may-property, so the row is
// always conservative; `pure` is true only when no instruction, call, or trap
// terminator can observe or change state.
struct FunctionEffectRow {
    std::size_t function = 0;
    bool reads_memory = false;
    bool writes_memory = false;
    bool may_trap = false;
    bool calls_direct = false;
    bool calls_indirect = false;
    bool returns_value = false;
    bool pure = false;
    ProofStatus status = ProofStatus::conservative;

    auto tie() const noexcept
    {
        return std::tie(status, function, reads_memory, writes_memory, may_trap,
                        calls_direct, calls_indirect, returns_value, pure);
    }
    std::uint64_t stable_id() const noexcept
    {
        auto h = detail::hash_text(detail::fnv_basis, "function_effect");
        h = detail::hash_status(h, status);
        h = detail::hash_u64(h, function);
        return detail::hash_u64(h, (reads_memory ? 1u : 0u) | (writes_memory ? 2u : 0u) |
                                   (may_trap ? 4u : 0u) | (calls_direct ? 8u : 0u) |
                                   (calls_indirect ? 16u : 0u) | (returns_value ? 32u : 0u) |
                                   (pure ? 64u : 0u));
    }
};

// A value that leaves the function's local SSA scope.
struct EscapingValueRow {
    std::size_t function = 0;
    ArchonValue value = ARCHON_MIR_NONE;
    EscapeKind kind = EscapeKind::returned;
    ProofStatus status = ProofStatus::conservative;

    auto tie() const noexcept
    {
        return std::tie(status, function, value, kind);
    }
    std::uint64_t stable_id() const noexcept
    {
        auto h = detail::hash_text(detail::fnv_basis, "escaping_value");
        h = detail::hash_status(h, status);
        h = detail::hash_u64(h, function);
        h = detail::hash_u64(h, value);
        return detail::hash_u64(h, static_cast<std::uint64_t>(kind));
    }
};

// A branch probability. FactIR has no profile input, so no row is produced by
// the MIR analysis; rows may only be attached from measured profile data and
// are always statistical.
struct BranchProbabilityRow {
    std::size_t function = 0;
    std::uint32_t block = 0;
    std::uint32_t target = 0;
    double probability = 0.0;
    ProofStatus status = ProofStatus::statistical;

    auto tie() const noexcept
    {
        return std::tie(status, function, block, target, probability);
    }
    std::uint64_t stable_id() const noexcept
    {
        auto h = detail::hash_text(detail::fnv_basis, "branch_probability");
        h = detail::hash_status(h, status);
        h = detail::hash_u64(h, function);
        h = detail::hash_u64(h, block);
        h = detail::hash_u64(h, target);
        return detail::hash_u64(h, std::bit_cast<std::uint64_t>(probability));
    }
};

// An immutable, deterministically ordered set of rows. Constructing a Relation
// sorts by `tie()` (status first) and removes duplicates, so the iteration
// order depends only on row content.
template <class Row>
class Relation {
public:
    using value_type = Row;
    using const_iterator = typename std::vector<Row>::const_iterator;

    Relation() = default;
    explicit Relation(std::vector<Row> rows) : rows_(std::move(rows)) { canonicalize(); }

    const_iterator begin() const noexcept { return rows_.begin(); }
    const_iterator end() const noexcept { return rows_.end(); }
    std::size_t size() const noexcept { return rows_.size(); }
    bool empty() const noexcept { return rows_.empty(); }
    const std::vector<Row> &rows() const noexcept { return rows_; }

    std::size_t count(ProofStatus status) const noexcept
    {
        return static_cast<std::size_t>(std::count_if(rows_.begin(), rows_.end(),
            [status](const Row &row) { return row.status == status; }));
    }

    Relation filtered(ProofStatus status) const
    {
        std::vector<Row> out;
        out.reserve(rows_.size());
        for (const auto &row : rows_)
            if (row.status == status)
                out.push_back(row);
        return Relation(std::move(out));
    }

    const Row *find(std::uint64_t stable_id) const noexcept
    {
        for (const auto &row : rows_)
            if (row.stable_id() == stable_id)
                return &row;
        return nullptr;
    }

    Relation merged(const Relation &other) const
    {
        std::vector<Row> out(rows_);
        out.insert(out.end(), other.rows_.begin(), other.rows_.end());
        return Relation(std::move(out));
    }

private:
    void canonicalize()
    {
        std::sort(rows_.begin(), rows_.end(),
                  [](const Row &a, const Row &b) { return a.tie() < b.tie(); });
        rows_.erase(std::unique(rows_.begin(), rows_.end(),
                                [](const Row &a, const Row &b) { return a.tie() == b.tie(); }),
                    rows_.end());
    }

    std::vector<Row> rows_;
};

// An immutable snapshot. Copies share the same storage, so an iterator obtained
// from a snapshot stays valid for as long as any copy of that snapshot is
// alive. Adding facts never mutates a snapshot: `RelationSetBuilder::freeze()`
// and `RelationSet::extended()` return new snapshots and leave earlier ones,
// and their iterators, untouched.
class RelationSet {
public:
    struct Data {
        Relation<LoopHeaderRow> loop_headers;
        Relation<InductionVariableRow> induction_variables;
        Relation<CallTargetRow> call_targets;
        Relation<FunctionEffectRow> function_effects;
        Relation<EscapingValueRow> escaping_values;
        Relation<BranchProbabilityRow> branch_probabilities;
    };

    RelationSet() : data_(std::make_shared<const Data>()) {}
    explicit RelationSet(Data data) : data_(std::make_shared<const Data>(std::move(data))) {}

    const Relation<LoopHeaderRow> &loop_headers() const noexcept { return data_->loop_headers; }
    const Relation<InductionVariableRow> &induction_variables() const noexcept
    {
        return data_->induction_variables;
    }
    const Relation<CallTargetRow> &call_targets() const noexcept { return data_->call_targets; }
    const Relation<FunctionEffectRow> &function_effects() const noexcept
    {
        return data_->function_effects;
    }
    const Relation<EscapingValueRow> &escaping_values() const noexcept
    {
        return data_->escaping_values;
    }
    const Relation<BranchProbabilityRow> &branch_probabilities() const noexcept
    {
        return data_->branch_probabilities;
    }

    bool empty() const noexcept
    {
        return loop_headers().empty() && induction_variables().empty() && call_targets().empty() &&
            function_effects().empty() && escaping_values().empty() && branch_probabilities().empty();
    }

    std::size_t size() const noexcept
    {
        return loop_headers().size() + induction_variables().size() + call_targets().size() +
            function_effects().size() + escaping_values().size() + branch_probabilities().size();
    }

    RelationSet extended(const RelationSet &other) const
    {
        Data data;
        data.loop_headers = loop_headers().merged(other.loop_headers());
        data.induction_variables = induction_variables().merged(other.induction_variables());
        data.call_targets = call_targets().merged(other.call_targets());
        data.function_effects = function_effects().merged(other.function_effects());
        data.escaping_values = escaping_values().merged(other.escaping_values());
        data.branch_probabilities = branch_probabilities().merged(other.branch_probabilities());
        return RelationSet(std::move(data));
    }

    // Deterministic text export. Status is the first tuple element of every row
    // so the three proof classes can never be read as one set.
    std::string dump() const
    {
        std::ostringstream out;
        out.imbue(std::locale::classic());
        out << "[loop_header]\n";
        for (const auto &row : loop_headers())
            out << '(' << proof_status_name(row.status) << ", " << row.function << ", "
                << row.block << ", " << row.depth << ", " << row.latches << ", "
                << row.body_size << ", " << row.stable_id() << ")\n";
        out << "[induction_variable]\n";
        for (const auto &row : induction_variables())
            out << '(' << proof_status_name(row.status) << ", " << row.function << ", "
                << row.header << ", " << row.phi << ", " << row.step << ", "
                << (row.constant_step ? "constant" : "variable") << ", " << row.stable_id()
                << ")\n";
        out << "[call_target]\n";
        for (const auto &row : call_targets())
            out << '(' << proof_status_name(row.status) << ", " << row.function << ", "
                << row.block << ", " << row.dst << ", " << call_kind_name(row.kind) << ", \""
                << row.callee << "\", " << row.stable_id() << ")\n";
        out << "[function_effect]\n";
        for (const auto &row : function_effects())
            out << '(' << proof_status_name(row.status) << ", " << row.function << ", "
                << (row.reads_memory ? 1 : 0) << ", " << (row.writes_memory ? 1 : 0) << ", "
                << (row.may_trap ? 1 : 0) << ", " << (row.calls_direct ? 1 : 0) << ", "
                << (row.calls_indirect ? 1 : 0) << ", " << (row.returns_value ? 1 : 0) << ", "
                << (row.pure ? 1 : 0) << ", " << row.stable_id() << ")\n";
        out << "[escaping_value]\n";
        for (const auto &row : escaping_values())
            out << '(' << proof_status_name(row.status) << ", " << row.function << ", "
                << row.value << ", " << escape_kind_name(row.kind) << ", " << row.stable_id()
                << ")\n";
        out << "[branch_probability]\n";
        for (const auto &row : branch_probabilities())
            out << '(' << proof_status_name(row.status) << ", " << row.function << ", "
                << row.block << ", " << row.target << ", " << row.probability << ", "
                << row.stable_id() << ")\n";
        return out.str();
    }

private:
    std::shared_ptr<const Data> data_;
};

// Mutable accumulator. Its own state is not a snapshot; call `freeze()` to
// obtain one. Freezing twice yields equal snapshots.
class RelationSetBuilder {
public:
    void add(const LoopHeaderRow &row) { loop_headers_.push_back(row); }
    void add(const InductionVariableRow &row) { induction_variables_.push_back(row); }
    void add(const CallTargetRow &row) { call_targets_.push_back(row); }
    void add(const FunctionEffectRow &row) { function_effects_.push_back(row); }
    void add(const EscapingValueRow &row) { escaping_values_.push_back(row); }

    // Branch probabilities are statistical evidence. A row claiming any other
    // status is rejected instead of being silently reclassified.
    void add(const BranchProbabilityRow &row)
    {
        if (row.status != ProofStatus::statistical)
            throw std::invalid_argument("branch probabilities must be statistical");
        if (!std::isfinite(row.probability) || row.probability < 0.0 || row.probability > 1.0)
            throw std::invalid_argument("branch probability must be finite and in [0, 1]");
        branch_probabilities_.push_back(row);
    }

    RelationSet freeze() const
    {
        RelationSet::Data data;
        data.loop_headers = Relation<LoopHeaderRow>(loop_headers_);
        data.induction_variables = Relation<InductionVariableRow>(induction_variables_);
        data.call_targets = Relation<CallTargetRow>(call_targets_);
        data.function_effects = Relation<FunctionEffectRow>(function_effects_);
        data.escaping_values = Relation<EscapingValueRow>(escaping_values_);
        data.branch_probabilities = Relation<BranchProbabilityRow>(branch_probabilities_);
        return RelationSet(std::move(data));
    }

private:
    std::vector<LoopHeaderRow> loop_headers_;
    std::vector<InductionVariableRow> induction_variables_;
    std::vector<CallTargetRow> call_targets_;
    std::vector<FunctionEffectRow> function_effects_;
    std::vector<EscapingValueRow> escaping_values_;
    std::vector<BranchProbabilityRow> branch_probabilities_;
};

struct Result {
    // Sorted by (function ordinal, SSA value). IDs are unique within a function.
    std::vector<std::pair<std::size_t, ArchonValue>> preferred;
    std::vector<KnownBitsRow> known_bits;
    std::vector<std::tuple<ArchonBackendFactKind, std::size_t, std::size_t, std::uint32_t>> coordinates;
    // Typed relations for this translation unit. Immutable once published.
    RelationSet relations;
    std::string source_mir, triple, architecture, abi;
    std::filesystem::path specification;
    std::string smtlib, facts;
    std::size_t rewrites = 0;
    bool budget_exceeded = false;

    static int prefer(const void *user, std::size_t function, std::size_t, ArchonValue dst) noexcept
    {
        const auto &rows = static_cast<const Result *>(user)->preferred;
        return std::binary_search(rows.begin(), rows.end(), std::pair{function, dst});
    }

    static int query_known_bits(const void *user, std::size_t function, ArchonValue value,
                                std::uint64_t *zero, std::uint64_t *one) noexcept
    {
        const auto &rows = static_cast<const Result *>(user)->known_bits;
        const auto i = std::lower_bound(rows.begin(), rows.end(), std::pair{function, value},
            [](const KnownBitsRow &row, auto id) { return std::pair{row.function, row.value} < id; });
        if (i == rows.end() || i->function != function || i->value != value)
            return 0;
        *zero = i->bits.zero;
        *one = i->bits.one;
        return 1;
    }

    bool matches(std::string_view mir, const Target &target) const
    {
        return !budget_exceeded && source_mir == mir && triple == target.triple &&
            architecture == target.architecture && abi == target.abi &&
            specification == target.specification;
    }

    bool contains(ArchonBackendFactKind kind, std::size_t function, std::size_t block,
                  std::uint32_t key) const noexcept
    {
        switch (kind) {
        case ARCHON_BACKEND_FACT_OBSERVABLE_INPUT:
            return prefer(this, function, block, key);
        case ARCHON_BACKEND_FACT_CONTROL_EDGE:
        case ARCHON_BACKEND_FACT_RETURN_VALUE:
            return std::binary_search(coordinates.begin(), coordinates.end(),
                                      std::tuple{kind, function, block, key});
        }
        return false;
    }
};

inline satie::SolveResult solve_obligation(satie::theory::Encoder &enc, std::uint64_t conflict_budget)
{
    satie::CNF cnf;
    for (auto &clause : enc.take_clauses())
        cnf.add_clause(std::move(clause));
    satie::CDCLSolver solver(std::move(cnf));
    solver.set_conflict_budget(conflict_budget);
    return solver.solve();
}

// The proof checks for a counterexample to wrap_add64(x, k) == copy64(x).
// Carry-out is explicitly dropped.
inline satie::SolveResult prove_add_constant(std::uint64_t k, std::uint64_t conflict_budget = 256)
{
    satie::theory::Encoder enc(1);
    std::vector<satie::Lit> x(64), constant(64), difference(64);
    for (std::size_t bit = 0; bit < 64; ++bit) {
        x[bit] = enc.fresh_lit();
        constant[bit] = ((k >> bit) & 1u) ? enc.const_true() : enc.const_false();
    }
    auto sum = enc.ripple_add(x, constant, enc.const_false());
    for (std::size_t bit = 0; bit < 64; ++bit)
        difference[bit] = enc.lxor2(sum[bit], x[bit]);
    enc.add_clause(std::move(difference));
    return solve_obligation(enc, conflict_budget);
}

// eq(eq(x,0),0) yields the i64 zero-extension of (x != 0).
inline satie::SolveResult prove_boolize(std::uint64_t known_zero)
{
    satie::theory::Encoder enc(1);
    auto nonzero = enc.const_false();
    std::vector<satie::Lit> x(64);
    for (unsigned bit = 0; bit < 64; ++bit) {
        x[bit] = (known_zero >> bit) & 1 ? enc.const_false() : enc.fresh_lit();
        nonzero = enc.lor2(nonzero, x[bit]);
    }
    x[0] = enc.lxor2(nonzero, x[0]);
    enc.add_clause(std::move(x)); // At least one result bit differs.
    return solve_obligation(enc, 256);
}

inline dl::Program rules()
{
    using enum dl::Type;
    const auto f = dl::Term::var("Function"), x = dl::Term::var("Input"),
               y = dl::Term::var("Middle"), z = dl::Term::var("Output");
    dl::Program program;
    program.declare("flow", {Integer, Integer, Integer});
    program.declare("sink", {Integer, Integer});
    program.declare("control_edge", {Integer, Integer, Integer});
    program.declare("return_value", {Integer, Integer, Integer});
    program.declare("direct_call", {Integer, Symbol});
    program.declare("function", {Integer, Symbol});
    program.declare("dependency", {Integer, Integer, Integer}, true);
    program.declare("observable_input", {Integer, Integer}, true);
    program.add({{"dependency", {f, x, z}}, {{"flow", {f, x, z}}}});
    program.add({{"dependency", {f, x, z}}, {{"flow", {f, x, y}}, {"dependency", {f, y, z}}}});
    program.add({{"observable_input", {f, x}}, {{"sink", {f, x}}}});
    program.add({{"observable_input", {f, x}}, {{"flow", {f, x, y}}, {"observable_input", {f, y}}}});
    return program;
}

inline bool pure(ArchonMIROpcode op)
{
    switch (op) {
    case ARCHON_MIR_CONST: case ARCHON_MIR_COPY:
    case ARCHON_MIR_ADD: case ARCHON_MIR_SUB: case ARCHON_MIR_MUL:
    case ARCHON_MIR_AND: case ARCHON_MIR_OR: case ARCHON_MIR_XOR:
    case ARCHON_MIR_SHL: case ARCHON_MIR_LSHR: case ARCHON_MIR_ASHR:
    case ARCHON_MIR_EQ: case ARCHON_MIR_SLT: case ARCHON_MIR_ULT:
    case ARCHON_MIR_TRUNC: case ARCHON_MIR_ZEXT: case ARCHON_MIR_SEXT:
        return true;
    default:
        return false; // Includes checked arithmetic, calls, memory, and all unmodeled ops.
    }
}

namespace detail {
inline bool reads_memory(ArchonMIROpcode op) noexcept
{
    switch (op) {
    case ARCHON_MIR_LOAD: case ARCHON_MIR_LOAD_S8: case ARCHON_MIR_LOAD_U8:
    case ARCHON_MIR_LOAD_S16: case ARCHON_MIR_LOAD_U16: case ARCHON_MIR_LOAD_S32:
    case ARCHON_MIR_LOAD_U32: case ARCHON_MIR_LOAD_PTR: case ARCHON_MIR_LOAD_FUNC_PTR:
    case ARCHON_MIR_FLOAD:
        return true;
    default:
        return false;
    }
}

inline bool writes_memory(ArchonMIROpcode op) noexcept
{
    switch (op) {
    case ARCHON_MIR_STORE: case ARCHON_MIR_STORE8: case ARCHON_MIR_STORE16:
    case ARCHON_MIR_STORE32: case ARCHON_MIR_STORE_PTR: case ARCHON_MIR_STORE_FUNC_PTR:
    case ARCHON_MIR_FSTORE:
        return true;
    default:
        return false;
    }
}

inline bool stores_value(ArchonMIROpcode op) noexcept
{
    return writes_memory(op);
}

inline bool may_trap_op(ArchonMIROpcode op) noexcept
{
    switch (op) {
    case ARCHON_MIR_DIV_S: case ARCHON_MIR_REM_S: case ARCHON_MIR_DIV_U: case ARCHON_MIR_REM_U:
    case ARCHON_MIR_ADD_CHECKED_S: case ARCHON_MIR_SUB_CHECKED_S:
    case ARCHON_MIR_DIV_CHECKED_S: case ARCHON_MIR_MUL_CHECKED_S:
        return true;
    default:
        return false;
    }
}

inline bool is_call(ArchonMIROpcode op) noexcept
{
    return op == ARCHON_MIR_CALL || op == ARCHON_MIR_CALL_INDIRECT;
}
} // namespace detail

// Builds the typed relations for one verified module. The module is the
// authoritative source: every row is derived from it and nothing is guessed.
// Loop headers and induction variables require an exactly converged dominator
// computation; if the bounded fixed point does not converge, no loop facts are
// emitted at all rather than an unsound approximation.
inline RelationSet build_relations(const ArchonMIRModule &module)
{
    RelationSetBuilder builder;
    for (std::size_t f = 0; f < module.function_count; ++f) {
        const ArchonMIRFunction &fn = module.functions[f];
        const auto function = static_cast<std::size_t>(f);

        bool reads = false, writes = false, traps = false;
        bool direct = false, indirect = false, returns = false, all_pure = true;
        for (std::size_t b = 0; b < fn.block_count; ++b) {
            const ArchonMIRBlock &block = fn.blocks[b];
            for (std::size_t i = 0; i < block.inst_count; ++i) {
                const ArchonMIRInst &ins = block.insts[i];
                reads = reads || detail::reads_memory(ins.op);
                writes = writes || detail::writes_memory(ins.op);
                traps = traps || detail::may_trap_op(ins.op);
                if (ins.op == ARCHON_MIR_CALL)
                    direct = true;
                if (ins.op == ARCHON_MIR_CALL_INDIRECT)
                    indirect = true;
                if (!pure(ins.op))
                    all_pure = false;
                if (detail::stores_value(ins.op) && ins.b != ARCHON_MIR_NONE)
                    builder.add(EscapingValueRow{function, ins.b, EscapeKind::stored,
                                                 ProofStatus::conservative});
                if (detail::is_call(ins.op)) {
                    for (std::size_t a = 0; a < ins.arg_count; ++a)
                        if (ins.args[a] != ARCHON_MIR_NONE)
                            builder.add(EscapingValueRow{function, ins.args[a],
                                                         EscapeKind::call_argument,
                                                         ProofStatus::conservative});
                    const bool is_direct = ins.op == ARCHON_MIR_CALL;
                    builder.add(CallTargetRow{function, static_cast<std::uint32_t>(b), ins.dst,
                                              is_direct && ins.symbol ? std::string(ins.symbol)
                                                                      : std::string(),
                                              is_direct ? CallKind::direct : CallKind::indirect,
                                              is_direct ? ProofStatus::proven
                                                        : ProofStatus::conservative});
                }
            }
            if (block.term.kind == ARCHON_MIR_TRAP)
                traps = true;
            if (block.term.kind == ARCHON_MIR_RETURN) {
                if (block.term.value != ARCHON_MIR_NONE) {
                    returns = true;
                    builder.add(EscapingValueRow{function, block.term.value,
                                                 EscapeKind::returned,
                                                 ProofStatus::conservative});
                }
            }
        }
        if (direct || indirect)
            traps = true;
        builder.add(FunctionEffectRow{function, reads, writes, traps, direct, indirect, returns,
                                      all_pure && !traps, ProofStatus::conservative});

        const std::size_t n = fn.block_count;
        if (n < 2)
            continue;

        std::vector<std::vector<std::uint32_t>> preds(n), succs(n);
        const auto link = [&](std::size_t from, const ArchonMIREdge &edge) {
            if (edge.target < n) {
                succs[from].push_back(edge.target);
                preds[edge.target].push_back(static_cast<std::uint32_t>(from));
            }
        };
        for (std::size_t b = 0; b < n; ++b) {
            const ArchonMIRTerm &term = fn.blocks[b].term;
            if (term.kind == ARCHON_MIR_BR)
                link(b, term.yes);
            else if (term.kind == ARCHON_MIR_CBR) {
                link(b, term.yes);
                link(b, term.no);
            }
        }

        // Reachable blocks in reverse postorder.
        std::vector<std::uint32_t> postorder;
        postorder.reserve(n);
        {
            std::vector<bool> seen(n, false);
            std::vector<std::pair<std::uint32_t, std::size_t>> stack;
            seen[0] = true;
            stack.emplace_back(0, 0);
            while (!stack.empty()) {
                const auto node = stack.back().first;
                auto &next = stack.back().second;
                if (next < succs[node].size()) {
                    const auto successor = succs[node][next++];
                    if (!seen[successor]) {
                        seen[successor] = true;
                        stack.emplace_back(successor, 0);
                    }
                } else {
                    postorder.push_back(node);
                    stack.pop_back();
                }
            }
        }
        std::vector<bool> reachable(n, false);
        for (const auto b : postorder)
            reachable[b] = true;
        std::reverse(postorder.begin(), postorder.end());

        const std::size_t words = (n + 63) / 64;
        std::vector<std::uint64_t> dominators(n * words, ~std::uint64_t{0});
        for (std::size_t w = 1; w < words; ++w)
            dominators[w] = 0;
        dominators[0] = 1;
        bool converged = false;
        std::vector<std::uint64_t> scratch(words);
        for (std::size_t sweep = 0; sweep <= n && !converged; ++sweep) {
            bool changed = false;
            for (const auto b : postorder) {
                if (b == 0)
                    continue;
                std::fill(scratch.begin(), scratch.end(), ~std::uint64_t{0});
                bool any = false;
                for (const auto p : preds[b]) {
                    if (!reachable[p])
                        continue;
                    any = true;
                    for (std::size_t w = 0; w < words; ++w)
                        scratch[w] &= dominators[p * words + w];
                }
                if (!any)
                    continue;
                scratch[b / 64] |= std::uint64_t{1} << (b % 64);
                for (std::size_t w = 0; w < words; ++w) {
                    if (dominators[b * words + w] != scratch[w]) {
                        dominators[b * words + w] = scratch[w];
                        changed = true;
                    }
                }
            }
            converged = !changed;
        }
        if (!converged)
            continue; // No loop facts from an unconverged dominator approximation.

        const auto dominates = [&](std::uint32_t a, std::uint32_t b) {
            return (dominators[b * words + a / 64] >> (a % 64)) & 1u;
        };

        struct LoopInfo {
            std::vector<std::uint32_t> latches;
            std::vector<bool> body;
            std::uint32_t body_size = 0;
        };
        std::vector<LoopInfo> loops(n);
        std::vector<bool> is_header(n, false);
        for (std::size_t u = 0; u < n; ++u) {
            if (!reachable[u])
                continue;
            for (const auto v : succs[u]) {
                if (!reachable[v] || !dominates(v, static_cast<std::uint32_t>(u)))
                    continue;
                is_header[v] = true;
                loops[v].latches.push_back(static_cast<std::uint32_t>(u));
                if (loops[v].body.empty())
                    loops[v].body.assign(n, false);
                loops[v].body[v] = true;
                std::vector<std::uint32_t> work{static_cast<std::uint32_t>(u)};
                while (!work.empty()) {
                    const auto x = work.back();
                    work.pop_back();
                    if (loops[v].body[x])
                        continue;
                    loops[v].body[x] = true;
                    for (const auto p : preds[x])
                        if (!loops[v].body[p])
                            work.push_back(p);
                }
            }
        }
        for (auto &loop : loops)
            for (const bool in_body : loop.body)
                loop.body_size += in_body ? 1u : 0u;

        for (std::size_t h = 0; h < n; ++h) {
            if (!is_header[h])
                continue;
            std::uint32_t depth = 1;
            for (std::size_t other = 0; other < n; ++other)
                if (other != h && is_header[other] && loops[other].body[h] &&
                    loops[other].body_size > loops[h].body_size)
                    ++depth;
            builder.add(LoopHeaderRow{function, static_cast<std::uint32_t>(h), depth,
                                      static_cast<std::uint32_t>(loops[h].latches.size()),
                                      loops[h].body_size, ProofStatus::proven});

            // Canonical block-parameter induction variables. The native MIR
            // lowering keeps most loop-carried values in locals, so this only
            // matches MIR that actually uses block parameters.
            const LoopInfo &info = loops[h];
            const ArchonMIREdge *back = nullptr;
            if (info.latches.size() == 1) {
                const auto latch = info.latches.front();
                const ArchonMIRTerm &term = fn.blocks[latch].term;
                if (term.kind == ARCHON_MIR_BR && term.yes.target == h)
                    back = &term.yes;
                else if (term.kind == ARCHON_MIR_CBR) {
                    if (term.yes.target == h)
                        back = &term.yes;
                    else if (term.no.target == h)
                        back = &term.no;
                }
            }
            if (!back)
                continue;
            const auto latch = info.latches.front();
            std::size_t preheaders = 0;
            for (const auto p : preds[h])
                if (!info.body[p])
                    ++preheaders;
            const ArchonMIRBlock &header = fn.blocks[h];
            for (std::size_t i = 0; i < header.param_count && i < back->arg_count; ++i) {
                const ArchonValue phi = header.params[i];
                const ArchonValue update = back->args[i];
                if (phi == ARCHON_MIR_NONE || update == ARCHON_MIR_NONE)
                    continue;
                const ArchonMIRInst *definition = nullptr;
                for (std::size_t k = 0; k < fn.blocks[latch].inst_count; ++k)
                    if (fn.blocks[latch].insts[k].dst == update)
                        definition = &fn.blocks[latch].insts[k];
                if (!definition ||
                    (definition->op != ARCHON_MIR_ADD && definition->op != ARCHON_MIR_SUB))
                    continue;
                const bool left = definition->a == phi && definition->b != phi;
                const bool right = definition->b == phi && definition->a != phi;
                if (!left && !right)
                    continue;
                const ArchonValue other = left ? definition->b : definition->a;
                const ArchonMIRInst *constant = nullptr;
                for (std::size_t k = 0; k < fn.blocks[latch].inst_count; ++k)
                    if (fn.blocks[latch].insts[k].dst == other &&
                        fn.blocks[latch].insts[k].op == ARCHON_MIR_CONST)
                        constant = &fn.blocks[latch].insts[k];
                if (!constant) {
                    builder.add(InductionVariableRow{function, static_cast<std::uint32_t>(h),
                                                     phi, 0, false,
                                                     ProofStatus::conservative});
                    continue;
                }
                const std::int64_t step = definition->op == ARCHON_MIR_SUB
                    ? static_cast<std::int64_t>(0 - constant->imm)
                    : static_cast<std::int64_t>(constant->imm);
                builder.add(InductionVariableRow{function, static_cast<std::uint32_t>(h), phi,
                                                 step, true,
                                                 preheaders == 1 ? ProofStatus::proven
                                                                 : ProofStatus::conservative});
            }
        }
    }
    return builder.freeze();
}

inline Bits infer_bits(const ArchonMIRInst &ins, Bits a, Bits b)
{
    switch (ins.op) {
    case ARCHON_MIR_CONST: return {~ins.imm, ins.imm};
    case ARCHON_MIR_COPY: return a;
    case ARCHON_MIR_AND: return a.bit_and(b);
    case ARCHON_MIR_OR: return a.bit_or(b);
    case ARCHON_MIR_XOR: return a.bit_xor(b);
    case ARCHON_MIR_LOAD_U8: return {~UINT64_C(0xff), 0};
    case ARCHON_MIR_LOAD_U16: return {~UINT64_C(0xffff), 0};
    case ARCHON_MIR_LOAD_U32: return {~UINT64_C(0xffffffff), 0};
    case ARCHON_MIR_EQ: case ARCHON_MIR_SLT: case ARCHON_MIR_ULT:
        return {~UINT64_C(1), 0};
    case ARCHON_MIR_SHL: case ARCHON_MIR_LSHR:
        if (b.all_known(UINT64_MAX) && b.one < 64) {
            if (b.one == 0)
                return a;
            if (ins.op == ARCHON_MIR_SHL)
                return {(a.zero << b.one) | ((UINT64_C(1) << b.one) - 1), a.one << b.one};
            return {(a.zero >> b.one) | (UINT64_MAX << (64 - b.one)), a.one >> b.one};
        }
        return {};
    case ARCHON_MIR_TRUNC: case ARCHON_MIR_ZEXT: case ARCHON_MIR_SEXT: {
        if (ins.imm == 64)
            return a;
        const auto sign = UINT64_C(1) << (ins.imm - 1); // Verified width 1..63.
        const auto upper = ~(sign * 2 - 1);
        return {(a.zero & ~upper) | ((ins.op != ARCHON_MIR_SEXT || (a.zero & sign)) ? upper : 0),
                (a.one & ~upper) | ((ins.op == ARCHON_MIR_SEXT && (a.one & sign)) ? upper : 0)};
    }
    default:
        return {};
    }
}

// Each known bit is true on every execution reaching its SSA definition.
// Initialize to unknown (including every loop backedge) and only refine by
// sound local transfers and intersection across ALL incoming edges. Each
// partial solution is sound, so bounding sweeps only loses precision.
inline std::vector<Bits> function_known_bits(const ArchonMIRFunction &fn)
{
    std::vector<Bits> bits(fn.value_count);
    std::vector<std::vector<const ArchonMIREdge *>> incoming(fn.block_count);
    for (std::size_t b = 0; b < fn.block_count; ++b) {
        const auto &term = fn.blocks[b].term;
        if (term.kind == ARCHON_MIR_BR || term.kind == ARCHON_MIR_CBR)
            incoming[term.yes.target].push_back(&term.yes);
        if (term.kind == ARCHON_MIR_CBR)
            incoming[term.no.target].push_back(&term.no);
    }
    for (unsigned sweep = 0; sweep < 8; ++sweep) {
        bool changed = false;
        const auto set = [&](ArchonValue v, Bits next) {
            if (bits[v].zero != next.zero || bits[v].one != next.one) {
                bits[v] = next;
                changed = true;
            }
        };
        const auto get = [&](ArchonValue v) { return v == ARCHON_MIR_NONE ? Bits{} : bits[v]; };
        for (std::size_t b = 0; b < fn.block_count; ++b) {
            const auto &block = fn.blocks[b];
            for (std::size_t i = 0; i < block.param_count; ++i) {
                const auto &pred = incoming[b];
                if (fn.types[block.params[i]] != ARCHON_MIR_I64 || pred.empty())
                    continue;
                auto joined = get(pred.front()->args[i]);
                for (std::size_t e = 1; e < pred.size(); ++e)
                    joined = joined.join(get(pred[e]->args[i]));
                set(block.params[i], joined);
            }
            for (std::size_t i = 0; i < block.inst_count; ++i) {
                const auto &ins = block.insts[i];
                if (ins.dst != ARCHON_MIR_NONE && fn.types[ins.dst] == ARCHON_MIR_I64)
                    set(ins.dst, infer_bits(ins, get(ins.a), get(ins.b)));
            }
        }
        if (!changed)
            break;
    }
    return bits;
}

enum class Identity { add_zero, boolize };
struct Edit {
    std::size_t begin, end;
    ArchonValue dst, source;
    Identity identity;
};

struct Scan {
    std::uint64_t passes;
    std::vector<Edit> edits;
    dl::Facts facts;
    std::exception_ptr error;
    std::size_t row_count = 0;
    bool over_budget = false;
    std::vector<KnownBitsRow> known_bits;
    RelationSet relation_set;

    explicit Scan(std::uint64_t rewrite_passes) : passes(rewrite_passes) {}

    void insert(const char *relation, dl::Tuple row)
    {
        if (!over_budget && facts[relation].insert(std::move(row)).second &&
            ++row_count > relation_limits.facts) {
            facts.clear();
            over_budget = true;
        }
    }

    void collect(const ArchonMIRModule &module, const std::size_t *starts, const std::size_t *ends)
    {
        std::size_t span = 0;
        if (!over_budget)
            relation_set = build_relations(module);
        for (std::size_t f = 0; f < module.function_count; ++f) {
            const auto &fn = module.functions[f];
            const auto fid = static_cast<std::int64_t>(f);
            insert("function", {fid, std::string(fn.name)});
            std::vector<Bits> bits;
            if (!over_budget) {
                bits = function_known_bits(fn);
                for (ArchonValue v = 0; v < bits.size(); ++v)
                    if (bits[v].zero || bits[v].one)
                        known_bits.push_back({f, v, bits[v]});
            }
            std::vector<std::size_t> zero_in_block(passes ? fn.value_count : 0);
            std::vector<ArchonValue> negated(
                pass_enabled(passes, FactIRPass::boolize) ? bits.size() : 0, ARCHON_MIR_NONE);
            for (std::size_t b = 0; b < fn.block_count; ++b) {
                const auto &block = fn.blocks[b];
                const auto sink = [&](ArchonValue v) {
                    if (v != ARCHON_MIR_NONE)
                        insert("sink", {fid, std::int64_t{v}});
                };
                const auto flow = [&](ArchonValue from, ArchonValue to) {
                    insert("flow", {fid, std::int64_t{from}, std::int64_t{to}});
                };
                const auto edge = [&](const ArchonMIREdge &e) {
                    insert("control_edge", {fid, static_cast<std::int64_t>(b), std::int64_t{e.target}});
                    for (std::size_t k = 0; k < e.arg_count; ++k)
                        flow(e.args[k], fn.blocks[e.target].params[k]);
                };
                for (std::size_t i = 0; i < block.inst_count; ++i, ++span) {
                    const auto &ins = block.insts[i];
                    if (passes) {
                        const auto known_zero = [&](ArchonValue v) {
                            return v < zero_in_block.size() && zero_in_block[v] == b + 1;
                        };
                        // A known zero is a literal or the result of a total,
                        // zero-preserving i64 operation on such a value.
                        // The shared verifier validates conversion widths and types.
                        if ((ins.op == ARCHON_MIR_CONST && ins.imm == 0) ||
                            ((ins.op == ARCHON_MIR_COPY || ins.op == ARCHON_MIR_TRUNC ||
                              ins.op == ARCHON_MIR_ZEXT || ins.op == ARCHON_MIR_SEXT) &&
                             known_zero(ins.a))) {
                            zero_in_block[ins.dst] = b + 1;
                        } else if (pass_enabled(passes, FactIRPass::add_zero) &&
                                   ins.op == ARCHON_MIR_ADD && fn.types[ins.dst] == ARCHON_MIR_I64 &&
                                   fn.types[ins.a] == ARCHON_MIR_I64 && fn.types[ins.b] == ARCHON_MIR_I64 &&
                                   (known_zero(ins.a) || known_zero(ins.b))) {
                            edits.push_back({starts[span], ends[span], ins.dst,
                                             known_zero(ins.b) ? ins.a : ins.b, Identity::add_zero});
                        } else if (ins.op == ARCHON_MIR_EQ && !negated.empty() &&
                                   fn.types[ins.a] == ARCHON_MIR_I64 && fn.types[ins.b] == ARCHON_MIR_I64 &&
                                   (known_zero(ins.a) || known_zero(ins.b))) {
                            const auto v = known_zero(ins.b) ? ins.a : ins.b;
                            if (negated[v] != ARCHON_MIR_NONE)
                                edits.push_back({starts[span], ends[span], ins.dst, negated[v], Identity::boolize});
                            // Remember !v only when v itself is a canonical boolean.
                            if ((bits[v].zero | UINT64_C(1)) == UINT64_MAX)
                                negated[ins.dst] = v;
                        }
                    }
                    if (over_budget)
                        continue;
                    const auto operand = [&](ArchonValue v) {
                        if (v == ARCHON_MIR_NONE)
                            return;
                        if (ins.dst != ARCHON_MIR_NONE)
                            flow(v, ins.dst);
                        if (!pure(ins.op))
                            sink(v);
                    };
                    operand(ins.a);
                    operand(ins.b);
                    for (std::size_t a = 0; a < ins.arg_count; ++a)
                        operand(ins.args[a]);
                    if (ins.op == ARCHON_MIR_CALL)
                        insert("direct_call", {fid, std::string(ins.symbol)});
                }
                if (!over_budget) {
                    sink(block.term.value);
                    if (block.term.kind == ARCHON_MIR_RETURN && block.term.value != ARCHON_MIR_NONE)
                        insert("return_value", {fid, static_cast<std::int64_t>(b),
                                                std::int64_t{block.term.value}});
                    if (block.term.kind == ARCHON_MIR_BR || block.term.kind == ARCHON_MIR_CBR)
                        edge(block.term.yes);
                    if (block.term.kind == ARCHON_MIR_CBR)
                        edge(block.term.no);
                }
            }
        }
    }

    static void visit(void *user, const ArchonMIRModule *module, const std::size_t *starts,
                      const std::size_t *ends) noexcept
    {
        auto &self = *static_cast<Scan *>(user);
        try {
            self.collect(*module, starts, ends);
        } catch (...) {
            self.error = std::current_exception();
        }
    }
};

inline bool scan(std::string_view input, Scan &scan, Diagnostics &diag, const std::string &name)
{
    ArchonBackendDiagnostic diagnostic{};
    if (cephyr_visit_mir(input.data(), input.size(), Scan::visit, &scan, &diagnostic) != ARCHON_BACKEND_OK) {
        diag.error("cephyr.factir.mir", diagnostic.message, Location{name});
        return false;
    }
    if (scan.error)
        std::rethrow_exception(scan.error);
    return true;
}

inline std::optional<Result> run(std::string &mir, const Target &target, const std::string &name,
                                  Diagnostics &diag, std::uint64_t passes = ~std::uint64_t{0})
{
    Result result;
    Scan candidates{passes};
    if (!scan(mir, candidates, diag, name))
        return std::nullopt;
    result.smtlib = "(set-logic QF_BV)\n";
    std::string transformed;
    if (!candidates.edits.empty()) {
        result.smtlib += "(declare-fun x () (_ BitVec 64))\n";
        const auto proved = [&](Identity id) {
            const auto count = std::count_if(candidates.edits.begin(), candidates.edits.end(),
                                             [&](const Edit &e) { return e.identity == id; });
            if (!count)
                return false;
            result.smtlib += "(push 1)\n";
            if (id == Identity::add_zero)
                result.smtlib += "; add x,0 -> copy x (verified zero operand)\n"
                                 "(assert (distinct (bvadd x (_ bv0 64)) x))\n";
            else
                result.smtlib += "; eq(eq(x,0),0) -> copy x (known-zero high bits)\n"
                                 "(assert (= ((_ extract 63 1) x) (_ bv0 63)))\n"
                                 "(assert (distinct (ite (= x (_ bv0 64)) (_ bv0 64) (_ bv1 64)) x))\n";
            const auto proof = id == Identity::add_zero ? prove_add_constant(0) : prove_boolize(~UINT64_C(1));
            result.smtlib += "(check-sat)\n(pop 1)\n";
            if (proof.unsatisfiable())
                result.smtlib += "; Satie: unsat; applied to " + std::to_string(count) + " instruction(s)\n";
            else
                result.smtlib += proof.satisfiable() ? "; Satie: sat; not applied\n" :
                                                       "; Satie: unknown; not applied\n";
            return proof.unsatisfiable();
        };
        const bool add = proved(Identity::add_zero), boolean = proved(Identity::boolize);
        std::size_t previous = 0;
        for (const auto &edit : candidates.edits) {
            if (!(edit.identity == Identity::add_zero ? add : boolean))
                continue;
            transformed.append(mir, previous, edit.begin - previous);
            transformed += "copy " + std::to_string(edit.dst) + " " + std::to_string(edit.source);
            previous = edit.end;
            ++result.rewrites;
        }
        if (result.rewrites)
            transformed.append(mir, previous);
    } else if (passes) {
        result.smtlib += "; Cephyr FactIR: no applicable candidate\n";
    } else {
        result.smtlib += "; Cephyr FactIR: rewrite passes disabled\n";
    }
    result.smtlib += "(exit)\n";
    Scan post_rewrite{0};
    const auto &verified_input = result.rewrites ? transformed : mir;
    if (result.rewrites) {
        candidates.facts.clear();
        candidates.known_bits.clear();
        if (!scan(verified_input, post_rewrite, diag, name))
            return std::nullopt;
    }
    auto &relations = result.rewrites ? post_rewrite : candidates;

    const auto program = rules();
    // Stage all facts in this TU-local result. Nothing escapes before the
    // verified MIR and its matching backend coordinates are ready together.
    std::ostringstream dump;
    dump.imbue(std::locale::classic());
    dump << schema << '\n';
    try {
        if (relations.over_budget)
            throw dl::BudgetExceeded("FactIR input relation budget exceeded");
        for (const auto &relation : {"observable_input", "dependency"}) {
            auto rows = program.evaluate(relations.facts, relation, relation_limits).rows;
            if (std::string_view(relation) == "observable_input")
                for (const auto &row : rows)
                    result.preferred.emplace_back(std::get<std::int64_t>(row[0]), std::get<std::int64_t>(row[1]));
            dump << '[' << relation << "]\n" << dl::dump(rows);
        }
        for (const auto &[relation, rows] : relations.facts) {
            const unsigned kind = relation == "control_edge" ? ARCHON_BACKEND_FACT_CONTROL_EDGE :
                relation == "return_value" ? ARCHON_BACKEND_FACT_RETURN_VALUE : 0;
            if (kind)
                for (const auto &row : rows)
                    result.coordinates.emplace_back(static_cast<ArchonBackendFactKind>(kind),
                        std::get<std::int64_t>(row[0]), std::get<std::int64_t>(row[1]),
                        std::get<std::int64_t>(row[2]));
            dump << '[' << relation << "]\n" << dl::dump(rows);
        }
        dump << "[known_bits_i64]\n";
        for (const auto &[f, v, masks] : relations.known_bits) {
            dump << '(' << f << ", " << v << ", " << masks.zero << ", " << masks.one << ")\n";
        }
        dump << relations.relation_set.dump();
        result.relations = std::move(relations.relation_set);
        result.known_bits = std::move(relations.known_bits);
        std::sort(result.coordinates.begin(), result.coordinates.end());
        result.facts = std::move(dump).str();
    } catch (const dl::BudgetExceeded &) {
        result.budget_exceeded = true;
        result.facts = std::string(schema) + "\nDatalog budget exceeded; no facts exported or consumed\n";
        result.preferred.clear();
        result.coordinates.clear();
        result.relations = RelationSet{};
    }
    result.source_mir = verified_input;
    result.triple = target.triple;
    result.architecture = target.architecture;
    result.abi = target.abi;
    result.specification = target.specification;
    if (result.rewrites)
        mir.swap(transformed);
    return result;
}
} // namespace cephyr::factir

#endif
