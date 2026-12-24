#include <cephyr/hir/Rewrite.hpp>

#include <cephyr/hir/Verify.hpp>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <unordered_map>
#include <unordered_set>

namespace cephyr::hir {
namespace {

constexpr unsigned no_value = std::numeric_limits<unsigned>::max();

std::uint64_t mix(std::uint64_t hash, std::uint64_t value)
{
    hash ^= value + 0x9e3779b97f4a7c15ull + (hash << 6) + (hash >> 2);
    return hash;
}

std::uint64_t mix_text(std::uint64_t hash, std::string_view text)
{
    return mix(hash, hash_bytes(text));
}

struct Definition {
    const Inst *inst = nullptr;
    unsigned block = no_value;
    unsigned index = no_value;
};

struct Context {
    const Function &function;
    const Facts &facts;
    std::vector<Definition> definitions;
    const Inst *root = nullptr;

    [[nodiscard]] const Inst *definition(unsigned value) const
    {
        if (value >= definitions.size())
            return nullptr;
        return definitions[value].inst;
    }

    [[nodiscard]] std::optional<std::uint64_t> constant(unsigned value) const
    {
        if (const auto *inst = definition(value)) {
            if (inst->op == Op::Const)
                return normalize_constant(inst->type, inst->imm);
        }
        return facts.constant(value);
    }
};

std::vector<Definition> build_definitions(const Function &function)
{
    std::vector<Definition> definitions(function.values.size());
    for (unsigned b = 0; b < function.blocks.size(); ++b) {
        const auto &block = function.blocks[b];
        for (unsigned i = 0; i < block.insts.size(); ++i) {
            const auto &inst = block.insts[i];
            if (inst.has_result && inst.result < definitions.size())
                definitions[inst.result] = {&inst, b, i};
        }
    }
    return definitions;
}

bool match_pattern(const Pattern &pattern, unsigned value, const Context &context,
                   std::unordered_map<std::string, unsigned> &bindings)
{
    switch (pattern.kind) {
    case Pattern::Kind::Bind: {
        const auto it = bindings.find(pattern.binding);
        if (it != bindings.end())
            return it->second == value;
        bindings[pattern.binding] = value;
        return true;
    }
    case Pattern::Kind::Any:
        return true;
    case Pattern::Kind::Integer: {
        const auto constant = context.constant(value);
        if (!constant)
            return false;
        const Type &type = context.root ? context.root->type : context.function.values[value].type;
        return normalize_constant(type, *constant) == normalize_constant(type, pattern.integer);
    }
    case Pattern::Kind::Op: {
        const Inst *inst = context.definition(value);
        if (!inst || inst->op != pattern.op || inst->args.size() != pattern.args.size())
            return false;
        // A nested effectful producer cannot be consumed by a pure rewrite.
        if (!op_is_pure(inst->op))
            return false;
        for (std::size_t i = 0; i < pattern.args.size(); ++i) {
            if (!match_pattern(pattern.args[i], inst->args[i], context, bindings))
                return false;
        }
        return true;
    }
    case Pattern::Kind::Log2:
    case Pattern::Kind::Mask:
    case Pattern::Kind::AllOnes:
    case Pattern::Kind::Fold:
    case Pattern::Kind::Neg:
        return false;
    }
    return false;
}

bool evaluate_guards(const Rule &rule, const Context &context,
                     const std::unordered_map<std::string, unsigned> &bindings)
{
    const auto bound = [&](const std::string &name) -> std::optional<unsigned> {
        const auto it = bindings.find(name);
        if (it == bindings.end())
            return std::nullopt;
        return it->second;
    };
    const auto constant = [&](const std::string &name) -> std::optional<std::uint64_t> {
        const auto value = bound(name);
        if (!value)
            return std::nullopt;
        return context.constant(*value);
    };
    for (const auto &guard : rule.guards) {
        switch (guard.kind) {
        case GuardKind::IsConstant:
            if (!constant(guard.var))
                return false;
            break;
        case GuardKind::IsZero:
            if (!constant(guard.var) || normalize_constant(context.root->type, *constant(guard.var)) != 0)
                return false;
            break;
        case GuardKind::IsOne:
            if (!constant(guard.var) || normalize_constant(context.root->type, *constant(guard.var)) != 1)
                return false;
            break;
        case GuardKind::IsAllOnes:
            if (!constant(guard.var) || normalize_constant(context.root->type, *constant(guard.var)) !=
                                       normalize_constant(context.root->type, ~0ull))
                return false;
            break;
        case GuardKind::IsPowerOfTwo:
            if (!constant(guard.var) || !is_power_of_two(normalize_constant(context.root->type,
                                                                           *constant(guard.var))))
                return false;
            break;
        case GuardKind::IsNonZero:
            if (!constant(guard.var) || normalize_constant(context.root->type, *constant(guard.var)) == 0)
                return false;
            break;
        case GuardKind::SameValue: {
            const auto left = bound(guard.var);
            const auto right = bound(guard.other);
            if (!left || !right || *left != *right)
                return false;
            break;
        }
        case GuardKind::FitsUnsigned: {
            const auto value = constant(guard.var);
            if (!value || guard.bits == 0 || guard.bits > 64)
                return false;
            const std::uint64_t limit = guard.bits == 64 ? ~0ull : (1ull << guard.bits) - 1ull;
            if (normalize_constant(context.root->type, *value) > limit)
                return false;
            break;
        }
        case GuardKind::FitsSigned: {
            const auto value = constant(guard.var);
            if (!value || guard.bits == 0 || guard.bits > 64)
                return false;
            const std::int64_t signed_value =
                constant_as_signed(context.root->type, *value);
            const std::int64_t min = guard.bits == 64
                                         ? std::numeric_limits<std::int64_t>::min()
                                         : -(1ll << (guard.bits - 1));
            const std::int64_t max = guard.bits == 64
                                         ? std::numeric_limits<std::int64_t>::max()
                                         : (1ll << (guard.bits - 1)) - 1;
            if (signed_value < min || signed_value > max)
                return false;
            break;
        }
        case GuardKind::TypeBitsAtMost:
            if (context.root->type.storage_bits() > guard.bits)
                return false;
            break;
        case GuardKind::TypeBitsAtLeast:
            if (context.root->type.storage_bits() < guard.bits)
                return false;
            break;
        case GuardKind::SameType: {
            const auto value = bound(guard.var);
            if (!value || context.function.values[*value].type != context.root->type)
                return false;
            break;
        }
        }
    }
    return true;
}

std::optional<std::uint64_t> fold_constants(Op op, const Type &type,
                                            const std::vector<std::uint64_t> &raw)
{
    std::vector<std::optional<std::uint64_t>> args;
    for (const auto value : raw)
        args.push_back(value);
    // Local fold mirrors Analysis.cpp and is intentionally small. It is used
    // only for rules whose guard already established constants.
    if (args.size() != op_arity(op))
        return std::nullopt;
    for (const auto &arg : args) {
        if (!arg)
            return std::nullopt;
    }
    const auto mask = [&] {
        const unsigned bits = type.storage_bits();
        return bits == 0 || bits >= 64 ? ~0ull : (1ull << bits) - 1ull;
    }();
    const auto norm = [&](std::uint64_t value) { return value & mask; };
    const auto signed_of = [&](std::uint64_t value) -> std::int64_t {
        const unsigned bits = type.storage_bits() == 0 ? 64 : type.storage_bits();
        value = norm(value);
        if (bits >= 64)
            return static_cast<std::int64_t>(value);
        const std::uint64_t sign = 1ull << (bits - 1);
        return (value & sign) ? static_cast<std::int64_t>(value | ~mask)
                              : static_cast<std::int64_t>(value);
    };
    const auto a = *args[0];
    const auto b = args.size() > 1 ? *args[1] : 0;
    const auto c = args.size() > 2 ? *args[2] : 0;
    switch (op) {
    case Op::Add: return norm(a + b);
    case Op::Sub: return norm(a - b);
    case Op::Mul: return norm(a * b);
    case Op::And: return norm(a & b);
    case Op::Or: return norm(a | b);
    case Op::Xor: return norm(a ^ b);
    case Op::Shl: return norm(a << (b % (type.storage_bits() ? type.storage_bits() : 64)));
    case Op::LShr: return norm(a >> (b % (type.storage_bits() ? type.storage_bits() : 64)));
    case Op::AShr:
        return norm(static_cast<std::uint64_t>(
            signed_of(a) >> (b % (type.storage_bits() ? type.storage_bits() : 64))));
    case Op::Eq: return norm(a == b ? 1 : 0);
    case Op::Ne: return norm(a != b ? 1 : 0);
    case Op::SLt: return norm(signed_of(a) < signed_of(b) ? 1 : 0);
    case Op::SLtEq: return norm(signed_of(a) <= signed_of(b) ? 1 : 0);
    case Op::ULt: return norm(norm(a) < norm(b) ? 1 : 0);
    case Op::ULtEq: return norm(norm(a) <= norm(b) ? 1 : 0);
    case Op::DivS: {
        const auto right = signed_of(b);
        if (right == 0)
            return norm(~0ull);
        return norm(static_cast<std::uint64_t>(signed_of(a) / right));
    }
    case Op::DivU: return b == 0 ? norm(~0ull) : norm(a / b);
    case Op::RemS: {
        const auto right = signed_of(b);
        if (right == 0)
            return norm(a);
        return norm(static_cast<std::uint64_t>(signed_of(a) % right));
    }
    case Op::RemU: return b == 0 ? norm(a) : norm(a % b);
    case Op::Select: return norm(a != 0 ? b : c);
    case Op::Copy: return norm(a);
    case Op::ZExt: return norm(a);
    case Op::SExt: return norm(static_cast<std::uint64_t>(signed_of(a)));
    case Op::Trunc: return norm(a);
    default: return std::nullopt;
    }
}

struct ReplacementValue {
    enum class Kind { Use, Constant, Instruction } kind = Kind::Use;
    unsigned value = no_value;
    std::uint64_t constant = 0;
    Op op = Op::Invalid;
    std::vector<unsigned> args;
};

bool build_replacement(const Pattern &pattern, const Context &context,
                       const std::unordered_map<std::string, unsigned> &bindings,
                       ReplacementValue &out)
{
    const auto bound = [&](const std::string &name) -> std::optional<unsigned> {
        const auto it = bindings.find(name);
        if (it == bindings.end())
            return std::nullopt;
        return it->second;
    };
    switch (pattern.kind) {
    case Pattern::Kind::Bind: {
        const auto value = bound(pattern.binding);
        if (!value)
            return false;
        out.kind = ReplacementValue::Kind::Use;
        out.value = *value;
        return true;
    }
    case Pattern::Kind::Integer:
        out.kind = ReplacementValue::Kind::Constant;
        out.constant = normalize_constant(context.root->type, pattern.integer);
        return true;
    case Pattern::Kind::AllOnes:
        out.kind = ReplacementValue::Kind::Constant;
        out.constant = normalize_constant(context.root->type, ~0ull);
        return true;
    case Pattern::Kind::Log2: {
        const auto value = bound(pattern.binding);
        const auto constant = value ? context.constant(*value) : std::nullopt;
        if (!constant)
            return false;
        const std::uint64_t normalized = normalize_constant(context.root->type, *constant);
        if (!is_power_of_two(normalized))
            return false;
        out.kind = ReplacementValue::Kind::Constant;
        out.constant = static_cast<std::uint64_t>(std::countr_zero(normalized));
        return true;
    }
    case Pattern::Kind::Mask: {
        const auto value = bound(pattern.binding);
        const auto constant = value ? context.constant(*value) : std::nullopt;
        if (!constant)
            return false;
        out.kind = ReplacementValue::Kind::Constant;
        out.constant = normalize_constant(context.root->type, *constant - 1);
        return true;
    }
    case Pattern::Kind::Neg: {
        const auto value = bound(pattern.binding);
        if (!value)
            return false;
        out.kind = ReplacementValue::Kind::Instruction;
        out.op = Op::Sub;
        out.args = {no_value, *value}; // Zero is materialized by the caller.
        return true;
    }
    case Pattern::Kind::Fold: {
        std::vector<std::uint64_t> values;
        for (const auto &arg : pattern.args) {
            const auto value = bound(arg.binding);
            const auto constant = value ? context.constant(*value) : std::nullopt;
            if (!constant)
                return false;
            values.push_back(*constant);
        }
        const auto folded = fold_constants(pattern.fold_op, context.root->type, values);
        if (!folded)
            return false;
        out.kind = ReplacementValue::Kind::Constant;
        out.constant = *folded;
        return true;
    }
    case Pattern::Kind::Op: {
        out.kind = ReplacementValue::Kind::Instruction;
        out.op = pattern.op;
        for (const auto &arg : pattern.args) {
            if (arg.kind == Pattern::Kind::Bind) {
                const auto value = bound(arg.binding);
                if (!value)
                    return false;
                out.args.push_back(*value);
                continue;
            }
            // Literal-producing patterns are materialized as a preceding
            // constant instruction. A nested instruction would need its own
            // SSA value and is rejected here.
            if (arg.kind == Pattern::Kind::Integer || arg.kind == Pattern::Kind::AllOnes ||
                arg.kind == Pattern::Kind::Log2 || arg.kind == Pattern::Kind::Mask ||
                arg.kind == Pattern::Kind::Fold) {
                out.args.push_back(no_value);
                continue;
            }
            return false;
        }
        return true;
    }
    case Pattern::Kind::Any:
        return false;
    }
    return false;
}

void replace_all_uses(Function &function, unsigned from, unsigned to)
{
    for (auto &block : function.blocks) {
        for (auto &inst : block.insts) {
            for (auto &arg : inst.args) {
                if (arg == from)
                    arg = to;
            }
        }
        auto &term = block.terminator;
        if (term.value == from)
            term.value = to;
        for (auto &arg : term.args) {
            if (arg == from)
                arg = to;
        }
        for (auto &arg : term.false_args) {
            if (arg == from)
                arg = to;
        }
    }
}

unsigned make_constant(Function &function, Block &block, const Type &type, std::uint64_t value,
                       unsigned before_index)
{
    const unsigned id = function.add_value(type, "%memo.const." + std::to_string(function.values.size()),
                                           static_cast<unsigned>(&block - &function.blocks[0]), false);
    Inst inst;
    inst.op = Op::Const;
    inst.type = type;
    inst.imm = normalize_constant(type, value);
    inst.result = id;
    inst.has_result = true;
    const unsigned index = std::min<unsigned>(before_index, static_cast<unsigned>(block.insts.size()));
    block.insts.insert(block.insts.begin() + index, std::move(inst));
    return id;
}

bool apply_rule(Function &function, unsigned block_index, unsigned inst_index, const Rule &rule,
                const Context &context, RewriteStats &stats)
{
    std::unordered_map<std::string, unsigned> bindings;
    const Inst &root = function.blocks[block_index].insts[inst_index];
    if (!match_pattern(rule.match, root.result, context, bindings))
        return false;
    if (!evaluate_guards(rule, context, bindings))
        return false;

    ReplacementValue replacement;
    if (!build_replacement(rule.replace, context, bindings, replacement))
        return false;

    // Copy the few root fields used after materialization. Inserting a helper
    // constant can grow and reallocate the instruction vector, invalidating the
    // reference above.
    const Type root_type = root.type;
    const unsigned root_result = root.result;
    const unsigned root_line = root.line;

    ++stats.rule_matches;
    if (replacement.kind == ReplacementValue::Kind::Use) {
        if (replacement.value == root_result)
            return false;
        replace_all_uses(function, root_result, replacement.value);
        function.blocks[block_index].insts.erase(function.blocks[block_index].insts.begin() +
                                                 inst_index);
        ++stats.rewrites;
        return true;
    }
    if (replacement.kind == ReplacementValue::Kind::Constant) {
        Inst &inst = function.blocks[block_index].insts[inst_index];
        inst.op = Op::Const;
        inst.args.clear();
        inst.imm = normalize_constant(inst.type, replacement.constant);
        inst.symbol.clear();
        ++stats.rewrites;
        return true;
    }
    // Instruction replacement. Materialize any no_value operands (constants or
    // masks) immediately before the rewritten instruction.
    Block &block = function.blocks[block_index];
    // Resolve every literal before mutating the instruction vector. Calling
    // context.constant() after an insertion could dereference a producer
    // pointer invalidated by vector growth.
    std::vector<std::optional<std::uint64_t>> literals(replacement.args.size());
    if (rule.replace.kind == Pattern::Kind::Neg) {
        literals[0] = normalize_constant(root_type, 0);
    } else {
        for (std::size_t i = 0; i < replacement.args.size(); ++i) {
            if (replacement.args[i] != no_value)
                continue;
            const Pattern &arg_pattern = rule.replace.args[i];
            if (arg_pattern.kind == Pattern::Kind::Integer) {
                literals[i] = normalize_constant(root_type, arg_pattern.integer);
            } else if (arg_pattern.kind == Pattern::Kind::AllOnes) {
                literals[i] = normalize_constant(root_type, ~0ull);
            } else if (arg_pattern.kind == Pattern::Kind::Log2 ||
                       arg_pattern.kind == Pattern::Kind::Mask) {
                const auto value = bindings.find(arg_pattern.binding);
                if (value != bindings.end()) {
                    const auto constant = context.constant(value->second);
                    if (constant) {
                        const std::uint64_t normalized =
                            normalize_constant(root_type, *constant);
                        literals[i] = arg_pattern.kind == Pattern::Kind::Log2
                                          ? static_cast<std::uint64_t>(std::countr_zero(normalized))
                                          : normalize_constant(root_type, *constant - 1);
                    }
                }
            } else if (arg_pattern.kind == Pattern::Kind::Fold) {
                std::vector<std::uint64_t> values;
                bool complete = true;
                for (const auto &fold_arg : arg_pattern.args) {
                    const auto value = bindings.find(fold_arg.binding);
                    const auto constant = value != bindings.end()
                                              ? context.constant(value->second)
                                              : std::nullopt;
                    if (!constant) {
                        complete = false;
                        break;
                    }
                    values.push_back(*constant);
                }
                if (complete) {
                    const auto folded = fold_constants(arg_pattern.fold_op, root_type, values);
                    if (folded)
                        literals[i] = normalize_constant(root_type, *folded);
                }
            }
            if (!literals[i])
                return false;
        }
    }

    unsigned insertion = inst_index;
    for (std::size_t i = 0; i < replacement.args.size(); ++i) {
        if (replacement.args[i] != no_value)
            continue;
        if (!literals[i])
            return false;
        replacement.args[i] = make_constant(function, block, root_type, *literals[i], insertion);
        ++insertion;
    }
    Inst rewritten;
    rewritten.op = replacement.op;
    rewritten.type = root_type;
    rewritten.args = replacement.args;
    rewritten.result = root_result;
    rewritten.has_result = true;
    rewritten.line = root_line;
    block.insts[insertion] = std::move(rewritten);
    ++stats.rewrites;
    return true;
}

bool simplify_block_parameters(Function &function, const FunctionShape &shape, RewriteStats &stats)
{
    bool changed = false;
    for (unsigned b = 1; b < function.blocks.size(); ++b) {
        Block &block = function.blocks[b];
        for (unsigned i = 0; i < block.params.size(); ++i) {
            std::optional<unsigned> common;
            bool consistent = true;
            for (const unsigned predecessor : shape.predecessors[b]) {
                const auto &term = function.blocks[predecessor].terminator;
                std::vector<const std::vector<unsigned> *> edges;
                if (term.kind == Terminator::Kind::Br)
                    edges.push_back(&term.args);
                else if (term.kind == Terminator::Kind::CBr) {
                    if (term.target == block.name)
                        edges.push_back(&term.args);
                    if (term.false_target == block.name)
                        edges.push_back(&term.false_args);
                }
                for (const auto *edge : edges) {
                    if (i >= edge->size()) {
                        consistent = false;
                        break;
                    }
                    if (!common)
                        common = (*edge)[i];
                    else if (*common != (*edge)[i]) {
                        consistent = false;
                        break;
                    }
                }
                if (!consistent)
                    break;
            }
            if (!consistent || !common || *common == block.params[i])
                continue;
            const unsigned definition_block =
                *common < shape.definition_block.size() ? shape.definition_block[*common] : no_value;
            if (definition_block != no_value && !block_dominates(shape, definition_block, b))
                continue;
            replace_all_uses(function, block.params[i], *common);
            ++stats.block_params_folded;
            changed = true;
        }
    }
    return changed;
}

bool simplify_branches(Function &function, const Facts &facts, RewriteStats &stats)
{
    bool changed = false;
    for (auto &block : function.blocks) {
        auto &term = block.terminator;
        if (term.kind != Terminator::Kind::CBr)
            continue;
        const auto condition = facts.constant(term.value);
        if (condition) {
            const bool take_true = normalize_constant(function.values[term.value].type, *condition) != 0;
            term.kind = Terminator::Kind::Br;
            term.target = take_true ? term.target : term.false_target;
            term.args = take_true ? term.args : term.false_args;
            term.false_target.clear();
            term.false_args.clear();
            ++stats.branches_simplified;
            changed = true;
        } else if (term.target == term.false_target && term.args == term.false_args) {
            term.kind = Terminator::Kind::Br;
            term.false_target.clear();
            term.false_args.clear();
            ++stats.branches_simplified;
            changed = true;
        }
    }
    return changed;
}

unsigned count_uses(const Function &function, unsigned value)
{
    unsigned count = 0;
    for (const auto &block : function.blocks) {
        for (const auto &inst : block.insts) {
            for (const unsigned arg : inst.args) {
                if (arg == value)
                    ++count;
            }
        }
        const auto &term = block.terminator;
        if (term.value == value)
            ++count;
        for (const unsigned arg : term.args) {
            if (arg == value)
                ++count;
        }
        for (const unsigned arg : term.false_args) {
            if (arg == value)
                ++count;
        }
    }
    return count;
}

bool dead_code_elimination(Function &function, RewriteStats &stats)
{
    bool changed = false;
    bool progress = true;
    while (progress) {
        progress = false;
        for (auto &block : function.blocks) {
            for (std::size_t i = block.insts.size(); i-- > 0;) {
                const auto &inst = block.insts[i];
                if (!inst.has_result || !op_is_pure(inst.op))
                    continue;
                if (count_uses(function, inst.result) != 0)
                    continue;
                block.insts.erase(block.insts.begin() + static_cast<std::ptrdiff_t>(i));
                ++stats.dce_removed;
                changed = true;
                progress = true;
            }
        }
    }
    return changed;
}

std::uint64_t key_for(const Function &function, unsigned value,
                      std::vector<std::optional<std::uint64_t>> &keys,
                      std::vector<bool> &visiting)
{
    if (value >= keys.size())
        return mix(0, value);
    if (keys[value])
        return *keys[value];
    if (visiting[value])
        return mix(0x9e3779b9ull, value);
    visiting[value] = true;
    const auto &info = function.values[value];
    std::uint64_t key = mix(0xcbf29ce484222325ull, static_cast<std::uint64_t>(info.type.kind));
    key = mix(key, info.type.bits);
    key = mix(key, info.type.is_signed ? 1 : 0);

    // Locate the definition.
    const Inst *definition = nullptr;
    for (const auto &block : function.blocks) {
        for (const auto &inst : block.insts) {
            if (inst.has_result && inst.result == value) {
                definition = &inst;
                break;
            }
        }
        if (definition)
            break;
    }
    if (definition && op_is_pure(definition->op)) {
        key = mix(key, static_cast<std::uint64_t>(definition->op));
        key = mix(key, definition->imm);
        for (const unsigned arg : definition->args)
            key = mix(key, key_for(function, arg, keys, visiting));
    } else if (definition) {
        key = mix(key, static_cast<std::uint64_t>(definition->op));
        key = mix(key, value);
    } else {
        // Function and block parameters have no defining instruction. Their
        // identity is the value ID; omitting it would make every i64 parameter
        // structurally equal and let CSE merge distinct arguments.
        key = mix(key, 0x51ed270b);
        key = mix(key, value);
    }
    visiting[value] = false;
    keys[value] = key;
    return key;
}

std::vector<unsigned> immediate_dominators(const FunctionShape &shape)
{
    const unsigned blocks = static_cast<unsigned>(shape.dominators.size());
    std::vector<unsigned> depth(blocks, 0);
    std::vector<unsigned> idom(blocks, no_value);
    if (blocks == 0)
        return idom;
    depth[0] = 0;
    bool changed = true;
    unsigned rounds = 0;
    while (changed && rounds++ < blocks * 4 + 8) {
        changed = false;
        for (unsigned b = 1; b < blocks; ++b) {
            if (!shape.reachable[b] || b >= shape.dominators.size())
                continue;
            unsigned best = no_value;
            unsigned best_depth = 0;
            for (unsigned d = 0; d < blocks; ++d) {
                if (d == b)
                    continue;
                const auto &bits = shape.dominators[b];
                if ((bits[d / 64] >> (d % 64)) & 1ull) {
                    if (best == no_value || depth[d] > best_depth) {
                        best = d;
                        best_depth = depth[d];
                    }
                }
            }
            if (best != no_value) {
                idom[b] = best;
                if (depth[b] != best_depth + 1) {
                    depth[b] = best_depth + 1;
                    changed = true;
                }
            }
        }
    }
    return idom;
}

bool common_subexpression_elimination(Function &function, const FunctionShape &shape,
                                     RewriteStats &stats)
{
    const unsigned blocks = static_cast<unsigned>(function.blocks.size());
    const auto idom = immediate_dominators(shape);
    std::vector<std::vector<unsigned>> children(blocks);
    for (unsigned b = 1; b < blocks; ++b) {
        if (idom[b] != no_value)
            children[idom[b]].push_back(b);
    }

    std::vector<std::optional<std::uint64_t>> keys(function.values.size());
    std::vector<bool> visiting(function.values.size(), false);
    for (unsigned i = 0; i < function.values.size(); ++i)
        key_for(function, i, keys, visiting);

    bool changed = false;
    std::vector<unsigned> stack{0};
    std::vector<std::unordered_map<std::uint64_t, unsigned>> available(blocks);
    while (!stack.empty()) {
        const unsigned block_index = stack.back();
        stack.pop_back();
        auto &table = available[block_index];
        if (idom[block_index] != no_value)
            table = available[idom[block_index]];
        Block &block = function.blocks[block_index];
        for (std::size_t i = 0; i < block.insts.size(); ++i) {
            const auto &inst = block.insts[i];
            if (!inst.has_result || !op_is_pure(inst.op))
                continue;
            const auto key = keys[inst.result];
            if (!key)
                continue;
            const auto existing = table.find(*key);
            if (existing != table.end() && existing->second != inst.result) {
                replace_all_uses(function, inst.result, existing->second);
                block.insts.erase(block.insts.begin() + static_cast<std::ptrdiff_t>(i));
                --i;
                ++stats.cse_eliminated;
                changed = true;
                continue;
            }
            table[*key] = inst.result;
        }
        for (const unsigned child : children[block_index])
            stack.push_back(child);
    }
    return changed;
}

} // namespace

std::uint64_t structural_key(const Function &function, unsigned value)
{
    std::vector<std::optional<std::uint64_t>> keys(function.values.size());
    std::vector<bool> visiting(function.values.size(), false);
    return key_for(function, value, keys, visiting);
}

bool rewrite_function(Function &function, const std::vector<const RewritePass *> &passes,
                      const AnalysisOptions &analysis_options, RewriteOptions options,
                      RewriteStats &stats, cephyr::Diagnostics &diagnostics, const std::string &file,
                      const Module *module)
{
    // Memo of "this exact instruction shape did not match this rule". Keys
    // include pass id, opcode, operand identities and operand constants. A
    // change in constant facts therefore produces a new key and cannot hide a
    // newly enabled rule.
    std::unordered_map<std::uint64_t, bool> memo;

    for (unsigned iteration = 0; iteration < options.max_iterations; ++iteration) {
        ++stats.iterations;
        cephyr::Diagnostics scratch;
        const FunctionShape shape = verify_function(function, scratch, file, module);
        if (scratch.failed()) {
            for (const auto &record : scratch.records())
                diagnostics.error(record.code, "rewrite stopped: " + record.message, record.where);
            return false;
        }
        const Facts facts = analyze_function(function, shape, analysis_options);

        bool any_changed = false;
        bool restart = false;
        for (const auto *pass : passes) {
            if (!pass || restart)
                continue;
            for (unsigned b = 0; b < function.blocks.size() && !restart; ++b) {
                for (unsigned i = 0; i < function.blocks[b].insts.size() && !restart; ++i) {
                    const Inst &root = function.blocks[b].insts[i];
                    if (!root.has_result || root.op == Op::Invalid)
                        continue;
                    const Context context{function, facts, build_definitions(function), &root};
                    std::uint64_t shape_key = mix_text(0xcbf29ce484222325ull, pass->id);
                    shape_key = mix(shape_key, static_cast<std::uint64_t>(root.op));
                    shape_key = mix(shape_key, static_cast<std::uint64_t>(root.type.kind));
                    shape_key = mix(shape_key, root.type.bits);
                    shape_key = mix(shape_key, root.imm);
                    for (const unsigned arg : root.args) {
                        shape_key = mix(shape_key, arg);
                        if (const auto constant = facts.constant(arg))
                            shape_key = mix(shape_key, *constant);
                        else
                            shape_key = mix(shape_key, 0xdeadbeefdeadbeefull);
                    }
                    for (const auto &rule : pass->rules) {
                        const std::uint64_t rule_key = mix_text(shape_key, rule.name);
                        const auto entry = memo.find(rule_key);
                        if (entry != memo.end() && !entry->second) {
                            ++stats.memo_hits;
                            continue;
                        }
                        ++stats.memo_misses;
                        if (apply_rule(function, b, i, rule, context, stats)) {
                            memo[rule_key] = true;
                            any_changed = true;
                            restart = true;
                            break;
                        }
                        memo[rule_key] = false;
                    }
                }
            }
        }

        if (restart)
            continue;
        if (options.enable_block_params && simplify_block_parameters(function, shape, stats))
            any_changed = true;
        if (options.enable_branches && simplify_branches(function, facts, stats))
            any_changed = true;
        if (options.enable_dce && dead_code_elimination(function, stats))
            any_changed = true;
        if (options.enable_cse && common_subexpression_elimination(function, shape, stats))
            any_changed = true;
        if (!any_changed)
            break;
    }
    return true;
}

} // namespace cephyr::hir
