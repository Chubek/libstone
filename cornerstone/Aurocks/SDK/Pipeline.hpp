#pragma once

#include "aurocks/SDK.hpp"

#include <exception>
#include <utility>

namespace aurocks::sdk::detail {

struct Selection {
    std::string name;
    Location location;
};

void error(Diagnostics& diagnostics, Location location, std::string code, std::string message);
[[nodiscard]] bool hasErrors(const Diagnostics& diagnostics);

template <typename Callback>
bool invoke(std::string_view point, const Selection& selection, Diagnostics& diagnostics,
            Callback&& callback) {
    try {
        std::forward<Callback>(callback)();
    } catch (const std::exception& exception) {
        error(diagnostics, selection.location, "sdk-callback",
              std::string(point) + " '" + selection.name + "': " + exception.what());
    } catch (...) {
        error(diagnostics, selection.location, "sdk-callback",
              std::string(point) + " '" + selection.name + "' threw an unknown exception");
    }
    return !hasErrors(diagnostics);
}

void applyDirectives(Grammar& grammar, const Registry& registry, Diagnostics& diagnostics);
Selection applyRewriter(Grammar& grammar, const Registry& registry, Diagnostics& diagnostics);
void applyProcessors(Grammar& grammar, const Registry& registry, Diagnostics& diagnostics);
std::string applyLexer(Grammar& grammar, const Registry& registry, Diagnostics& diagnostics);
void validateGrammarEdits(const Grammar& grammar, Diagnostics& diagnostics);

Selection selectDisambiguator(const Grammar& grammar, const Options& options);
std::string applyDisambiguator(Grammar& grammar, const Disambiguator& callback, const Selection& selected,
                               Options& options, Diagnostics& diagnostics);
void generate(const Grammar& grammar, const Options& options, const Registry& registry,
              const AlgorithmAnalysis& sdkAnalysis, std::string_view lexerSource,
              std::string_view disambiguatorSource, Result& result);

} // namespace aurocks::sdk::detail

namespace aurocks::detail {

Analysis analyze(const Grammar& grammar, const Options& options, std::vector<Diagnostic>& diagnostics,
                 const sdk::Registry* registry, sdk::AlgorithmAnalysis& sdkAnalysis);

void applyExtensions(Grammar& grammar, Options& options, std::vector<Diagnostic>& diagnostics,
                     std::string_view nativeRewriter);

} // namespace aurocks::detail
