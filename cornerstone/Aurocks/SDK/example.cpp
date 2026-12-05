#include "aurocks/SDK.hpp"

#include <iostream>
#include <stdexcept>
#include <utility>

namespace {

namespace au = aurocks;
namespace sdk = aurocks::sdk;

constexpr std::string_view canonicalGrammar = R"grammar(
%start start
%layout ascii
%rewriter replace_sample
%processor require_start
%lexer digit_class
%disambiguator choose_tag
%expect 1
start: 'placeholder' { $$ = NULL; } | 'placeholder' %tag { $$ = (void *)"chosen"; };
)grammar";

constexpr std::string_view customGrammar = R"(
%start sample
%algorithm single_byte
%lexer ascii_casefold
%expect 0
sample: 'x';
)";

void addChecks(sdk::Registry& extensions) {
    if (!extensions.addDirective("layout", {[](const au::Directive& directive, au::Grammar& grammar,
                                              sdk::Diagnostics& diagnostics) {
            if (directive.value == "ascii") {
                grammar.skip = "[ \t]+";
            } else {
                diagnostics.push_back({au::Severity::error, directive.location, "layout", "expected %layout ascii"});
            }
        }, {}}) ||
        !extensions.addDirective("tag", {{}, [](const au::Directive& directive, au::Rule& rule,
                                                sdk::Diagnostics& diagnostics) {
            if (!directive.value.empty()) {
                diagnostics.push_back({au::Severity::error, directive.location, "tag", "%tag takes no argument"});
                return;
            }
            rule.action += "\n/* tagged production */";
        }}) ||
        !extensions.addRewriter("replace_sample", [](au::Grammar& grammar, sdk::Diagnostics&) {
            for (auto& rule : grammar.rules)
                for (auto& symbol : rule.rhs)
                    if (symbol.kind == au::SymbolKind::literal && symbol.text == "placeholder")
                        symbol.text = "digit";
        }) ||
        !extensions.addProcessor("require_start", [](au::Grammar& grammar, sdk::Diagnostics& diagnostics) {
            for (const auto& rule : grammar.rules)
                if (rule.lhs == grammar.start) return;
            diagnostics.push_back({au::Severity::error, {}, "require-start", "missing start production"});
        }) ||
        !extensions.addLexer("digit_class", [](au::Grammar& grammar, sdk::Diagnostics&) -> std::string {
            for (auto& rule : grammar.rules)
                for (auto& symbol : rule.rhs)
                    if (symbol.kind == au::SymbolKind::literal && symbol.text == "digit")
                        symbol = {au::SymbolKind::regex, "[0-9]", symbol.location};
            return {};
        }) ||
        !extensions.addDisambiguator("choose_tag", [](const au::Grammar& grammar, sdk::Diagnostics&) {
            sdk::Disambiguation selection;
            for (std::size_t i = 0; i < grammar.rules.size(); ++i)
                for (const auto& directive : grammar.rules[i].directives)
                    if (directive.name == "tag") selection.scores.push_back({i, 1});
            return selection;
        })) {
        throw std::runtime_error("could not register the canonical example extensions");
    }
}

void addCustomParser(sdk::Registry& extensions) {
    sdk::Algorithm singleByte;
    singleByte.analyze = [](const au::Grammar& grammar, const au::Analysis&, sdk::Diagnostics& diagnostics) {
        if (grammar.rules.size() == 1) {
            const auto& rule = grammar.rules.front();
            if (rule.lhs == grammar.start && rule.rhs.size() == 1 && rule.action.empty() &&
                rule.rhs.front().kind == au::SymbolKind::literal && rule.rhs.front().text.size() == 1) {
                return sdk::AlgorithmAnalysis{2, 0, static_cast<unsigned char>(rule.rhs.front().text[0])};
            }
        }
        diagnostics.push_back({au::Severity::error, {}, "single-byte", "expected one one-byte literal production"});
        return sdk::AlgorithmAnalysis{};
    };
    singleByte.validate = [](const sdk::Generation& generation, sdk::Diagnostics& diagnostics) {
        const auto& grammar = generation.grammar;
        if (generation.lexer_source.empty() || !generation.disambiguator_source.empty() ||
            generation.analysis.backend != "portable" || grammar.skip || !grammar.faults.empty()) {
            diagnostics.push_back({au::Severity::error, {}, "single-byte",
                                   "single_byte requires a scanner and portable output without layout or faults"});
        }
    };
    singleByte.emit = [](const sdk::Generation& generation, sdk::Diagnostics&) {
        const auto expected = std::any_cast<unsigned char>(generation.algorithm_analysis.data);
        const auto parse = "parse_" + generation.grammar.start;
        std::string out = "#include <stddef.h>\n" + generation.grammar.prologue + "\n";
        out += generation.lexer_source;
        out += "\nstatic const char *last_error;\nstatic char match;\n"
               "void *" + parse + "(const char *input) {\n"
               "    last_error = input;\n"
               "    if (!input || !input[0] || !match_byte((unsigned char)input[0], " + std::to_string(expected) +
               ")) return NULL;\n"
               "    if (input[1]) { last_error = input + 1; return NULL; }\n"
               "    last_error = NULL;\n"
               "    match = input[0];\n"
               "    return &match;\n"
               "}\n";
        out += "const char *" + parse + "_error(void) { return last_error; }\n";
        const auto alias = [&](std::string_view name) {
            out += "void *" + std::string(name) + "(const char *input) { return " + parse + "(input); }\n"
                   "const char *" + std::string(name) + "_error(void) { return last_error; }\n";
        };
        alias("yyparse");
        if (!generation.entrypoint.empty() && generation.entrypoint != parse && generation.entrypoint != "yyparse")
            alias(generation.entrypoint);
        return out + generation.grammar.epilogue;
    };

    if (!extensions.addAlgorithm("single_byte", std::move(singleByte)) ||
        !extensions.addLexer("ascii_casefold", [](au::Grammar&, sdk::Diagnostics&) {
            return R"(
static unsigned char fold_ascii(unsigned char ch) {
    return ch >= 'A' && ch <= 'Z' ? (unsigned char)(ch - 'A' + 'a') : ch;
}
static int match_byte(unsigned char actual, unsigned char expected) {
    return fold_ascii(actual) == fold_ascii(expected);
}
)";
        })) {
        throw std::runtime_error("could not register the custom example parser");
    }
}

bool hasDiagnostic(const au::Result& result, std::string_view code) {
    for (const auto& diagnostic : result.diagnostics)
        if (diagnostic.code == code) return true;
    return false;
}

bool verify(sdk::Registry& extensions) {
    au::Options check;
    check.check_only = true;
    const auto canonical = sdk::compile(canonicalGrammar, extensions, check);
    if (!canonical.ok() || canonical.analysis.disambiguator != "choose_tag" ||
        canonical.analysis.conflicts != 1 || !canonical.source.empty() ||
        hasDiagnostic(canonical, "unsupported-directive")) return false;
    check.disambiguator = "first";
    if (sdk::compile(canonicalGrammar, extensions, check).analysis.disambiguator != "first") return false;
    check.disambiguator.clear();

    const auto custom = sdk::compile(customGrammar, extensions, check);
    if (!custom.ok() || custom.analysis.algorithm != "single_byte" ||
        custom.analysis.states != 2 || !custom.source.empty()) return false;
    const auto requiresGenerator = sdk::compile("%start a\n%lexer ascii_casefold\na:'x';", extensions, check);
    if (requiresGenerator.ok() || !hasDiagnostic(requiresGenerator, "sdk-generator")) return false;

    check.algorithm = "single_byte";
    const auto wrongExpected = sdk::compile("%start a\n%expect 1\na:'x';", extensions, check);
    if (wrongExpected.ok() || !hasDiagnostic(wrongExpected, "conflict-count")) return false;
    check.algorithm.clear();
    const auto wrongScope = sdk::compile("%start a\n%tag\na:'x';", extensions, check);
    if (wrongScope.ok() || !hasDiagnostic(wrongScope, "directive-scope")) return false;
    const auto missingPass = sdk::compile("%start a\n%processor unknown\na:'x';", extensions, check);
    if (missingPass.ok() || !hasDiagnostic(missingPass, "sdk-selection")) return false;
    const auto legacy = au::compile("%start a\n%processor unknown\na:'x';", check);
    if (!legacy.ok() || !hasDiagnostic(legacy, "unsupported-directive")) return false;
    const auto alreadyScored = sdk::compile("%start a\n%disambiguator choose_tag\na:'x' %tag %priority 2;",
                                            extensions, check);
    if (alreadyScored.ok() || !hasDiagnostic(alreadyScored, "sdk-score")) return false;

    sdk::Algorithm countRules;
    countRules.analyze = [](const au::Grammar& grammar, const au::Analysis&, sdk::Diagnostics&) {
        return sdk::AlgorithmAnalysis{grammar.rules.size(), 0, {}};
    };
    if (!extensions.addAlgorithm("count_rules", std::move(countRules))) return false;
    const auto builtInOutput = sdk::compile("%start a\n%algo count_rules\na:'x';", extensions);
    if (!builtInOutput.ok() || builtInOutput.source.empty() || builtInOutput.analysis.states != 1) return false;
    const auto linkedRegex = sdk::compile("%start a\n%backend libglr\n%algo count_rules\na:/x*/;", extensions, check);
    if (linkedRegex.ok() || !hasDiagnostic(linkedRegex, "invalid-regex")) return false;

    if (!extensions.addProcessor("throwing", [](au::Grammar&, sdk::Diagnostics&) {
            throw std::runtime_error("deliberate processor failure");
        })) return false;
    const auto threw = sdk::compile("%start a\n%processor throwing\na:'x';", extensions, check);
    return !threw.ok() && hasDiagnostic(threw, "sdk-callback") &&
        !extensions.addAlgorithm("lr1", {}) && !extensions.addDirective("start", {});
}

} // namespace

int main(int argc, char** argv) {
    sdk::Registry extensions;
    addChecks(extensions);
    addCustomParser(extensions);

    if (argc == 1) {
        if (verify(extensions)) return 0;
        std::cerr << "Aurocks SDK examples failed verification\n";
        return 1;
    }
    const std::string_view mode = argv[1];
    if (argc != 2 || (mode != "canonical" && mode != "custom")) {
        std::cerr << "usage: aurocks_sdk_example [canonical|custom]\n";
        return 2;
    }
    const auto result = sdk::compile(mode == "canonical" ? canonicalGrammar : customGrammar, extensions);
    for (const auto& diagnostic : result.diagnostics)
        std::cerr << diagnostic.location.line << ':' << diagnostic.location.column << ' '
                  << diagnostic.message << '\n';
    if (!result.ok()) return 1;
    std::cout << result.source;
    return !std::cout;
}
