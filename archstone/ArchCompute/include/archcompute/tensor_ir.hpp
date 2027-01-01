#pragma once

// Experimental, in-memory tensor semantics; see docs/TENSOR_IR.md.
#include "compute.hpp"
#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>

namespace archcompute::tensor_ir {

inline constexpr std::size_t max_elements = 1u << 24;
inline constexpr std::size_t max_rank = 8;
inline constexpr std::size_t max_matmul_terms = 1u << 26;

struct Shape {
    std::vector<std::size_t> extents; // empty is a scalar

    std::size_t elements() const {
        if (extents.size() > max_rank) throw std::invalid_argument("tensor rank limit");
        std::size_t n = 1;
        for (auto extent : extents) {
            if (!extent || extent > max_elements / n)
                throw std::invalid_argument("invalid tensor extent");
            n *= extent;
        }
        return n;
    }
    bool operator==(const Shape&) const = default;
};

// Input storage may contain padding, permutation or repeated addresses.
// Strides and offset are measured in 32-bit words, not bytes.
struct View {
    Shape shape;
    std::vector<std::size_t> strides;
    std::size_t offset{};
    Words storage;

    void validate() const {
        shape.elements();
        if (strides.size() != shape.extents.size())
            throw std::invalid_argument("tensor stride rank mismatch");
        if (offset >= storage.size()) throw std::invalid_argument("tensor offset out of bounds");
        std::size_t last = offset;
        for (std::size_t i = 0; i < strides.size(); ++i) {
            const auto steps = shape.extents[i] - 1;
            if (steps && strides[i] > (std::numeric_limits<std::size_t>::max() - last) / steps)
                throw std::invalid_argument("tensor address overflow");
            last += steps * strides[i];
        }
        if (last >= storage.size()) throw std::invalid_argument("tensor view out of bounds");
    }
    Words materialize() const {
        validate();
        const auto count = shape.elements();
        Words out(count);
        for (std::size_t linear = 0; linear < count; ++linear) {
            auto rem = linear;
            auto address = offset;
            for (std::size_t d = shape.extents.size(); d-- > 0;) {
                address += (rem % shape.extents[d]) * strides[d];
                rem /= shape.extents[d];
            }
            out[linear] = storage[address];
        }
        return out;
    }
};

enum class Product { elementwise, matrix };
enum class AxisMode { reduce, inclusive_scan };

struct Node {
    std::string name;
    Type type{AC_U32};
    Shape shape;
    Op op{AC_INPUT};
    std::size_t left{}, right{};
    std::optional<std::size_t> axis{}; // single-axis AC_SUM, AC_MIN or AC_MAX
    Product product{Product::elementwise}; // AC_MUL only for matrix products
    AxisMode axis_mode{AxisMode::reduce};
};
struct Program {
    std::vector<Node> nodes;
    std::vector<std::size_t> outputs;
};
struct Tensor {
    Type type;
    Shape shape;
    Words words; // dense row-major logical order
};
using Bindings = std::map<std::string, View>;
using Outputs = std::map<std::string, Tensor>;
struct Limits {
    std::size_t max_live_bytes = 256u << 20;
    std::size_t max_work = 1u << 28; // logical elements or matrix product terms
};

namespace detail {
inline Words axis_operation(const Shape& shape, const Words& input, const Node& node, std::size_t count) {
    const auto& extents = shape.extents;
    const auto axis = *node.axis;
    const bool scan = node.axis_mode == AxisMode::inclusive_scan;
    std::size_t inner = 1;
    for (std::size_t d = axis + 1; d < extents.size(); ++d) inner *= extents[d];
    const auto width = extents[axis];
    Words result(count);
    for (std::size_t i = 0; i < input.size() / width; ++i) {
        const auto first = (i / inner) * width * inner + i % inner;
        Word value = input[first];
        if (scan) result[first] = value;
        for (std::size_t j = 1; j < width; ++j) {
            const auto index = first + j * inner;
            const auto term = input[index];
            switch (node.op) {
            case AC_SUM: value = static_cast<Word>(std::uint64_t{value} + term); break;
            case AC_MIN: value = std::min(value, term); break;
            case AC_MAX: value = std::max(value, term); break;
            default: throw std::invalid_argument("unsupported tensor reduction");
            }
            if (scan) result[index] = value;
        }
        if (!scan) result[i] = value;
    }
    return result;
}

inline Words matmul(const Shape& left_shape, const Words& left, const Shape& right_shape,
                    const Words& right, std::size_t count) {
    const auto& a = left_shape.extents;
    const auto& b = right_shape.extents;
    const auto rows = a[0], shared = a[1], cols = b[1];
    Words result(count);
    for (std::size_t row = 0; row < rows; ++row) {
        for (std::size_t col = 0; col < cols; ++col) {
            Word sum = 0;
            for (std::size_t k = 0; k < shared; ++k) {
                const auto term = static_cast<Word>(std::uint64_t{left[row * shared + k]} * right[k * cols + col]);
                sum = static_cast<Word>(std::uint64_t{sum} + term);
            }
            result[row * cols + col] = sum;
        }
    }
    return result;
}
struct Layout {
    std::vector<std::size_t> counts;
    std::vector<std::size_t> last_use;
};

inline Layout validate(const Program& program, const Bindings& bindings, const Limits& limits) {
    if (program.nodes.empty() || program.nodes.size() > 4096 ||
        program.outputs.empty() || program.outputs.size() > 4096)
        throw std::invalid_argument("tensor program size");
    std::map<std::string, bool> names;
    Layout layout;
    layout.counts.reserve(program.nodes.size());
    layout.last_use.resize(program.nodes.size());
    for (std::size_t i = 0; i < layout.last_use.size(); ++i) layout.last_use[i] = i;
    for (auto output : program.outputs) {
        if (output >= layout.last_use.size() || layout.last_use[output] == layout.last_use.size())
            throw std::invalid_argument("invalid tensor output");
        layout.last_use[output] = layout.last_use.size();
    }

    std::size_t inputs = 0, budget = limits.max_work;
    for (std::size_t i = 0; i < program.nodes.size(); ++i) {
        const auto& node = program.nodes[i];
        if (node.name.empty() || node.name.size() > 127 ||
            !names.emplace(node.name, true).second || node.type != AC_U32)
            throw std::invalid_argument("invalid tensor node");
        if (node.axis && node.op != AC_SUM && node.op != AC_MIN && node.op != AC_MAX)
            throw std::invalid_argument("unsupported tensor reduction");
        if (node.product != Product::elementwise &&
            (node.product != Product::matrix || node.op != AC_MUL))
            throw std::invalid_argument("invalid tensor product mode");
        if (node.axis_mode != AxisMode::reduce &&
            (node.axis_mode != AxisMode::inclusive_scan || !node.axis))
            throw std::invalid_argument("invalid tensor axis mode");
        const auto count = node.shape.elements();
        auto work = count;
        const auto use = [&](std::size_t index) -> const Shape& {
            if (index >= i) throw std::invalid_argument("invalid tensor dependency");
            layout.last_use[index] = std::max(layout.last_use[index], i);
            return program.nodes[index].shape;
        };
        if (node.op == AC_INPUT) {
            ++inputs;
            auto it = bindings.find(node.name);
            if (it == bindings.end() || !(it->second.shape == node.shape))
                throw std::invalid_argument("tensor input shape or binding");
            it->second.validate();
        } else {
            if (!valid_operation(node.type, node.op)) throw std::invalid_argument("unsupported tensor operation");
            const auto& left = use(node.left);
            if (node.axis) {
                if (*node.axis >= left.extents.size()) throw std::invalid_argument("tensor axis out of bounds");
                auto expected = left;
                if (node.axis_mode == AxisMode::reduce)
                    expected.extents.erase(expected.extents.begin() + *node.axis);
                if (!(node.shape == expected)) throw std::invalid_argument("tensor axis output shape mismatch");
                work = layout.counts[node.left];
            } else if (node.op == AC_SUM) {
                if (!node.shape.extents.empty()) throw std::invalid_argument("sum must produce scalar");
                work = layout.counts[node.left];
            } else {
                const auto& right = use(node.right);
                if (node.product == Product::matrix) {
                    const auto& a = left.extents;
                    const auto& b = right.extents;
                    if (a.size() != 2 || b.size() != 2 || a[1] != b[0] ||
                        !(node.shape == Shape{{a[0], b[1]}}))
                        throw std::invalid_argument("tensor matrix product shape mismatch");
                    if (a[1] > max_matmul_terms / count)
                        throw std::invalid_argument("tensor matrix product work limit");
                    work = a[1] * count;
                } else if (!(left == right) || !(node.shape == left)) {
                    throw std::invalid_argument("tensor shape mismatch");
                }
            }
        }
        if (work > budget) throw std::invalid_argument("tensor graph work limit");
        budget -= work;
        layout.counts.push_back(count);
    }
    if (inputs != bindings.size()) throw std::invalid_argument("unexpected tensor input");
    return layout;
}

template<class Release>
void retire(const Program& program, const Layout& layout, std::size_t i, Release release) {
    const auto& node = program.nodes[i];
    if (layout.last_use[i] == i) release(i);
    if (node.op == AC_INPUT) return;
    if (layout.last_use[node.left] == i) release(node.left);
    if (!node.axis && node.op != AC_SUM && node.right != node.left && layout.last_use[node.right] == i)
        release(node.right);
}
} // namespace detail

inline Outputs interpret(const Program& program, const Bindings& bindings, const Limits& limits) {
    const auto layout = detail::validate(program, bindings, limits);
    std::size_t live = 0, budget = limits.max_live_bytes / sizeof(Word);
    for (std::size_t i = 0; i < program.nodes.size(); ++i) {
        if (layout.counts[i] > budget - live) throw std::invalid_argument("tensor graph memory limit");
        live += layout.counts[i];
        detail::retire(program, layout, i, [&](auto index) { live -= layout.counts[index]; });
    }
    std::vector<Words> values(program.nodes.size());
    for (std::size_t i = 0; i < program.nodes.size(); ++i) {
        const auto& node = program.nodes[i];
        const auto count = layout.counts[i];
        Words result;
        if (node.op == AC_INPUT) {
            result = bindings.at(node.name).materialize();
        } else if (node.axis) {
            result = detail::axis_operation(program.nodes[node.left].shape, values[node.left], node, count);
        } else if (node.op == AC_SUM) {
            Word sum = 0;
            for (auto x : values[node.left]) sum = static_cast<Word>(std::uint64_t{sum} + x);
            result = {sum};
        } else if (node.product == Product::matrix) {
            result = detail::matmul(program.nodes[node.left].shape, values[node.left],
                                    program.nodes[node.right].shape, values[node.right], count);
        } else {
            result.resize(count);
            for (std::size_t lane = 0; lane < count; ++lane) {
                const auto x = values[node.left][lane], y = values[node.right][lane];
                switch (node.op) {
                case AC_ADD: result[lane] = static_cast<Word>(std::uint64_t{x} + y); break;
                case AC_SUB: result[lane] = static_cast<Word>(std::uint64_t{x} - y); break;
                case AC_MUL: result[lane] = static_cast<Word>(std::uint64_t{x} * y); break;
                case AC_AND: result[lane] = x & y; break;
                case AC_OR: result[lane] = x | y; break;
                case AC_XOR: result[lane] = x ^ y; break;
                case AC_MIN: result[lane] = std::min(x, y); break;
                case AC_MAX: result[lane] = std::max(x, y); break;
                default: throw std::invalid_argument("unsupported tensor operation");
                }
            }
        }
        values[i] = std::move(result);
        detail::retire(program, layout, i, [&](auto index) { Words{}.swap(values[index]); });
    }
    Outputs outputs;
    for (auto index : program.outputs) {
        const auto& node = program.nodes[index];
        outputs.emplace(node.name, Tensor{node.type, node.shape, std::move(values[index])});
    }
    return outputs;
}

inline Outputs interpret(const Program& program, const Bindings& bindings) {
    return interpret(program, bindings, Limits{});
}

// Lower the flattenable subset as a single vector DAG, preserving operation
// placement, tiling and normal Engine verification. No implicit fallback.
inline Outputs execute_vector(Engine& engine, const Program& program, const Bindings& bindings,
                              Options options = {}, const Limits& limits = {}) {
    const auto layout = detail::validate(program, bindings, limits);
    archcompute::Program flat;
    flat.outputs = program.outputs;
    flat.nodes.reserve(program.nodes.size());
    auto packing_budget = limits.max_live_bytes / sizeof(Word);
    for (std::size_t i = 0; i < program.nodes.size(); ++i) {
        const auto& node = program.nodes[i];
        if (node.axis || node.product == Product::matrix)
            throw std::invalid_argument("tensor operation cannot lower to the vector engine");
        if (node.op == AC_INPUT) {
            if (layout.counts[i] > packing_budget) throw std::invalid_argument("tensor input packing exceeds memory limit");
            packing_budget -= layout.counts[i];
        }
        flat.nodes.push_back({node.name, node.type, node.op, layout.counts[i], node.left, node.right});
    }
    options.max_live_bytes = std::min(options.max_live_bytes, packing_budget * sizeof(Word));
    auto plan = engine.plan_memory_v2(flat, options);
    archcompute::Bindings packed;
    for (const auto& [name, view] : bindings) packed.emplace(name, view.materialize());
    auto result = engine.run_memory_v2(flat, plan, packed, options);
    Outputs outputs;
    for (auto index : program.outputs) {
        const auto& node = program.nodes[index];
        auto& value = result.outputs.at(node.name);
        outputs.emplace(node.name, Tensor{value.type, node.shape, std::move(value.words)});
    }
    return outputs;
}
} // namespace archcompute::tensor_ir
