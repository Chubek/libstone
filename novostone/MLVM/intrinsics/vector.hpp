#pragma once

#include "../ir/compiler_detail.hpp"
#include "../ir/scalar.hpp"

#include <algorithm>
#include <cstdint>
#include <cmath>
#include <set>
#include <type_traits>

namespace mlvm::ilkern::detail::intrinsic_kernels {

namespace scalar = mlvm::ir::scalar;
using Text = std::string_view;
using Node = const mlvm_k_value *;

inline bool kind(Node value, mlvm_k_kind expected)
{
    return value && value->kind == expected;
}

inline std::vector<Node> sequence(Node value, Text name, bool required = true)
{
    if ((!value && required) || (value && !kind(value, MLVM_K_ARRAY)))
        throw std::invalid_argument(std::string(name) + " must be an array");
    return items(value);
}

inline size_t lane_count(Node value, Text name, size_t max = 4096)
{
    if (!kind(value, MLVM_K_INTEGER) || value->as.integer <= 0 ||
        static_cast<unsigned long long>(value->as.integer) > max)
        throw std::invalid_argument(std::string(name) + " is outside the supported lane range");
    return static_cast<size_t>(value->as.integer);
}

inline Value list(const std::vector<Node> &values)
{
    auto result = array();
    for (auto item : values)
        push(result.get(), clone(item));
    return result;
}

inline Text element_type(Node source)
{
    const auto type = text(get(source, "element_type"));
    if (scalar::type(type) == scalar::Type::none)
        throw std::invalid_argument("element_type is required");
    return type;
}

inline size_t element_width(Text name)
{
    return name == "bool" ? 1 : 64;
}

inline void check_lane(Text type, Node lane)
{
    const auto literal = scalar::detail::literal(scalar::type(type), lane);
    if (const auto *number = std::get_if<double>(&literal); number && !std::isfinite(*number))
        throw std::invalid_argument("vector floating lanes must be finite");
}

inline Value zero_lane(Text type)
{
    if (type == "bool")
        return boolean(false);
    if (type == "f64")
        return owned(mlvm_k_number(0.0));
    return integer(0);
}

inline Value shape(Text type, size_t lanes)
{
    auto value = object();
    put(value.get(), "element_type", string(type));
    put(value.get(), "lane_count", integer(lanes));
    put(value.get(), "bit_width", integer(lanes * element_width(type)));
    return value;
}

inline Value packing(Text op, Node source)
{
    const auto type = element_type(source);
    std::vector<Node> lanes;
    if (op == "reshape_vectors") {
        for (auto vector : sequence(get(source, "vectors"), "vectors"))
            for (auto lane : sequence(vector, "vector lanes"))
                lanes.push_back(lane);
    } else {
        lanes = sequence(get(source, "lanes"), "lanes");
    }
    if (lanes.empty() || lanes.size() > 4096)
        throw std::invalid_argument("expected 1–4096 vector lanes");
    for (auto lane : lanes)
        check_lane(type, lane);
    auto width = lanes.size();
    auto value = object();
    if (op == "legalize_widths") {
        const auto legal = sequence(get(source, "legal_widths"), "legal_widths");
        const auto bits = element_width(type);
        size_t closest_above = 0, largest = 0;
        for (auto item : legal) {
            const auto candidate = lane_count(item, "legal width", 4096 * bits);
            if (candidate % bits)
                throw std::invalid_argument("legal vector widths must be a multiple of the element width");
            const auto count = candidate / bits;
            largest = std::max(largest, count);
            if (count >= lanes.size() && (!closest_above || count < closest_above))
                closest_above = count;
        }
        width = closest_above ? closest_above : largest;
        if (!width)
            throw std::invalid_argument("legal_widths cannot be empty");
    } else if (auto requested = get(source, "lane_count")) {
        width = lane_count(requested, "lane_count");
    }
    if (op != "legalize_widths" && lanes.size() % width)
        throw std::invalid_argument("reshape must preserve every lane without padding");
    if (op == "pack_lanes" && width != lanes.size())
        throw std::invalid_argument("pack_lanes requires a single full vector");

    auto vectors = array();
    auto masks = array();
    for (size_t offset = 0; offset < lanes.size(); offset += width) {
        const auto valid = std::min(width, lanes.size() - offset);
        auto vector = array();
        auto mask = array();
        for (size_t lane = 0; lane < width; ++lane) {
            push(vector.get(), lane < valid ? clone(lanes[offset + lane]) : zero_lane(type));
            push(mask.get(), boolean(lane < valid));
        }
        push(vectors.get(), std::move(vector));
        push(masks.get(), std::move(mask));
    }
    put(value.get(), "type", shape(type, width));
    put(value.get(), "vectors", std::move(vectors));
    put(value.get(), "lane_masks", std::move(masks));
    return value;
}

inline Value masks(Text op, Node source)
{
    const auto start = sequence(get(source, "predicate"), "predicate");
    if (start.empty() || start.size() > 4096)
        throw std::invalid_argument("predicate must contain 1–4096 lanes");
    const auto invert = get(source, "invert");
    if (invert && !kind(invert, MLVM_K_BOOL))
        throw std::invalid_argument("invert must be a boolean");
    auto predicate = array();
    auto bits = array();
    auto value = object();
    for (auto lane : start) {
        bool active;
        if (kind(lane, MLVM_K_BOOL)) {
            active = lane->as.boolean;
        } else if (kind(lane, MLVM_K_INTEGER) &&
                   (lane->as.integer == 0 || lane->as.integer == 1 || lane->as.integer == -1)) {
            active = lane->as.integer != 0;
        } else {
            throw std::invalid_argument("predicates must be booleans or 0, 1, -1");
        }
        active ^= invert && invert->as.boolean;
        push(predicate.get(), boolean(active));
        push(bits.get(), integer(active ? -1 : 0));
    }
    if (op == "guard_vector_ops") {
        // Selection operates on already-computed pure lane values.
        const auto type = element_type(source);
        const auto on = sequence(get(source, "active_lanes"), "active_lanes");
        const auto off = sequence(get(source, "inactive_lanes"), "inactive_lanes");
        if (on.size() != start.size() || off.size() != start.size())
            throw std::invalid_argument("guard inputs must match the predicate width");
        auto result = array();
        for (size_t i = 0; i < on.size(); ++i) {
            check_lane(type, on[i]);
            check_lane(type, off[i]);
            push(result.get(), clone(predicate->as.array.items[i]->as.boolean ? on[i] : off[i]));
        }
        put(value.get(), "lanes", std::move(result));
        put(value.get(), "type", shape(type, start.size()));
    }
    if (op == "materialize_masks")
        put(value.get(), "mask", std::move(bits));
    put(value.get(), "predicate", std::move(predicate));
    return value;
}

inline std::vector<size_t> indices(Node input, size_t width, bool swizzle)
{
    std::vector<size_t> result;
    if (swizzle && kind(input, MLVM_K_STRING)) {
        const auto mask = text(input);
        const auto alphabet = !mask.empty() && Text("xyzw").find(mask.front()) != Text::npos
            ? Text("xyzw") : Text("rgba");
        for (auto ch : text(input)) {
            const auto index = alphabet.find(ch);
            if (index >= width)
                throw std::invalid_argument("invalid swizzle lane");
            result.push_back(index);
        }
    } else {
        for (auto item : sequence(input, "shuffle indices")) {
            if (!kind(item, MLVM_K_INTEGER) || item->as.integer < 0 ||
                static_cast<unsigned long long>(item->as.integer) >= width)
                throw std::invalid_argument("shuffle lane index is out of range");
            result.push_back(static_cast<size_t>(item->as.integer));
        }
    }
    if (result.empty() || result.size() > 4096)
        throw std::invalid_argument("shuffle must produce 1–4096 lanes");
    return result;
}

inline Value shuffle(Text op, Node source)
{
    const auto width = lane_count(get(source, "input_width"), "input_width");
    const auto input = get(source, op == "normalize_swizzles" ? "swizzle" : "indices");
    auto plan = indices(input, width, op == "normalize_swizzles");
    if (op == "fold_lane_permutations") {
        const auto next = indices(get(source, "outer_indices"), plan.size(), false);
        std::vector<size_t> folded;
        for (auto index : next)
            folded.push_back(plan[index]);
        plan = std::move(folded);
    }
    auto value = object();
    auto output = array();
    bool identity = plan.size() == width;
    for (size_t i = 0; i < plan.size(); ++i) {
        identity &= plan[i] == i;
        push(output.get(), integer(plan[i]));
    }
    if (const auto lanes = get(source, "lanes")) {
        const auto values = sequence(lanes, "lanes");
        if (values.size() != width)
            throw std::invalid_argument("shuffle lane data doesn't match input_width");
        auto shuffled = array();
        for (const auto index : plan)
            push(shuffled.get(), clone(values[index]));
        put(value.get(), "lanes", std::move(shuffled));
    }
    put(value.get(), "indices", std::move(output));
    put(value.get(), "identity", boolean(identity));
    return value;
}

inline Value reduction(Text op, Node source)
{
    const auto type = element_type(source);
    auto opcode = text(get(source, "operator"));
    if (opcode.starts_with("reduce."))
        opcode.remove_prefix(sizeof("reduce.") - 1);
    if ((type == "i64" && opcode != "add" && opcode != "mul") ||
        (type == "bool" && opcode != "and" && opcode != "or") ||
        (type == "f64" && opcode != "fadd" && opcode != "fmul"))
        throw std::invalid_argument("unsupported horizontal reduction operator and element type");
    const auto lanes = sequence(get(source, "lanes"), "lanes");
    if (lanes.empty() || lanes.size() > 4096)
        throw std::invalid_argument("expected 1–4096 reduction lanes");
    for (auto lane : lanes)
        check_lane(type, lane);
    auto value = object();
    put(value.get(), "operator", string(opcode));
    put(value.get(), "element_type", string(type));
    put(value.get(), "lane_count", integer(lanes.size()));
    if (op == "recognize_reductions") {
        put(value.get(), "recognized", boolean(true));
        return value;
    }

    const auto relaxed = get(source, "allow_reassociate");
    if (relaxed && !kind(relaxed, MLVM_K_BOOL))
        throw std::invalid_argument("allow_reassociate must be a boolean");
    const bool balance = type == "bool" || (relaxed && relaxed->as.boolean);
    auto instructions = array();
    std::vector<std::string> level;
    for (size_t i = 0; i < lanes.size(); ++i) {
        auto instruction = object();
        const auto name = "%lane" + std::to_string(i);
        level.push_back(name);
        put(instruction.get(), "op", string("const"));
        put(instruction.get(), "type", string(type));
        put(instruction.get(), "result", string(name));
        put(instruction.get(), "value", clone(lanes[i]));
        push(instructions.get(), std::move(instruction));
    }
    auto steps = array();
    const auto combine = [&](Text left, Text right) {
        const auto name = "%reduce" + std::to_string(steps->as.array.len);
        auto step = object();
        auto operands = array();
        push(operands.get(), string(left));
        push(operands.get(), string(right));
        put(step.get(), "op", string(opcode));
        put(step.get(), "type", string(type));
        put(step.get(), "result", string(name));
        put(step.get(), "operands", std::move(operands));
        push(steps.get(), clone(step.get()));
        push(instructions.get(), std::move(step));
        return name;
    };
    if (balance) {
        while (level.size() > 1) {
            std::vector<std::string> next;
            for (size_t i = 0; i < level.size(); i += 2)
                next.push_back(i + 1 == level.size() ? level[i] : combine(level[i], level[i + 1]));
            level = std::move(next);
        }
    } else {
        for (size_t i = 1; i < level.size(); ++i)
            level.front() = combine(level.front(), level[i]);
    }
    put(value.get(), "result", string(level.front()));
    put(value.get(), "steps", std::move(steps));
    if (op == "lower_horizontal_ops") {
        auto module_record = module(nullptr);
        auto function = object();
        auto block = object();
        auto terminator = object();
        put(terminator.get(), "op", string("ret"));
        put(terminator.get(), "value", string(level.front()));
        put(block.get(), "name", string("entry"));
        put(block.get(), "instructions", std::move(instructions));
        put(block.get(), "terminator", std::move(terminator));
        auto blocks = array();
        push(blocks.get(), std::move(block));
        put(function.get(), "name", string("reduce"));
        put(function.get(), "blocks", std::move(blocks));
        auto results = array();
        push(results.get(), string(type));
        put(function.get(), "results", std::move(results));
        push(get(module_record.get(), "functions"), std::move(function));
        scalar::from_module(module_record.get());
        put(value.get(), "module", std::move(module_record));
    }
    return value;
}

inline Value vector_lift(Text op, Node source)
{
    const auto lanes = lane_count(get(source, "lane_count"), "lane_count");
    if (op == "synthesize_lane_types")
        return shape(element_type(source), lanes);
    if (op == "widen_scalars") {
        const auto type = element_type(source);
        const auto scalar_value = get(source, "value");
        check_lane(type, scalar_value);
        auto value = shape(type, lanes);
        auto elements = array();
        for (size_t lane = 0; lane < lanes; ++lane)
            push(elements.get(), clone(scalar_value));
        put(value.get(), "lanes", std::move(elements));
        return value;
    }

    const auto input = get(source, "module");
    const auto parsed = scalar::from_module(input ? input : source);
    const auto &code = parsed.code();
    auto vectors = array();
    for (const auto &instruction : code) {
        auto vector = object();
        const auto opcode = instruction.opcode;
        auto args = array();
        for (const auto operand : instruction.operands)
            push(args.get(), integer(operand));
        put(vector.get(), "id", integer(instruction.id));
        put(vector.get(), "op", string(opcode == "const" ? "vector.splat" : "vector." + opcode));
        put(vector.get(), "operands", std::move(args));
        if (instruction.type != scalar::Type::none)
            put(vector.get(), "type", shape(scalar::spelling(instruction.type), lanes));
        if (opcode == "const") {
            const auto &literal = instruction.literal;
            auto value = std::visit([](auto item) -> Value {
                using T = decltype(item);
                if constexpr (std::is_same_v<T, bool>)
                    return boolean(item);
                else if constexpr (std::is_same_v<T, std::int64_t>)
                    return integer(item);
                else if constexpr (std::is_same_v<T, double>)
                    return owned(mlvm_k_number(item));
                else
                    throw std::logic_error("validated constant is missing a scalar literal");
            }, literal);
            put(vector.get(), "value", std::move(value));
        }
        push(vectors.get(), std::move(vector));
    }
    auto value = object();
    put(value.get(), "lane_count", integer(lanes));
    put(value.get(), "instructions", std::move(vectors));
    return value;
}

struct Builtin {
    Text alias;
    Text id;
    size_t operands;
    Text amd64;
    Text riscv64;
    Text feature_amd64;
    Text feature_riscv64;
};

inline constexpr Builtin builtins[] = {
    {"__builtin_popcountll", "ctpop", 1, "popcnt", "cpop", "popcnt", "zbb"},
    {"__builtin_clzll", "ctlz_nonzero", 1, "", "clz", "", "zbb"},
    {"__builtin_ctzll", "cttz_nonzero", 1, "", "ctz", "", "zbb"},
    {"__builtin_fma", "fma", 3, "vfmadd231sd", "", "fma", ""},
};

inline Value recognition(Text op, Node source)
{
    const auto instructions = sequence(get(source, "instructions"), "instructions");
    const auto target_value = get(source, "target");
    const auto target = text(target_value);
    if (op == "tag_lowerable_ops" && target != "amd64" && target != "riscv64")
        throw std::invalid_argument("intrinsic tagging requires target amd64 or riscv64");
    std::set<Text> features;
    for (const auto feature : sequence(get(source, "features"), "features", false)) {
        if (!kind(feature, MLVM_K_STRING))
            throw std::invalid_argument("target features must be strings");
        features.insert(text(feature));
    }
    auto after = array();
    auto report = array();
    for (size_t i = 0; i < instructions.size(); ++i) {
        const auto instruction = instructions[i];
        if (!kind(instruction, MLVM_K_OBJECT) || text(get(instruction, "op")).empty())
            throw std::invalid_argument("intrinsic recognition requires instruction objects with op");
        const auto opcode = text(get(instruction, "op"));
        const auto name = opcode == "call" ? text(get(instruction, "callee")) : opcode;
        const auto found = std::ranges::find_if(builtins, [&](const auto &builtin) {
            return (opcode == "call" && builtin.alias == name) ||
                   (opcode != "call" && builtin.id == name);
        });
        auto updated = clone(instruction);
        if (found != std::end(builtins)) {
            if (sequence(get(instruction, "operands"), "intrinsic operands").size() != found->operands)
                throw std::invalid_argument("incorrect arity for intrinsic " + std::string(found->id));
            const auto type = text(get(instruction, "type"));
            if (type != (found->id == "fma" ? "f64" : "i64"))
                throw std::invalid_argument("intrinsic requires its declared scalar type");
            if (opcode == "call") {
                const auto linkage = text(get(instruction, "linkage"));
                if (linkage != "builtin") {
                    push(after.get(), std::move(updated));
                    continue;
                }
            }
            auto entry = object();
            put(entry.get(), "index", integer(i));
            put(entry.get(), "intrinsic", string(found->id));
            const auto machine = target == "amd64" ? found->amd64 : found->riscv64;
            const auto feature = target == "amd64" ? found->feature_amd64 : found->feature_riscv64;
            if (op == "recognize_intrinsic_idioms")
                put(updated.get(), "op", string(found->id));
            if (op == "tag_lowerable_ops") {
                const bool available = !machine.empty() && features.contains(feature);
                put(entry.get(), "lowerable", boolean(available));
                put(updated.get(), "machine_opcode", available ? string(machine) : clone(nullptr));
            }
            push(report.get(), std::move(entry));
        }
        push(after.get(), std::move(updated));
    }
    auto value = object();
    put(value.get(), "instructions", std::move(after));
    put(value.get(), "recognition_report", std::move(report));
    return value;
}

inline Value execute(Text name, Text op, Node source)
{
    constexpr Text prefix = "langsys.intrinsics.";
    if (!name.starts_with(prefix))
        return {};
    name.remove_prefix(prefix.size());
    if (name == "lane_packing") return packing(op, source);
    if (name == "mask_materialization") return masks(op, source);
    if (name == "shuffle_canonicalization") return shuffle(op, source);
    if (name == "reduction_lowering") return reduction(op, source);
    if (name == "vector_lift") return vector_lift(op, source);
    if (name == "intrinsic_recognition") return recognition(op, source);
    return {};
}

} // namespace mlvm::ilkern::detail::intrinsic_kernels
