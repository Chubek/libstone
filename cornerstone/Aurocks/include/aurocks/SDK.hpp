#pragma once

#include "aurocks/Compiler.hpp"

#include <any>
#include <functional>
#include <map>

namespace aurocks::sdk {

using Diagnostics = std::vector<Diagnostic>;
using GrammarDirective = std::function<void(const Directive&, Grammar&, Diagnostics&)>;
using RuleDirective = std::function<void(const Directive&, Rule&, Diagnostics&)>;
using GrammarPass = std::function<void(Grammar&, Diagnostics&)>;

// Lower scanner rules to canonical literals/regexes, and optionally return
// scanner C source for a custom algorithm generator to consume.
using Lexer = std::function<std::string(Grammar&, Diagnostics&)>;

enum class Policy { first, error, prefer, priority };

struct RuleScore {
    std::size_t production; // Zero-based alternative index in Grammar::rules.
    int priority;
};

struct Disambiguation {
    Policy policy = Policy::priority;
    std::vector<RuleScore> scores;
    std::string runtime_source; // Optional C source for a custom generator.
};

using Disambiguator = std::function<Disambiguation(const Grammar&, Diagnostics&)>;

struct AlgorithmAnalysis {
    std::size_t states = 0;
    std::size_t conflicts = 0;
    std::any data; // Per-compile analysis data owned through generation.
};

struct Generation {
    const Grammar& grammar;
    const Analysis& analysis; // Includes the effective built-in ambiguity policy.
    const AlgorithmAnalysis& algorithm_analysis;
    std::string_view entrypoint; // Host alias; may be empty.
    std::string_view lexer_source;
    std::string_view disambiguator_source;
};

struct Algorithm {
    // Required. Metrics participate in %expect, including in check-only mode.
    std::function<AlgorithmAnalysis(const Grammar&, const Analysis&, Diagnostics&)> analyze;
    // Optional. With no emitter, use the selected backend's built-in runtime.
    std::function<std::string(const Generation&, Diagnostics&)> emit;
    // Optional. Check generator requirements in both check-only and emit modes.
    std::function<void(const Generation&, Diagnostics&)> validate;
};

struct DirectiveHandlers {
    GrammarDirective grammar;
    RuleDirective production;
};

// One host-owned registry can serve multiple independent compilations.
// Register callbacks before sharing it; callbacks supply their own
// synchronization when they capture shared mutable state.
class Registry {
public:
    // Return false for invalid or reserved names, duplicates or missing
    // required callbacks. Names are case-sensitive, except directive names
    // must use the lowercase spelling produced by the canonical frontend.
    bool addDirective(std::string name, DirectiveHandlers handlers);
    bool addRewriter(std::string name, GrammarPass rewrite);
    bool addProcessor(std::string name, GrammarPass process);
    bool addLexer(std::string name, Lexer lexer);
    bool addDisambiguator(std::string name, Disambiguator disambiguate);
    bool addAlgorithm(std::string name, Algorithm algorithm);

    [[nodiscard]] const DirectiveHandlers* directive(std::string_view name) const;
    [[nodiscard]] const GrammarPass* rewriter(std::string_view name) const;
    [[nodiscard]] const GrammarPass* processor(std::string_view name) const;
    [[nodiscard]] const Lexer* lexer(std::string_view name) const;
    [[nodiscard]] const Disambiguator* disambiguator(std::string_view name) const;
    [[nodiscard]] const Algorithm* algorithm(std::string_view name) const;

private:
    std::map<std::string, DirectiveHandlers, std::less<>> directives_;
    std::map<std::string, GrammarPass, std::less<>> rewriters_;
    std::map<std::string, GrammarPass, std::less<>> processors_;
    std::map<std::string, Lexer, std::less<>> lexers_;
    std::map<std::string, Disambiguator, std::less<>> disambiguators_;
    std::map<std::string, Algorithm, std::less<>> algorithms_;
};

// Compile synchronously with a read-only registry and a private copy of the
// grammar. Callback arguments must not be retained beyond the callback.
Result compile(std::string_view source, const Registry& registry, const Options& options = {});

} // namespace aurocks::sdk
