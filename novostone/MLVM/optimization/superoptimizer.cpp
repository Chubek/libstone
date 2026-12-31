#include "superoptimizer.h"

#include "../ir/compiler_detail.hpp"

#include <algorithm>
#include <array>
#include <cstdint>

namespace {

using namespace mlvm::ilkern::detail;
using Bits = std::uint64_t;

constexpr unsigned max_nodes = 63;
constexpr unsigned max_assignment_bits = 12; // Exhaustive checks cover at most 4096 bindings.

enum class Op { Constant, Variable, And, Or, Xor, Shl, Shr, Add, Sub, Mul };
struct Operation {
    Op op;
    std::string_view name;
    unsigned cost;
};
constexpr std::array operations{
    Operation{Op::And, "and", 1}, Operation{Op::Or, "or", 1},
    Operation{Op::Xor, "xor", 1}, Operation{Op::Shl, "shl", 1},
    Operation{Op::Shr, "shr", 1}, Operation{Op::Add, "add", 2},
    Operation{Op::Sub, "sub", 2}, Operation{Op::Mul, "mul", 4},
};

struct Node {
    Op op;
    Bits atom = 0;
    unsigned left = 0;
    unsigned right = 0;
    unsigned cost = 0;
};
using Program = std::vector<Node>;
using Assignment = std::vector<Bits>;
enum class Failure { Unsupported, Budget };

struct Domain {
    unsigned width;
    Bits mask;
    std::vector<std::string_view> variables;

    Bits apply(Op op, Bits a, Bits b) const
    {
        switch (op) {
        case Op::Add: return (a + b) & mask;
        case Op::Sub: return (a - b) & mask;
        case Op::Mul: return (a * b) & mask;
        case Op::And: return a & b;
        case Op::Or: return a | b;
        case Op::Xor: return a ^ b;
        case Op::Shl: return b < width ? (a << b) & mask : 0;
        case Op::Shr: return b < width ? a >> b : 0;
        default: throw Failure::Unsupported;
        }
    }

    unsigned assignments() const
    {
        if (variables.size() > max_assignment_bits / width)
            throw Failure::Budget;
        return 1u << (variables.size() * width);
    }

    void bind(Bits index, Assignment &values) const
    {
        for (auto &value : values) {
            value = index & mask;
            index >>= width;
        }
    }
};

unsigned parse(const mlvm_k_value *value, Domain &domain, Program &program, unsigned &remaining)
{
    if (!remaining)
        throw Failure::Budget;
    --remaining;
    if (!value)
        throw Failure::Unsupported;

    if (value->kind == MLVM_K_INTEGER) {
        program.push_back({Op::Constant, static_cast<Bits>(value->as.integer) & domain.mask});
    } else if (value->kind == MLVM_K_STRING && !text(value).empty()) {
        const auto name = text(value);
        auto found = std::ranges::find(domain.variables, name);
        const auto index = static_cast<Bits>(found - domain.variables.begin());
        if (found == domain.variables.end())
            domain.variables.push_back(name);
        program.push_back({Op::Variable, index});
    } else if (value->kind == MLVM_K_OBJECT && value->as.object.len == 2) {
        const auto operation = std::ranges::find(operations, text(get(value, "op")), &Operation::name);
        const auto args = get(value, "operands");
        if (operation == operations.end() || !args || args->kind != MLVM_K_ARRAY || args->as.array.len != 2)
            throw Failure::Unsupported;
        const auto left = parse(args->as.array.items[0], domain, program, remaining);
        const auto right = parse(args->as.array.items[1], domain, program, remaining);
        program.push_back({operation->op, 0, left, right,
                           operation->cost + program[left].cost + program[right].cost});
    } else {
        throw Failure::Unsupported;
    }
    return static_cast<unsigned>(program.size() - 1);
}

Program parse(const mlvm_k_value *value, Domain &domain)
{
    Program program;
    unsigned remaining = max_nodes;
    parse(value, domain, program, remaining);
    return program;
}

Bits evaluate(const Program &program, const Domain &domain, const Assignment &bindings,
              std::array<Bits, max_nodes> &values)
{
    for (size_t i = 0; i < program.size(); ++i) {
        const auto &node = program[i];
        switch (node.op) {
        case Op::Constant: values[i] = node.atom; break;
        case Op::Variable: values[i] = bindings[node.atom]; break;
        default: values[i] = domain.apply(node.op, values[node.left], values[node.right]); break;
        }
    }
    return values[program.size() - 1];
}

Value report(std::string_view status)
{
    auto result = object();
    put(result.get(), "status", string(status));
    return result;
}

Value prove(unsigned width, const mlvm_k_value *lhs, const mlvm_k_value *rhs)
{
    Domain domain{width, (Bits{1} << width) - 1, {}};
    const auto left = parse(lhs, domain);
    const auto right = parse(rhs, domain);
    const auto count = domain.assignments();
    Assignment bindings(domain.variables.size());
    std::array<Bits, max_nodes> values;
    for (unsigned index = 0; index < count; ++index) {
        domain.bind(index, bindings);
        const auto a = evaluate(left, domain, bindings, values);
        const auto b = evaluate(right, domain, bindings, values);
        if (a == b)
            continue;
        auto result = report("disproved"), witness = object();
        for (size_t i = 0; i < bindings.size(); ++i)
            put(witness.get(), domain.variables[i], integer(bindings[i]));
        put(result.get(), "counterexample", std::move(witness));
        put(result.get(), "left_value", integer(a));
        put(result.get(), "right_value", integer(b));
        put(result.get(), "assignments_checked", integer(index + 1));
        return result;
    }
    auto result = report("proved");
    put(result.get(), "assignments_checked", integer(count));
    return result;
}

Value emit(const Node &node, const Program &program, const Domain &domain)
{
    if (node.op == Op::Constant)
        return integer(node.atom);
    if (node.op == Op::Variable)
        return string(domain.variables[node.atom]);
    auto value = object(), operands = array();
    const auto operation = std::ranges::find(operations, node.op, &Operation::op);
    put(value.get(), "op", string(operation->name));
    push(operands.get(), emit(program[node.left], program, domain));
    push(operands.get(), emit(program[node.right], program, domain));
    put(value.get(), "operands", std::move(operands));
    return value;
}

Value rewrite(unsigned width, const mlvm_k_value *expression)
{
    Domain domain{width, (Bits{1} << width) - 1, {}};
    auto program = parse(expression, domain);
    const auto root = static_cast<unsigned>(program.size() - 1);
    const auto count = domain.assignments();
    Assignment bindings(domain.variables.size());
    std::array<Bits, max_nodes> values;
    std::vector<std::vector<Bits>> columns(program.size(), std::vector<Bits>(count));
    for (unsigned index = 0; index < count; ++index) {
        domain.bind(index, bindings);
        evaluate(program, domain, bindings, values);
        for (size_t node = 0; node < program.size(); ++node)
            columns[node][index] = values[node];
    }

    const auto &expected = columns[root];
    Node best = program[root];
    unsigned checked = 0;
    if (best.cost != 0) {
        ++checked;
        if (std::ranges::all_of(expected, [&](Bits value) { return value == expected.front(); }))
            best = {Op::Constant, expected.front()};
    }
    std::vector<unsigned> atoms;
    for (unsigned i = 0; i < root; ++i) {
        if (program[i].cost < best.cost) {
            ++checked;
            if (columns[i] == expected)
                best = program[i];
        }
        if (program[i].cost == 0 &&
            std::ranges::none_of(atoms, [&](unsigned atom) {
                return program[atom].op == program[i].op && program[atom].atom == program[i].atom;
            }))
            atoms.push_back(i);
    }
    // Include shift immediates, even when they were not present in the input.
    // For example, an input multiplier of 8 can be replaced by a shift of 3.
    if (best.cost > operations.front().cost) {
        for (unsigned value = 0; value < width; ++value) {
            if (std::ranges::any_of(atoms, [&](unsigned atom) {
                return program[atom].op == Op::Constant && program[atom].atom == value;
            }))
                continue;
            atoms.push_back(static_cast<unsigned>(program.size()));
            program.push_back({Op::Constant, value});
        }
        for (const auto &operation : operations) {
            for (const auto a : atoms) {
                for (const auto b : atoms) {
                    if (operation.cost >= best.cost)
                        break;
                    ++checked;
                    unsigned index = 0;
                    for (; index < count; ++index) {
                        const auto left = a <= root ? columns[a][index] : program[a].atom;
                        const auto right = b <= root ? columns[b][index] : program[b].atom;
                        if (domain.apply(operation.op, left, right) != expected[index])
                            break;
                    }
                    if (index == count)
                        best = {operation.op, 0, a, b, operation.cost};
                }
            }
        }
    }

    const bool changed = best.cost < program[root].cost;
    auto result = report(changed ? "rewritten" : "unchanged");
    put(result.get(), "expression", changed ? emit(best, program, domain) : clone(expression));
    put(result.get(), "original_cost", integer(program[root].cost));
    put(result.get(), "cost", integer(best.cost));
    put(result.get(), "assignments_checked", integer(count));
    put(result.get(), "candidates_checked", integer(checked));
    return result;
}

template<class Action>
mlvm_k_value *run(unsigned width, Action action)
{
    try {
        try {
            if (width == 0 || width > 32)
                throw Failure::Unsupported;
            return action().release();
        } catch (Failure failure) {
            return report(failure == Failure::Budget ? "budget_exceeded" : "unsupported").release();
        }
    } catch (const std::bad_alloc &) {
        return nullptr;
    }
}

} // namespace

extern "C" mlvm_k_value *mlvm_superopt_prove(unsigned width, const mlvm_k_value *lhs,
                                            const mlvm_k_value *rhs)
{
    return run(width, [&] { return prove(width, lhs, rhs); });
}

extern "C" mlvm_k_value *mlvm_superopt_rewrite(unsigned width, const mlvm_k_value *expression)
{
    return run(width, [&] { return rewrite(width, expression); });
}
