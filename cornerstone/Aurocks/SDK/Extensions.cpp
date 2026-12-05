#include "Pipeline.hpp"

#include "../src/Emitter.hpp"

#include <algorithm>
#include <initializer_list>
#include <set>

namespace aurocks::sdk {
namespace {

bool letter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

bool digit(char c) { return c >= '0' && c <= '9'; }

bool identifier(std::string_view name, bool hyphens = false) {
    return !name.empty() && letter(name.front()) &&
        std::all_of(name.begin() + 1, name.end(), [&](char c) {
            return letter(c) || digit(c) || (hyphens && c == '-');
        });
}

bool reserved(std::string_view name, std::initializer_list<std::string_view> names) {
    return std::find(names.begin(), names.end(), name) != names.end();
}

template <typename Map, typename Callback>
bool addNamed(Map& map, std::string name, Callback callback) {
    return callback && identifier(name, true) &&
        map.try_emplace(std::move(name), std::move(callback)).second;
}

template <typename Map>
const typename Map::mapped_type* findNamed(const Map& map, std::string_view name) {
    const auto entry = map.find(name);
    return entry == map.end() ? nullptr : &entry->second;
}

} // namespace

bool Registry::addDirective(std::string name, DirectiveHandlers handlers) {
    if ((!handlers.grammar && !handlers.production) || !identifier(name) ||
        name.find_first_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ") != std::string::npos ||
        reserved(name, {"start", "skip", "empty", "algorithm", "algo", "backend", "expect",
                        "prefer", "avoid", "priority", "dprec", "fault", "disambiguator",
                        "lexer", "processor", "rewriter"})) {
        return false;
    }
    return directives_.try_emplace(std::move(name), std::move(handlers)).second;
}

bool Registry::addRewriter(std::string name, GrammarPass rewrite) {
    return !reserved(name, {"none", "lua"}) && addNamed(rewriters_, std::move(name), std::move(rewrite));
}

bool Registry::addProcessor(std::string name, GrammarPass process) {
    return addNamed(processors_, std::move(name), std::move(process));
}

bool Registry::addLexer(std::string name, Lexer lexer) {
    return addNamed(lexers_, std::move(name), std::move(lexer));
}

bool Registry::addDisambiguator(std::string name, Disambiguator disambiguate) {
    return !reserved(name, {"first", "error", "prefer", "priority", "lua"}) &&
        addNamed(disambiguators_, std::move(name), std::move(disambiguate));
}

bool Registry::addAlgorithm(std::string name, Algorithm algorithm) {
    return algorithm.analyze && identifier(name, true) &&
        !reserved(name, {"earley", "lr1", "lalr1", "slr1"}) &&
        algorithms_.try_emplace(std::move(name), std::move(algorithm)).second;
}

const DirectiveHandlers* Registry::directive(std::string_view name) const { return findNamed(directives_, name); }
const GrammarPass* Registry::rewriter(std::string_view name) const { return findNamed(rewriters_, name); }
const GrammarPass* Registry::processor(std::string_view name) const { return findNamed(processors_, name); }
const Lexer* Registry::lexer(std::string_view name) const { return findNamed(lexers_, name); }
const Disambiguator* Registry::disambiguator(std::string_view name) const { return findNamed(disambiguators_, name); }
const Algorithm* Registry::algorithm(std::string_view name) const { return findNamed(algorithms_, name); }

namespace detail {
namespace {

const Directive* selectOne(const Grammar& grammar, std::string_view name, Diagnostics& diagnostics) {
    const Directive* selected = nullptr;
    for (const auto& directive : grammar.directives) {
        if (directive.name != name) continue;
        if (selected) {
            error(diagnostics, directive.location, name == "rewriter" ? "rewriter" : "duplicate-directive",
                  "duplicate %" + directive.name + " directive");
            return nullptr;
        }
        selected = &directive;
    }
    return selected;
}

template <typename Callback>
const Callback* resolve(const Callback* callback, const Directive& directive, Diagnostics& diagnostics) {
    if (!callback)
        error(diagnostics, directive.location, "sdk-selection",
              "%" + directive.name + " requires a registered name, got '" + directive.value + "'");
    return callback;
}

std::string_view policyName(Policy policy) {
    switch (policy) {
    case Policy::first: return "first";
    case Policy::error: return "error";
    case Policy::prefer: return "prefer";
    case Policy::priority: return "priority";
    }
    return {};
}

Grammar emissionGrammar(const Grammar& grammar, const Registry& registry) {
    auto output = grammar;
    const auto handled = [&](const Directive& directive) {
        return directive.name == "lexer" || directive.name == "processor" || registry.directive(directive.name);
    };
    std::erase_if(output.directives, handled);
    for (auto& rule : output.rules)
        std::erase_if(rule.directives, handled);
    return output;
}

Selection selectAlgorithm(const Grammar& grammar, const Analysis& analysis, const Options& options) {
    if (options.algorithm.empty()) {
        for (const auto& directive : grammar.directives)
            if (directive.name == "algorithm" || directive.name == "algo")
                return {analysis.algorithm, directive.location};
    }
    return {analysis.algorithm, {}};
}

} // namespace

void error(Diagnostics& diagnostics, Location location, std::string code, std::string message) {
    diagnostics.push_back({Severity::error, location, std::move(code), std::move(message)});
}

bool hasErrors(const Diagnostics& diagnostics) {
    return std::any_of(diagnostics.begin(), diagnostics.end(), [](const Diagnostic& diagnostic) {
        return diagnostic.severity == Severity::error;
    });
}

void applyDirectives(Grammar& grammar, const Registry& registry, Diagnostics& diagnostics) {
    const auto declarations = grammar.directives;
    for (const auto& directive : declarations) {
        const auto* handlers = registry.directive(directive.name);
        if (!handlers) continue;
        if (!handlers->grammar) {
            error(diagnostics, directive.location, "directive-scope",
                  "%" + directive.name + " belongs on a production");
            return;
        }
        if (!invoke("directive", {directive.name, directive.location}, diagnostics, [&] {
                handlers->grammar(directive, grammar, diagnostics);
            })) return;
    }
    for (auto& rule : grammar.rules) {
        const auto annotations = rule.directives;
        for (const auto& directive : annotations) {
            const auto* handlers = registry.directive(directive.name);
            if (!handlers) continue;
            if (!handlers->production) {
                error(diagnostics, directive.location, "directive-scope",
                      "%" + directive.name + " belongs in the grammar declarations");
                return;
            }
            if (!invoke("directive", {directive.name, directive.location}, diagnostics, [&] {
                    handlers->production(directive, rule, diagnostics);
                })) return;
        }
    }
}

Selection applyRewriter(Grammar& grammar, const Registry& registry, Diagnostics& diagnostics) {
    const auto* directive = selectOne(grammar, "rewriter", diagnostics);
    if (!directive || reserved(directive->value, {"none", "lua"})) return {};
    const auto* callback = resolve(registry.rewriter(directive->value), *directive, diagnostics);
    if (!callback) return {};
    Selection selected{directive->value, directive->location};
    invoke("rewriter", selected, diagnostics, [&] { (*callback)(grammar, diagnostics); });
    return selected;
}

void applyProcessors(Grammar& grammar, const Registry& registry, Diagnostics& diagnostics) {
    const auto declarations = grammar.directives;
    for (const auto& directive : declarations) {
        if (directive.name != "processor") continue;
        const auto* callback = resolve(registry.processor(directive.value), directive, diagnostics);
        if (!callback || !invoke("processor", {directive.value, directive.location}, diagnostics, [&] {
                (*callback)(grammar, diagnostics);
            })) return;
    }
}

std::string applyLexer(Grammar& grammar, const Registry& registry, Diagnostics& diagnostics) {
    const auto* directive = selectOne(grammar, "lexer", diagnostics);
    if (!directive) return {};
    const auto* callback = resolve(registry.lexer(directive->value), *directive, diagnostics);
    if (!callback) return {};
    const Selection selected{directive->value, directive->location};
    std::string source;
    if (invoke("lexer", selected, diagnostics, [&] { source = (*callback)(grammar, diagnostics); }) &&
        source.find('\0') != std::string::npos) {
        error(diagnostics, selected.location, "sdk-lexer", "lexer source must not contain NUL bytes");
    }
    return source;
}

void validateGrammarEdits(const Grammar& grammar, Diagnostics& diagnostics) {
    if (!identifier(grammar.start))
        error(diagnostics, {}, "sdk-grammar", "start symbol must be a production identifier");
    for (const auto& rule : grammar.rules) {
        if (!identifier(rule.lhs))
            error(diagnostics, rule.location, "sdk-grammar", "production name must be an identifier");
        if (rule.action.find('\0') != std::string::npos)
            error(diagnostics, rule.location, "sdk-grammar", "actions must not contain NUL bytes");
        for (const auto& directive : rule.directives)
            if (directive.name == "processor" || directive.name == "lexer")
                error(diagnostics, directive.location, "directive-scope",
                      "%" + directive.name + " belongs in the grammar declarations");
        for (const auto& symbol : rule.rhs) {
            switch (symbol.kind) {
            case SymbolKind::nonterminal:
            case SymbolKind::literal:
            case SymbolKind::regex:
            case SymbolKind::empty: break;
            default:
                error(diagnostics, symbol.location, "sdk-grammar", "unknown symbol kind");
            }
        }
    }
    if (grammar.prologue.find('\0') != std::string::npos || grammar.epilogue.find('\0') != std::string::npos)
        error(diagnostics, {}, "sdk-grammar", "prologue and epilogue must not contain NUL bytes");
}

Selection selectDisambiguator(const Grammar& grammar, const Options& options) {
    if (!options.disambiguator.empty()) return {options.disambiguator, {}};
    for (const auto& directive : grammar.directives)
        if (directive.name == "disambiguator") return {directive.value, directive.location};
    return {};
}

std::string applyDisambiguator(Grammar& grammar, const Disambiguator& callback, const Selection& selected,
                               Options& options, Diagnostics& diagnostics) {
    Disambiguation result;
    if (!invoke("disambiguator", selected, diagnostics, [&] { result = callback(grammar, diagnostics); }))
        return {};
    const auto policy = policyName(result.policy);
    if (policy.empty())
        error(diagnostics, selected.location, "sdk-policy", "unknown built-in ambiguity policy");
    if (result.runtime_source.find('\0') != std::string::npos)
        error(diagnostics, selected.location, "sdk-policy", "disambiguator source must not contain NUL bytes");
    std::set<std::size_t> scored;
    for (const auto& score : result.scores) {
        if (score.production >= grammar.rules.size() || !scored.insert(score.production).second) {
            error(diagnostics, selected.location, "sdk-score", "invalid or repeated production score");
            continue;
        }
        const auto& rule = grammar.rules[score.production];
        for (const auto& directive : rule.directives)
            if (directive.name == "dprec" || directive.name == "priority")
                error(diagnostics, directive.location, "sdk-score",
                      "a disambiguator cannot replace an explicit %" + directive.name);
    }
    if (hasErrors(diagnostics)) return {};
    for (const auto& score : result.scores)
        grammar.rules[score.production].directives.push_back(
            {"priority", std::to_string(score.priority), selected.location});
    options.disambiguator = policy;
    return std::move(result.runtime_source);
}

void generate(const Grammar& grammar, const Options& options, const Registry& registry,
              const AlgorithmAnalysis& sdkAnalysis, std::string_view lexerSource,
              std::string_view disambiguatorSource, Result& result) {
    const auto* algorithm = registry.algorithm(result.analysis.algorithm);
    const bool customOutput = algorithm && algorithm->emit;
    if ((!lexerSource.empty() || !disambiguatorSource.empty()) && !customOutput) {
        error(result.diagnostics, {}, "sdk-generator",
              "custom lexer or disambiguator C source requires an SDK algorithm generator");
        return;
    }

    const auto prepared = emissionGrammar(grammar, registry);
    if (options.check_only || customOutput)
        aurocks::detail::validateEmission(prepared, result.analysis, options.entrypoint, result.diagnostics);
    if (!result.ok()) return;

    const auto selection = selectAlgorithm(grammar, result.analysis, options);
    const Generation generation{grammar, result.analysis, sdkAnalysis, options.entrypoint,
                                lexerSource, disambiguatorSource};
    if (algorithm && algorithm->validate &&
        !invoke("algorithm validation", selection, result.diagnostics, [&] {
            algorithm->validate(generation, result.diagnostics);
        })) return;

    if (options.check_only) return;
    if (!customOutput) {
        result.source = aurocks::detail::emit(prepared, result.analysis, options.entrypoint, result.diagnostics);
        return;
    }
    if (invoke("algorithm generator", selection, result.diagnostics, [&] {
            result.source = algorithm->emit(generation, result.diagnostics);
        }) && (result.source.empty() || result.source.find('\0') != std::string::npos)) {
        error(result.diagnostics, selection.location, "sdk-generator",
              "the algorithm generator must return nonempty C source without NUL bytes");
    }
}

} // namespace detail
} // namespace aurocks::sdk
