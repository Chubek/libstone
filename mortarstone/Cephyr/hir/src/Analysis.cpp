#include <cephyr/hir/Analysis.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <unordered_set>

namespace cephyr::hir {
namespace {

constexpr unsigned no_value = std::numeric_limits<unsigned>::max();

std::uint64_t mask_for_type(const Type &type)
{
    const unsigned bits = type.storage_bits();
    if (bits == 0 || bits >= 64)
        return ~0ull;
    return (1ull << bits) - 1ull;
}

std::uint64_t normalize(const Type &type, std::uint64_t value)
{
    return value & mask_for_type(type);
}

std::int64_t signed_value(const Type &type, std::uint64_t value)
{
    const unsigned bits = type.storage_bits() == 0 ? 64 : type.storage_bits();
    value = normalize(type, value);
    if (bits >= 64)
        return static_cast<std::int64_t>(value);
    const std::uint64_t sign = 1ull << (bits - 1);
    if ((value & sign) == 0)
        return static_cast<std::int64_t>(value);
    return static_cast<std::int64_t>(value | ~mask_for_type(type));
}

std::optional<std::uint64_t> fold(Op op, const Type &type,
                                  const std::vector<std::optional<std::uint64_t>> &args)
{
    if (args.size() != op_arity(op))
        return std::nullopt;
    for (const auto &arg : args) {
        if (!arg)
            return std::nullopt;
    }
    const auto a = *args[0];
    const auto b = args.size() > 1 ? *args[1] : 0;
    const auto c = args.size() > 2 ? *args[2] : 0;
    const auto raw = [&](std::uint64_t value) { return normalize(type, value); };
    switch (op) {
    case Op::Const:
        return a;
    case Op::Copy:
        return raw(a);
    case Op::Add:
        return raw(a + b);
    case Op::Sub:
        return raw(a - b);
    case Op::Mul:
        return raw(a * b);
    case Op::DivS: {
        const std::int64_t left = signed_value(type, a);
        const std::int64_t right = signed_value(type, b);
        if (right == 0)
            return raw(~0ull);
        if (right == -1 && left == std::numeric_limits<std::int64_t>::min())
            return raw(static_cast<std::uint64_t>(left));
        return raw(static_cast<std::uint64_t>(left / right));
    }
    case Op::DivU:
        return b == 0 ? raw(~0ull) : raw(a / b);
    case Op::RemS: {
        const std::int64_t left = signed_value(type, a);
        const std::int64_t right = signed_value(type, b);
        if (right == 0)
            return raw(a);
        return raw(static_cast<std::uint64_t>(left % right));
    }
    case Op::RemU:
        return b == 0 ? raw(a) : raw(a % b);
    case Op::And:
        return raw(a & b);
    case Op::Or:
        return raw(a | b);
    case Op::Xor:
        return raw(a ^ b);
    case Op::Shl: {
        const unsigned width = type.storage_bits() == 0 ? 64 : type.storage_bits();
        return raw(a << (b % width));
    }
    case Op::LShr: {
        const unsigned width = type.storage_bits() == 0 ? 64 : type.storage_bits();
        return raw(a >> (b % width));
    }
    case Op::AShr: {
        const unsigned width = type.storage_bits() == 0 ? 64 : type.storage_bits();
        return raw(static_cast<std::uint64_t>(signed_value(type, a) >> (b % width)));
    }
    case Op::Eq:
        return raw(a == b ? 1 : 0);
    case Op::Ne:
        return raw(a != b ? 1 : 0);
    case Op::SLt:
        return raw(signed_value(type, a) < signed_value(type, b) ? 1 : 0);
    case Op::SLtEq:
        return raw(signed_value(type, a) <= signed_value(type, b) ? 1 : 0);
    case Op::ULt:
        return raw(normalize(type, a) < normalize(type, b) ? 1 : 0);
    case Op::ULtEq:
        return raw(normalize(type, a) <= normalize(type, b) ? 1 : 0);
    case Op::Select:
        return raw(a != 0 ? b : c);
    case Op::ZExt:
        return raw(a);
    case Op::SExt:
        return raw(static_cast<std::uint64_t>(signed_value(type, a)));
    case Op::Trunc:
        return raw(a);
    default:
        return std::nullopt;
    }
}

std::uint64_t type_mask(const Type &type)
{
    return mask_for_type(type);
}

void add_use(std::vector<unsigned> &list, unsigned value)
{
    if (std::find(list.begin(), list.end(), value) == list.end())
        list.push_back(value);
}

void collect_block_liveness(const Function &function, Facts &facts)
{
    facts.liveness.assign(function.blocks.size(), {});
    for (unsigned b = 0; b < function.blocks.size(); ++b) {
        auto &live = facts.liveness[b];
        std::vector<bool> defined(function.values.size(), false);
        for (const unsigned parameter : function.blocks[b].params) {
            defined[parameter] = true;
            add_use(live.def, parameter);
        }
        for (const auto &inst : function.blocks[b].insts) {
            for (const unsigned arg : inst.args) {
                if (!defined[arg])
                    add_use(live.use, arg);
            }
            if (inst.has_result) {
                defined[inst.result] = true;
                add_use(live.def, inst.result);
            }
        }
        const auto &term = function.blocks[b].terminator;
        if (term.kind == Terminator::Kind::Ret || term.kind == Terminator::Kind::CBr) {
            if (!defined[term.value])
                add_use(live.use, term.value);
        }
        for (const unsigned arg : term.args) {
            if (!defined[arg])
                add_use(live.use, arg);
        }
        for (const unsigned arg : term.false_args) {
            if (!defined[arg])
                add_use(live.use, arg);
        }
    }

    bool changed = true;
    unsigned rounds = 0;
    while (changed && rounds++ < 128) {
        changed = false;
        for (unsigned b = function.blocks.size(); b-- > 0;) {
            auto &block = facts.liveness[b];
            std::vector<unsigned> out;
            for (const unsigned successor : facts.shape.successors[b]) {
                for (const unsigned value : facts.liveness[successor].live_in)
                    add_use(out, value);
            }
            std::vector<unsigned> in = block.use;
            for (const unsigned value : out) {
                if (std::find(block.def.begin(), block.def.end(), value) == block.def.end())
                    add_use(in, value);
            }
            std::sort(out.begin(), out.end());
            std::sort(in.begin(), in.end());
            if (out != block.live_out || in != block.live_in) {
                block.live_out = std::move(out);
                block.live_in = std::move(in);
                changed = true;
            }
        }
    }

    facts.max_live = 0;
    for (const auto &block : facts.liveness)
        facts.max_live = std::max(facts.max_live, static_cast<unsigned>(block.live_in.size()));
}

void compute_constants(const Function &function, Facts &facts)
{
    facts.constants.assign(function.values.size(), std::nullopt);
    for (const unsigned parameter : function.params)
        facts.constants[parameter] = std::nullopt;

    bool changed = true;
    unsigned rounds = 0;
    while (changed && rounds++ < 256) {
        changed = false;
        // Block parameters join constants from every predecessor edge.
        for (unsigned b = 0; b < function.blocks.size(); ++b) {
            const auto &block = function.blocks[b];
            for (unsigned i = 0; i < block.params.size(); ++i) {
                const unsigned value = block.params[i];
                std::optional<std::uint64_t> joined;
                bool first = true;
                bool consistent = true;
                for (const unsigned predecessor : facts.shape.predecessors[b]) {
                    const auto &term = function.blocks[predecessor].terminator;
                    for (std::size_t edge = 0; edge < term.args.size(); ++edge) {
                        if (term.kind == Terminator::Kind::Br && edge < term.args.size())
                            (void)edge;
                    }
                    std::vector<const std::vector<unsigned> *> edges;
                    if (term.kind == Terminator::Kind::Br) {
                        edges.push_back(&term.args);
                    } else if (term.kind == Terminator::Kind::CBr) {
                        if (term.target == block.name)
                            edges.push_back(&term.args);
                        if (term.false_target == block.name)
                            edges.push_back(&term.false_args);
                    }
                    if (edges.empty()) {
                        consistent = false;
                        break;
                    }
                    for (const auto *incoming : edges) {
                        if (i >= incoming->size()) {
                            consistent = false;
                            break;
                        }
                        const auto candidate = facts.constants[(*incoming)[i]];
                        if (first) {
                            joined = candidate;
                            first = false;
                        } else if (joined != candidate) {
                            consistent = false;
                            break;
                        }
                    }
                    if (!consistent)
                        break;
                }
                if (consistent && joined && facts.constants[value] != joined) {
                    facts.constants[value] = joined;
                    changed = true;
                }
            }
        }
        for (const auto &block : function.blocks) {
            for (const auto &inst : block.insts) {
                if (!inst.has_result)
                    continue;
                std::vector<std::optional<std::uint64_t>> args;
                for (const unsigned arg : inst.args)
                    args.push_back(facts.constants[arg]);
                std::optional<std::uint64_t> value;
                if (inst.op == Op::Const)
                    value = inst.imm;
                else if (inst.op == Op::Select && args.size() == 3 && args[0])
                    value = *args[0] != 0 ? args[1] : args[2];
                else if (args.size() == op_arity(inst.op))
                    value = fold(inst.op, inst.type, args);
                if (value && facts.constants[inst.result] != value) {
                    facts.constants[inst.result] = value;
                    changed = true;
                }
            }
        }
    }
}

void compute_known_bits(const Function &function, Facts &facts)
{
    facts.known_bits.assign(function.values.size(), {});
    for (const auto &block : function.blocks) {
        for (const auto &inst : block.insts) {
            if (!inst.has_result)
                continue;
            KnownBits result;
            const std::uint64_t mask = type_mask(inst.type);
            if (inst.op == Op::Const) {
                const std::uint64_t value = normalize(inst.type, inst.imm);
                result.zero = (~value) & mask;
                result.one = value & mask;
            } else if (!inst.args.empty()) {
                const KnownBits &left = facts.known_bits[inst.args[0]];
                const KnownBits *right =
                    inst.args.size() > 1 ? &facts.known_bits[inst.args[1]] : nullptr;
                switch (inst.op) {
                case Op::Copy:
                    result = left;
                    break;
                case Op::And:
                    if (right) {
                        result.zero = (left.zero | right->zero) & mask;
                        result.one = (left.one & right->one) & mask;
                    }
                    break;
                case Op::Or:
                    if (right) {
                        result.zero = (left.zero & right->zero) & mask;
                        result.one = (left.one | right->one) & mask;
                    }
                    break;
                case Op::Xor:
                    if (right) {
                        result.zero = (left.zero & right->zero) | (left.one & right->one);
                        result.one = (left.one & right->zero) | (left.zero & right->one);
                        result.zero &= mask;
                        result.one &= mask;
                    }
                    break;
                case Op::Shl:
                case Op::LShr:
                case Op::AShr: {
                    if (right && (right->zero | right->one)) {
                        const unsigned shift = static_cast<unsigned>(right->one % 64);
                        if (inst.op == Op::Shl) {
                            result.zero = (left.zero << shift) & mask;
                            result.one = (left.one << shift) & mask;
                        } else {
                            result.zero = (left.zero >> shift) & mask;
                            result.one = (left.one >> shift) & mask;
                        }
                    }
                    break;
                }
                case Op::Eq:
                case Op::Ne:
                case Op::SLt:
                case Op::SLtEq:
                case Op::ULt:
                case Op::ULtEq: {
                    result.zero = ~1ull & mask;
                    break;
                }
                case Op::Select: {
                    if (inst.args.size() == 3) {
                        const KnownBits &yes = facts.known_bits[inst.args[1]];
                        const KnownBits &no = facts.known_bits[inst.args[2]];
                        result.zero = (yes.zero | no.zero) & mask;
                        result.one = (yes.one & no.one) & mask;
                    }
                    break;
                }
                default:
                    break;
                }
            }
            facts.known_bits[inst.result] = result;
        }
    }
}

bool op_is_signed(Op op);

void compute_ranges(const Function &function, Facts &facts)
{
    facts.ranges.assign(function.values.size(), {});
    const auto full = [](const Type &type) {
        Range range;
        range.defined = true;
        range.low = 0;
        range.high = type_mask(type);
        return range;
    };
    for (const auto &block : function.blocks) {
        for (const auto &inst : block.insts) {
            if (!inst.has_result)
                continue;
            Range result = full(inst.type);
            if (inst.op == Op::Const) {
                result.low = result.high = normalize(inst.type, inst.imm);
            } else if (!inst.args.empty()) {
                const Range &left = facts.ranges[inst.args[0]];
                const Range *right =
                    inst.args.size() > 1 ? &facts.ranges[inst.args[1]] : nullptr;
                if (left.defined && right && right->defined) {
                    switch (inst.op) {
                    case Op::Add:
                        result.low = left.low + right->low;
                        result.high = left.high + right->high;
                        break;
                    case Op::Sub:
                        result.low = left.low - right->high;
                        result.high = left.high - right->low;
                        break;
                    case Op::Mul:
                        result.low = left.low * right->low;
                        result.high = left.high * right->high;
                        break;
                    case Op::And:
                        result.low = 0;
                        result.high = std::min(left.high, right->high);
                        break;
                    case Op::Or:
                    case Op::Xor:
                        result.low = 0;
                        result.high = type_mask(inst.type);
                        break;
                    case Op::DivS:
                    case Op::DivU:
                    case Op::RemS:
                    case Op::RemU:
                        result.low = 0;
                        if (op_is_signed(inst.op)) {
                            const auto magnitude = [](std::int64_t value) -> std::uint64_t {
                                return value < 0 ? static_cast<std::uint64_t>(-(value + 1)) + 1
                                                 : static_cast<std::uint64_t>(value);
                            };
                            result.high = std::max(magnitude(static_cast<std::int64_t>(left.high)),
                                                   magnitude(static_cast<std::int64_t>(left.low)));
                        } else {
                            result.high = left.high;
                        }
                        break;
                    case Op::Eq:
                    case Op::Ne:
                    case Op::SLt:
                    case Op::SLtEq:
                    case Op::ULt:
                    case Op::ULtEq:
                        result.low = 0;
                        result.high = 1;
                        break;
                    default:
                        break;
                    }
                } else if (inst.args.size() == 3) {
                    const Range &yes = facts.ranges[inst.args[1]];
                    const Range &no = facts.ranges[inst.args[2]];
                    if (yes.defined && no.defined) {
                        result.low = std::min(yes.low, no.low);
                        result.high = std::max(yes.high, no.high);
                    }
                }
            }
            facts.ranges[inst.result] = result;
        }
    }
}

bool op_is_signed(Op op)
{
    return op == Op::DivS || op == Op::RemS || op == Op::SLt || op == Op::SLtEq ||
           op == Op::AShr;
}

void compute_pointer_roots(const Function &function, Facts &facts)
{
    facts.pointer_roots.assign(function.values.size(), no_value);
    unsigned next_root = 0;
    for (const unsigned parameter : function.params) {
        if (function.values[parameter].type.is_pointer())
            facts.pointer_roots[parameter] = next_root++;
    }
    for (const auto &block : function.blocks) {
        for (const auto &inst : block.insts) {
            if (!inst.has_result)
                continue;
            const unsigned result = inst.result;
            if (!function.values[result].type.is_pointer())
                continue;
            if (inst.op == Op::Copy && !inst.args.empty()) {
                facts.pointer_roots[result] = facts.pointer_roots[inst.args[0]];
            } else if (inst.op == Op::PtrAdd && !inst.args.empty()) {
                facts.pointer_roots[result] = facts.pointer_roots[inst.args[0]];
            } else if (inst.op == Op::Select && inst.args.size() == 3) {
                const unsigned left = facts.pointer_roots[inst.args[1]];
                const unsigned right = facts.pointer_roots[inst.args[2]];
                facts.pointer_roots[result] = left == right ? left : next_root++;
            } else {
                facts.pointer_roots[result] = next_root++;
            }
        }
    }
}

} // namespace

std::optional<AnalysisKind> parse_analysis_kind(std::string_view name)
{
    if (name == "use-def")
        return AnalysisKind::UseDef;
    if (name == "dominance")
        return AnalysisKind::Dominance;
    if (name == "liveness")
        return AnalysisKind::Liveness;
    if (name == "constant-propagation")
        return AnalysisKind::ConstantPropagation;
    if (name == "known-bits")
        return AnalysisKind::KnownBits;
    if (name == "range")
        return AnalysisKind::Range;
    if (name == "loop-info")
        return AnalysisKind::LoopInfo;
    if (name == "alias")
        return AnalysisKind::Alias;
    if (name == "register-pressure")
        return AnalysisKind::RegisterPressure;
    if (name == "statistics")
        return AnalysisKind::Statistics;
    return std::nullopt;
}

const char *analysis_kind_name(AnalysisKind kind)
{
    switch (kind) {
    case AnalysisKind::UseDef: return "use-def";
    case AnalysisKind::Dominance: return "dominance";
    case AnalysisKind::Liveness: return "liveness";
    case AnalysisKind::ConstantPropagation: return "constant-propagation";
    case AnalysisKind::KnownBits: return "known-bits";
    case AnalysisKind::Range: return "range";
    case AnalysisKind::LoopInfo: return "loop-info";
    case AnalysisKind::Alias: return "alias";
    case AnalysisKind::RegisterPressure: return "register-pressure";
    case AnalysisKind::Statistics: return "statistics";
    }
    return "unknown";
}

std::optional<std::uint64_t> Facts::constant(unsigned value) const
{
    if (value >= constants.size())
        return std::nullopt;
    return constants[value];
}

bool Facts::may_alias(unsigned left, unsigned right) const
{
    if (left == right)
        return true;
    if (left >= pointer_roots.size() || right >= pointer_roots.size())
        return true;
    const unsigned a = pointer_roots[left];
    const unsigned b = pointer_roots[right];
    if (a == no_value || b == no_value)
        return true;
    return a == b;
}

Facts analyze_function(const Function &function, const FunctionShape &shape,
                       AnalysisOptions options)
{
    Facts facts;
    facts.shape = shape;
    facts.use_count.assign(function.values.size(), 0);
    facts.pointer_roots.assign(function.values.size(), no_value);

    for (const auto &block : function.blocks) {
        for (const auto &inst : block.insts) {
            ++facts.instruction_count;
            if (inst.op == Op::Load || inst.op == Op::Store || inst.op == Op::Call)
                ++facts.memory_operations;
            for (const unsigned arg : inst.args) {
                if (arg < facts.use_count.size())
                    ++facts.use_count[arg];
            }
        }
        const auto &term = block.terminator;
        if (term.kind == Terminator::Kind::Ret || term.kind == Terminator::Kind::CBr) {
            if (term.value < facts.use_count.size())
                ++facts.use_count[term.value];
        }
        for (const unsigned arg : term.args) {
            if (arg < facts.use_count.size())
                ++facts.use_count[arg];
        }
        for (const unsigned arg : term.false_args) {
            if (arg < facts.use_count.size())
                ++facts.use_count[arg];
        }
    }

    const auto enabled = [&](AnalysisKind kind) {
        return options.all ||
               std::find(options.enabled.begin(), options.enabled.end(), kind) !=
                   options.enabled.end();
    };

    // Constant propagation is always available: rewrites use it to justify
    // literal replacements without a second analysis request.
    compute_constants(function, facts);
    if (enabled(AnalysisKind::KnownBits))
        compute_known_bits(function, facts);
    if (enabled(AnalysisKind::Range))
        compute_ranges(function, facts);
    if (enabled(AnalysisKind::Liveness) || enabled(AnalysisKind::RegisterPressure))
        collect_block_liveness(function, facts);
    if (enabled(AnalysisKind::LoopInfo)) {
        for (unsigned source = 0; source < function.blocks.size(); ++source) {
            for (const unsigned target : facts.shape.successors[source]) {
                if (target <= source && block_dominates(facts.shape, target, source)) {
                    facts.back_edges.emplace_back(source, target);
                    if (std::find(facts.loop_headers.begin(), facts.loop_headers.end(), target) ==
                        facts.loop_headers.end())
                        facts.loop_headers.push_back(target);
                }
            }
        }
    }
    if (enabled(AnalysisKind::Alias))
        compute_pointer_roots(function, facts);
    return facts;
}

} // namespace cephyr::hir
