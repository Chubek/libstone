#include "detail.hpp"

#include <algorithm>
#include <map>
#include <set>

namespace mlvm::bekern::detail {
namespace isel_support {
bool truthy(const mlvm_k_value *);
std::string python_string(const mlvm_k_value *, bool quote = false);
double numeric(const mlvm_k_value *);
bool equal(const mlvm_k_value *, const mlvm_k_value *);
std::vector<const mlvm_k_value *> sequence(const mlvm_k_value *, std::string_view);
Value inspect_instructions(std::string_view, const mlvm_k_value *);
}

namespace {

using namespace isel_support;

bool is_block_operation(std::string_view operation)
{
    return operation == "chain_blocks" || operation == "compute_fallthrough" ||
           operation == "reorder_basic_blocks";
}

std::vector<std::string> successors(const mlvm_k_value *block)
{
    const auto *value = get(block, "successors");
    if (value->kind == MLVM_K_STRING)
        return {std::string(text(value))};
    if (value->kind != MLVM_K_ARRAY)
        throw std::invalid_argument("block successors must be a sequence");
    std::vector<std::string> result;
    for (const auto *target : items(value))
        result.push_back(python_string(target));
    return result;
}

std::vector<Value> blocks(const mlvm_k_value *payload)
{
    std::vector<Value> result;
    for (const auto *block : sequence(get(payload, "blocks"), "blocks")) {
        if (block->kind != MLVM_K_OBJECT)
            throw std::invalid_argument("blocks must contain objects");
        auto item = clone(block);
        if (!get(block, "name"))
            put(item.get(), "name", string("block" + std::to_string(result.size())));
        if (!get(block, "successors"))
            put(item.get(), "successors", array());
        if (!get(block, "frequency"))
            put(item.get(), "frequency", owned(mlvm_k_number(1)));
        result.push_back(std::move(item));
    }
    return result;
}

std::string block_name(const mlvm_k_value *block)
{
    return python_string(get(block, "name"));
}

Value strings(const std::vector<std::string> &values)
{
    auto result = array();
    for (const auto &value : values)
        push(result.get(), string(value));
    return result;
}

Value place_blocks(const std::vector<Value> &input, const mlvm_k_value *payload)
{
    auto result = object();
    auto ordered_blocks = array();
    auto fallthroughs = array();
    if (!input.empty()) {
        std::map<std::string, const mlvm_k_value *> remaining;
        for (const auto &block : input)
            remaining[block_name(block.get())] = block.get();

        const auto *entry = get(payload, "entry");
        auto first = remaining.extract(entry ? python_string(entry) : block_name(input.front().get()));
        auto *previous = first.empty() ? input.front().get() : first.mapped();
        push(ordered_blocks.get(), clone(previous));
        while (!remaining.empty()) {
            const auto targets = successors(previous);
            auto next = remaining.end();
            for (const auto &target : targets) {
                next = remaining.find(target);
                if (next != remaining.end())
                    break;
            }
            if (next == remaining.end()) {
                double frequency = 0;
                for (auto block = remaining.begin(); block != remaining.end(); ++block) {
                    const double candidate = numeric(get(block->second, "frequency"));
                    if (next == remaining.end() || candidate > frequency ||
                        (candidate == frequency && block->first > next->first)) {
                        next = block;
                        frequency = candidate;
                    }
                }
            }
            const auto *next_name = get(next->second, "name");
            if (next_name->kind == MLVM_K_STRING &&
                std::find(targets.begin(), targets.end(), next->first) != targets.end()) {
                auto edge = array();
                push(edge.get(), clone(get(previous, "name")));
                push(edge.get(), clone(next_name));
                push(fallthroughs.get(), std::move(edge));
            }
            previous = next->second;
            push(ordered_blocks.get(), clone(previous));
            remaining.erase(next);
        }
    }
    put(result.get(), "blocks", std::move(ordered_blocks));
    put(result.get(), "fallthroughs", std::move(fallthroughs));
    return result;
}

} // namespace

// Share the CFG representation and validation with the layout operations.
Value fold_branches(std::string_view operation, const mlvm_k_value *payload)
{
    auto input = blocks(payload);
    if (input.empty())
        throw std::invalid_argument("branch operations require at least one block");
    for (auto &block : input) {
        if (operation == "fold_branch") {
            const auto targets = successors(block.get());
            const auto *condition = get(block.get(), "condition_literal");
            if (targets.size() == 2 && condition && condition->kind != MLVM_K_NULL)
                put(block.get(), "successors", strings({targets[truthy(condition) ? 0 : 1]}));
        }
        if (operation == "redirect_jump") {
            const auto targets = successors(block.get());
            if (targets.size() != 1)
                continue;
            const auto target = std::find_if(input.begin(), input.end(), [&](const Value &candidate) {
                return block_name(candidate.get()) == targets.front();
            });
            if (target != input.end()) {
                const auto redirected = successors(target->get());
                if (redirected.size() == 1)
                    put(block.get(), "successors", strings(redirected));
            }
        }
    }

    const auto *first = get(input.front().get(), "name");
    auto entry = std::find_if(input.begin(), input.end(), [](const Value &block) {
        return text(get(block.get(), "name")) == "entry";
    });
    if (entry != input.end())
        first = get(entry->get(), "name");
    if (first->kind == MLVM_K_OBJECT || first->kind == MLVM_K_ARRAY)
        throw std::invalid_argument("entry block name must be a scalar");
    std::vector<std::string> pending;
    std::set<std::string> reachable;
    if (first->kind == MLVM_K_STRING) {
        pending.emplace_back(text(first));
        reachable.insert(pending.front());
    }
    while (!pending.empty()) {
        const auto current = std::move(pending.back());
        pending.pop_back();
        for (const auto &block : input) {
            if (block_name(block.get()) != current)
                continue;
            for (const auto &target : successors(block.get())) {
                if (reachable.insert(target).second)
                    pending.push_back(target);
            }
        }
    }
    auto output = array();
    for (auto &block : input) {
        const auto *name = get(block.get(), "name");
        if (operation == "eliminate_unreachable" &&
            (name->kind == MLVM_K_OBJECT || name->kind == MLVM_K_ARRAY))
            throw std::invalid_argument("block name must be a scalar");
        if (operation != "eliminate_unreachable" || equal(name, first) ||
            (name->kind == MLVM_K_STRING && reachable.count(std::string(text(name)))))
            push(output.get(), std::move(block));
    }
    auto result = object();
    put(result.get(), "count", integer(output->as.array.len));
    put(result.get(), "blocks", std::move(output));
    auto reached = strings({reachable.begin(), reachable.end()});
    if (first->kind != MLVM_K_STRING)
        push(reached.get(), clone(first));
    put(result.get(), "reachable", std::move(reached));
    return result;
}

Value layout(std::string_view, std::string_view operation,
             const mlvm_k_value *payload, const mlvm_k_value *)
{
    if (is_block_operation(operation))
        return place_blocks(blocks(payload), payload);
    if (operation == "find_tails" || operation == "duplicate_if_beneficial" ||
        operation == "merge_after_dup") {
        auto result = object();
        auto output = array();
        std::map<std::string, std::vector<std::string>> predecessors;
        for (auto &block : blocks(payload)) {
            for (const auto &target : successors(block.get()))
                predecessors[target].push_back(block_name(block.get()));
            push(output.get(), std::move(block));
        }
        auto tails = object();
        for (const auto &[target, sources] : predecessors) {
            if (sources.size() > 1)
                put(tails.get(), target, strings(sources));
        }
        put(result.get(), "blocks", std::move(output));
        put(result.get(), "tails", std::move(tails));
        put(result.get(), "duplicated", array());
        return result;
    }
    if (operation == "hot_cold_split" || operation == "mark_regions" || operation == "emit_partitioned") {
        const auto *threshold_value = get(payload, "cold_threshold");
        const double threshold = threshold_value ? numeric(threshold_value) : 0.01;
        auto hot = array();
        auto cold = array();
        for (auto &block : blocks(payload)) {
            auto &partition = numeric(get(block.get(), "frequency")) < threshold ? cold : hot;
            push(partition.get(), std::move(block));
        }
        auto result = object();
        put(result.get(), "hot", std::move(hot));
        put(result.get(), "cold", std::move(cold));
        put(result.get(), "threshold", owned(mlvm_k_number(threshold)));
        return result;
    }
    return inspect_instructions(operation, payload);
}

} // namespace mlvm::bekern::detail
