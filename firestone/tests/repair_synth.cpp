#include <librepair/synth/SynthBridge.hpp>
#include <iostream>
using namespace firestone;

int main() {
    try {
        diag::SourceManager sources; sources.add("a", "x");
        diag::SourceSpan span{"a", 0, 1};
        diag::Diagnostic diagnostic{"wrong", diag::Severity::Error, "wrong expression", span};
        std::vector<diag::RepairCandidate> patches{
            repair::make_candidate(sources, span, "y", "expensive", "replace x", 10),
            repair::make_candidate(sources, span, "z", "cheap", "replace x", 1),
            repair::make_candidate(sources, span, "!", "bad", "bad replacement", 0)
        };
        diag::RepairEngine engine;
        engine.add_validator("accepted-syntax", [](const auto&, const auto& after, const auto&, const auto&) {
            return diag::ValidationEvidence{after.file("a").text() == "!" ? diag::ValidationStatus::Fail : diag::ValidationStatus::Pass, "syntax"};
        });
        auto outcome = repair::select_with_libsynth(sources, diagnostic, patches, engine, {20, 20, 100, 100, 0});
        if (outcome.status != repair::synthesis::SearchStatus::Found || !outcome.candidate ||
            outcome.candidate->id != "cheap" || sources.file("a").text() != "x") throw std::runtime_error("selection failed");
        auto bounded = repair::select_with_libsynth(sources, diagnostic, patches, engine, {0, 20, 100, 100, 0});
        if (bounded.status != repair::synthesis::SearchStatus::Limit || bounded.candidate) throw std::runtime_error("budget failed");
        auto undecided = repair::select_with_libsynth(sources, diagnostic, patches, diag::RepairEngine{}, {20, 20, 100, 100, 0});
        if (undecided.status != repair::synthesis::SearchStatus::Unknown || undecided.candidate) throw std::runtime_error("unverified candidate accepted");
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
