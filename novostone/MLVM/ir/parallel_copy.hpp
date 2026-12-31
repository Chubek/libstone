#ifndef MLVM_IR_PARALLEL_COPY_HPP
#define MLVM_IR_PARALLEL_COPY_HPP

#include "langsys_cfg.hpp"

#include <algorithm>
#include <map>
#include <utility>

namespace mlvm::ilkern::detail::named_ssa {

using Json = const mlvm_k_value *;

struct Copy {
    Json source;
    Json type;
};

inline std::string fresh(std::set<std::string> &reserved, std::string_view stem, size_t &next)
{
    for (;;) {
        std::string candidate = std::string(stem) + std::to_string(next++);
        if (reserved.insert(candidate).second)
            return candidate;
    }
}

inline Value copy(std::string_view result, Json operand, Json type = nullptr)
{
    auto instruction = object(), operands = array();
    put(instruction.get(), "op", string("copy"));
    put(instruction.get(), "result", string(result));
    push(operands.get(), clone(operand));
    put(instruction.get(), "operands", std::move(operands));
    if (type)
        put(instruction.get(), "type", clone(type));
    return instruction;
}

// Each destination receives the source's value as it was before the whole
// bundle. Break cycles by saving one overwritten value in a fresh temporary.
inline Value resolve_copies(std::map<std::string, Copy> pending, std::set<std::string> &reserved)
{
    auto result = array();
    std::vector<Value> temporaries;
    size_t next_temp = 1;
    std::erase_if(pending, [](const auto &entry) { return entry.first == text(entry.second.source); });
    while (!pending.empty()) {
        std::set<std::string_view> remaining_sources;
        for (const auto &[destination, move] : pending)
            if (move.source->kind == MLVM_K_STRING)
                remaining_sources.insert(text(move.source));
        auto ready = std::ranges::find_if(pending, [&](const auto &move) {
            return !remaining_sources.contains(move.first);
        });
        if (ready != pending.end()) {
            push(result.get(), copy(ready->first, ready->second.source, ready->second.type));
            pending.erase(ready);
            continue;
        }
        const auto &[victim, assignment] = *pending.begin();
        const auto saved = fresh(reserved, "%pcopy.", next_temp);
        const auto prev = string(victim);
        push(result.get(), copy(saved, prev.get(), assignment.type));
        temporaries.push_back(string(saved));
        for (auto &[destination, move] : pending)
            if (text(move.source) == victim)
                move.source = temporaries.back().get();
    }
    return result;
}

inline Value resolve_copy_request(Json copies)
{
    std::set<std::string> reserved;
    std::map<std::string, Copy> pending;
    for (const auto *move : items(langsys_cfg::require_array(copies, "parallel copies"))) {
        const auto destination = langsys_cfg::required_name(langsys_cfg::first(move, "result", "dst"),
                                                            "copy destination");
        const auto *source = langsys_cfg::first(move, "value", "src");
        if (!source || source->kind == MLVM_K_OBJECT || source->kind == MLVM_K_ARRAY)
            throw std::invalid_argument("parallel copy source must be a scalar IL operand");
        if (!pending.emplace(destination, Copy{source, get(move, "type")}).second)
            throw std::invalid_argument("parallel copy has duplicate destination");
        reserved.emplace(destination);
        if (source->kind == MLVM_K_STRING)
            reserved.emplace(text(source));
    }
    auto result = object();
    put(result.get(), "instructions", resolve_copies(std::move(pending), reserved));
    return result;
}

} // namespace mlvm::ilkern::detail::named_ssa

#endif
