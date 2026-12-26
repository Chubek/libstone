#pragma once
#include "Common.hpp"
#include "../liblr/LALR.hpp"

namespace firestone::repair {
using Tokens = std::vector<lr::Symbol>;
struct TokenRepairReport : SearchReport<Tokens> {
    std::optional<std::size_t> edit_cost;
    bool minimum_cost_known = false;
};

namespace detail {
// Breadth-first unit-cost correction over insert/delete/substitute. The
// recognizer sees complete input, not a local success heuristic. All lower
// layers are checked before accepting a repair. This is not CPCT+.
template<class Accept>
TokenRepairReport search_tokens(const lr::LRParser& parser, const Tokens& original, Tokens alphabet,
                                SearchLimits limits, Accept accept) {
    TokenRepairReport report;
    const auto& grammar = parser.table().grammar();
    lr::validateInput(grammar, original); lr::validateInput(grammar, alphabet);
    std::sort(alphabet.begin(), alphabet.end());
    alphabet.erase(std::unique(alphabet.begin(), alphabet.end()), alphabet.end());
    if (!limits.maximum_states || !limits.maximum_work || !limits.maximum_results ||
        original.size() > limits.maximum_work || alphabet.size() > limits.maximum_work) {
        report.status = SearchStatus::Limit; return report;
    }
    std::set<Tokens> seen{original};
    std::vector<Tokens> layer{original};
    report.states = 1;
    auto max_depth = std::min(limits.maximum_depth, limits.maximum_cost);
    bool partial_layer = false;
    for (std::size_t depth = 0; ; ++depth) {
        // Charge at least one operation plus token count per recognition.
        for (const auto& tokens : layer) {
            if (!consume(report.work, limits.maximum_work, saturated_add(tokens.size(), 1))) {
                report.status = SearchStatus::Limit; return report;
            }
            if (!parser.accepts(tokens)) continue;
            if (!depth) { report.status = SearchStatus::AlreadyValid; report.edit_cost = 0; report.minimum_cost_known = true; return report; }
            if (!accept(tokens)) continue;
            report.edit_cost = depth;
            report.minimum_cost_known = true; // all strictly cheaper layers were complete
            if (report.results.size() >= limits.maximum_results) {
                report.status = SearchStatus::Limit; return report;
            }
            report.results.push_back(tokens);
        }
        if (!report.results.empty()) {
            report.status = partial_layer ? SearchStatus::Limit : SearchStatus::Found; return report;
        }
        if (partial_layer) { report.status = SearchStatus::Limit; return report; }
        if (depth == max_depth) { report.status = SearchStatus::Exhausted; return report; }
        std::vector<Tokens> next;
        auto enqueue = [&](Tokens candidate) {
            if (!consume(report.work, limits.maximum_work, saturated_add(candidate.size(), 1))) { partial_layer = true; return; }
            if (seen.count(candidate)) return;
            if (!consume(report.states, limits.maximum_states)) { partial_layer = true; return; }
            seen.insert(candidate); next.push_back(std::move(candidate));
        };
        for (const auto& tokens : layer) {
            for (std::size_t i = 0; i <= tokens.size() && !partial_layer; ++i) {
                if (i < tokens.size()) {
                    auto deleted = tokens; deleted.erase(deleted.begin() + static_cast<std::ptrdiff_t>(i)); enqueue(std::move(deleted));
                    for (auto terminal : alphabet) {
                        if (partial_layer) break;
                        if (tokens[i] == terminal) continue;
                        auto changed = tokens; changed[i] = terminal; enqueue(std::move(changed));
                    }
                }
                for (auto terminal : alphabet) {
                    if (partial_layer) break;
                    auto inserted = tokens;
                    inserted.insert(inserted.begin() + static_cast<std::ptrdiff_t>(i), terminal); enqueue(std::move(inserted));
                }
            }
            if (partial_layer) break;
        }
        if (next.empty()) { report.status = partial_layer ? SearchStatus::Limit : SearchStatus::Exhausted; return report; }
        layer = std::move(next);
    }
}
} // namespace detail

inline TokenRepairReport repair_tokens(const lr::LRParser& parser, const Tokens& original, Tokens alphabet,
                                       SearchLimits limits = {}) {
    return detail::search_tokens(parser, original, std::move(alphabet), limits, [](const Tokens&) { return true; });
}

// The frontend owns a concrete rendering of the whole repair region. It
// must preserve token payloads/trivia as needed; recognition of token kinds
// alone is not validation of emitted source text.
struct TokenRepairTask {
    diag::SourceSpan region;
    Tokens original, alphabet;
    std::function<std::optional<std::string>(const Tokens&)> render;
};
using TokenTaskFactory = std::function<std::optional<TokenRepairTask>(const diag::SourceManager&, const diag::Diagnostic&)>;
inline diag::RepairProvider token_provider(lr::LRParser parser, TokenTaskFactory task_factory, SearchLimits limits = {}) {
    if (!task_factory) throw std::invalid_argument("missing token repair task factory");
    return [parser = std::move(parser), task_factory = std::move(task_factory), limits]
           (const auto& sources, const auto& diagnostic, std::size_t remaining) {
        std::vector<diag::RepairCandidate> out;
        if (!remaining) return out;
        auto task = task_factory(sources, diagnostic);
        if (!task || !task->render || !sources.valid(task->region)) return out;
        auto bounded = provider_limits(limits, remaining);
        const auto original_text = sources.slice(task->region);
        std::set<std::string> rendered;
        std::vector<std::string> replacements;
        auto report = detail::search_tokens(parser, task->original, std::move(task->alphabet), bounded, [&](const Tokens& tokens) {
            auto text = task->render(tokens);
            if (!text || *text == original_text || !rendered.insert(*text).second) return false;
            if (replacements.size() < bounded.maximum_results) replacements.push_back(std::move(*text));
            return true;
        });
        for (auto& replacement : replacements) {
            out.push_back(make_candidate(sources, task->region, std::move(replacement), "token:" + std::to_string(out.size()),
                                         "candidate token-sequence correction", *report.edit_cost));
        }
        return out;
    };
}
} // namespace firestone::repair
