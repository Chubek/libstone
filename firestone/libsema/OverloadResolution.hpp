#pragma once
#include "CallCheck.hpp"
#include "ConversionCheck.hpp"

namespace firestone::sema {

struct OverloadCandidate { std::string id; FunctionSignature signature; };
enum class OverloadStatus { NoMatch, Unique, Ambiguous };
struct OverloadResult {
    OverloadStatus status = OverloadStatus::NoMatch;
    std::optional<std::size_t> selected;
    std::vector<std::size_t> best;
    ir::Diagnostics diagnostics;
};

// Each pair is compared argument by argument, not by summing conversion costs.
// A variadic argument is less specific than a typed one. Return type is not
// considered. Tied/incomparable candidates remain ambiguous.
inline OverloadResult resolve_overload(const std::vector<OverloadCandidate>& candidates,
                                       const std::vector<ir::Type>& arguments) {
    struct Match { std::size_t index; std::vector<unsigned> costs; bool variadic; };
    std::vector<Match> matches;
    OverloadResult out;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        const auto& c = candidates[i];
        try { validate_signature(c.signature); }
        catch (const std::invalid_argument& e) {
            ir::diagnose(out.diagnostics, "overload.signature", c.id + ": " + e.what()); continue;
        }
        const auto count = c.signature.parameters.size();
        if (arguments.size() < count || (!c.signature.variadic && arguments.size() != count)) continue;
        Match match{i, {}, c.signature.variadic};
        bool valid = true;
        for (std::size_t p = 0; p < arguments.size(); ++p) {
            if (!arguments[p].valid_value()) { valid = false; break; }
            if (p >= count) { match.costs.push_back(2); continue; }
            auto rank = classify_conversion(arguments[p], c.signature.parameters[p]);
            if (!conversion_allowed(rank)) { valid = false; break; }
            match.costs.push_back(rank == ConversionRank::Exact ? 0u : 1u);
        }
        if (valid) matches.push_back(std::move(match));
    }
    auto better = [](const Match& a, const Match& b) {
        bool strictly = false;
        for (std::size_t p = 0; p < a.costs.size(); ++p) {
            if (a.costs[p] > b.costs[p]) return false;
            strictly |= a.costs[p] < b.costs[p];
        }
        return strictly || (!a.variadic && b.variadic);
    };
    for (const auto& a : matches) {
        bool dominated = false;
        for (const auto& b : matches) if (a.index != b.index && better(b, a)) { dominated = true; break; }
        if (!dominated) out.best.push_back(a.index);
    }
    if (out.best.size() == 1) { out.status = OverloadStatus::Unique; out.selected = out.best.front(); }
    else if (out.best.empty()) ir::diagnose(out.diagnostics, "overload.no_match", "no applicable overload");
    else { out.status = OverloadStatus::Ambiguous; ir::diagnose(out.diagnostics, "overload.ambiguous", "multiple best overloads"); }
    return out;
}

} // namespace firestone::sema
