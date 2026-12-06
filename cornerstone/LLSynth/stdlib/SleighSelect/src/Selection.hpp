// Internal interface for the SleighSelect rule engine.
//
// Two layers sit behind the C ABI:
//   * Burs.cpp owns the S-expression rule/tree front end, macro rewriting, the
//     bottom-up dynamic program, and emission.  It has no SLEIGH dependency.
//   * Selection.cpp owns the SLEIGH-dependent rule derivation and the C ABI.
#ifndef LLSYNTH_SLEIGHSELECT_SELECTION_HPP
#define LLSYNTH_SLEIGHSELECT_SELECTION_HPP

#include "Json.hpp"
#include "Sexpr.hpp"

#include "SleighAst.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace sleighsel {

struct Rule {
    std::string name;
    NodePtr pattern;                 // match pattern as written
    NodePtr emit;                    // one instruction, or (seq INST ...)
    std::string assembly;            // "{var}" template; empty means synthesized
    std::vector<NodePtr> where;      // predicate forms, ANDed
    long long cost = 1;
    std::size_t order = 0;           // source order for tie-breaking
    std::string table;               // optional SLEIGH table name
    std::string destinationVar;      // placeholder that receives `assign` result
    bool lenientPlaceholders = false; // unbound placeholders render as their name
    bool derived = false;            // produced by deriveRules
    long long encodingBits = 0;      // 0 when unknown
};

struct Macro {
    std::string name;
    NodePtr pattern;
    NodePtr replacement;
};

struct SelectionOptions {
    int macroLimit = 64;      // rewrites per tree path
    int macroDepth = 512;     // recursive expansion depth
    std::size_t maxRules = 100000;
};

struct RuleSet {
    std::vector<Rule> rules;
    std::vector<Macro> macros;
    SelectionOptions options;
};

struct EmitEntry {
    std::string rule;
    std::string constructor;
    std::string assembly;
    std::string table;
    std::string pattern;
    long long cost = 0;
};

struct SelectionResult {
    long long cost = 0;
    std::string tree;            // trimmed input text
    std::string expanded;        // canonical tree after macro rewriting
    std::string destination;     // `assign` destination, when present
    std::vector<EmitEntry> instructions;
    std::string emitted;         // newline-joined assembly
    std::size_t macroRewrites = 0;
    std::vector<std::string> macroNotes;
};

// Parse zero or more `(rules ...)`, `(rule ...)`, `(macros ...)`,
// `(macro ...)`, and `(options ...)` forms.
bool parseRuleSet(const std::string &text, RuleSet &out, std::string &error);

// Apply macros, cover the tree with the cheapest rule tiles, and emit the
// selected instruction sequence.  `treeText` is echoed in the output.
bool selectTree(const NodePtr &tree, const std::string &treeText,
                const RuleSet &ruleSet, SelectionResult &out,
                std::string &error);

// Serialize a successful selection.
JsonValue selectionJson(const SelectionResult &result);

struct DerivedRuleSet {
    std::vector<Rule> rules;
    struct Skipped {
        std::string constructor;
        std::string mnemonic;
        std::string reason;
    };
    std::vector<Skipped> skipped;
    std::size_t constructors = 0;
    std::string file;
};

// Build candidate selection rules from constructor p-code.
void deriveRules(const sleigh::Spec &spec, DerivedRuleSet &out);

JsonValue derivedRulesJson(const DerivedRuleSet &derived);

} // namespace sleighsel

#endif // LLSYNTH_SLEIGHSELECT_SELECTION_HPP
