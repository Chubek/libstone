#include "Retarget.hpp"

#include "EmitterRegex.hpp"
#include "LRGrammar.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <sstream>

namespace aurocks::detail {
namespace {

template <typename Range>
void numbers(std::ostream& out, std::string_view name, const Range& values) {
    out << "m4_define(@@AUROCK_" << name << "@@,@@";
    const char* separator = "";
    for (const auto value : values) {
        out << separator << +value;
        separator = ",";
    }
    if (values.empty())
        out << '0'; // A storage slot for profiles that cannot declare empty arrays.
    out << "@@)m4_dnl\n";
}

void number(std::ostream& out, std::string_view name, std::size_t value) {
    numbers(out, name, std::array{value});
}

void bytes(std::ostream& out, std::string_view name, std::string_view text) {
    numbers(out, name, std::vector<unsigned char>(text.begin(), text.end()));
}

bool hasCode(std::string_view text) {
    return text.find_first_not_of(" \t\r\n\f\v") != std::string_view::npos;
}

std::string_view tableRestriction(const Grammar& grammar, const Analysis& analysis) {
    if (hasCode(grammar.prologue) || hasCode(grammar.epilogue) ||
        std::any_of(grammar.rules.begin(), grammar.rules.end(),
                    [](const Rule& rule) { return hasCode(rule.action); }))
        return "this callback profile requires a grammar without inline C code";
    if (!grammar.faults.empty())
        return "this callback profile does not implement %fault";
    if (analysis.disambiguator != "first" ||
        std::any_of(grammar.rules.begin(), grammar.rules.end(), [](const Rule& rule) {
            return std::any_of(rule.directives.begin(), rule.directives.end(), [](const Directive& directive) {
                return directive.name == "prefer" || directive.name == "avoid" ||
                       directive.name == "priority" || directive.name == "dprec";
            });
        }))
        return "this callback profile does not implement disambiguation annotations or policies";
    if ((analysis.backend != "portable" && analysis.backend != "liblr") ||
        (analysis.algorithm != "earley" && analysis.algorithm != "lr1" &&
         analysis.algorithm != "lalr1" && analysis.algorithm != "slr1"))
        return "this callback profile requires portable or liblr grammar analysis";
    return {};
}

// The callback profiles consume a sparse byte DFA. Build it from the
// canonical Thompson program so character classes and repetition have the
// same meaning as in a native portable grammar.
struct DfaTables {
    std::vector<int> starts, accept, edgeOffset, edgeCount, edgeByte, edgeNext;
    std::size_t work = 0;

    void charge(std::size_t units = 1) {
        work += units;
        if (work > 16 * 1024 * 1024)
            throw std::runtime_error("callback DFA work limit exceeded");
    }

    void add(const portable::RegexProgram& nfa, int start) {
        std::map<std::vector<int>, int> ids;
        std::vector<std::vector<int>> states;
        std::vector<unsigned> seen(nfa.states.size());
        unsigned generation = 0;
        const auto closure = [&](std::vector<int> pending) {
            ++generation;
            std::vector<int> result;
            while (!pending.empty()) {
                charge();
                const int id = pending.back();
                pending.pop_back();
                if (seen[id] == generation)
                    continue;
                seen[id] = generation;
                const auto& state = nfa.states[id];
                switch (state.kind) {
                case portable::RegexState::match:
                case portable::RegexState::bytes:
                    result.push_back(id);
                    break;
                case portable::RegexState::split:
                    pending.push_back(state.next);
                    pending.push_back(state.other);
                    break;
                default:
                    throw std::runtime_error("this callback profile does not support regex anchors or word boundaries");
                }
            }
            std::sort(result.begin(), result.end());
            return result;
        };
        const auto base = static_cast<int>(accept.size());
        const auto intern = [&](std::vector<int> state) {
            const auto [it, fresh] = ids.try_emplace(state, base + static_cast<int>(states.size()));
            if (fresh) {
                if (it->second >= 8192)
                    throw std::runtime_error("callback DFA state limit exceeded");
                states.push_back(std::move(state));
            }
            return it->second;
        };
        starts.push_back(intern(closure({start})));
        for (std::size_t index = 0; index < states.size(); ++index) {
            const auto& state = states[index];
            accept.push_back(!state.empty() && state.front() == 0);
            edgeOffset.push_back(static_cast<int>(edgeByte.size()));
            std::array<std::vector<int>, 256> targets;
            for (const int id : state) {
                if (id == 0)
                    continue;
                const auto& instruction = nfa.states[id];
                const auto& set = nfa.sets[instruction.other];
                charge(set.size());
                for (std::size_t byte = 0; byte < set.size(); ++byte) {
                    if (set.test(byte))
                        targets[byte].push_back(instruction.next);
                }
            }
            for (std::size_t byte = 0; byte < targets.size(); ++byte) {
                if (!targets[byte].empty()) {
                    edgeByte.push_back(static_cast<int>(byte));
                    edgeNext.push_back(intern(closure(std::move(targets[byte]))));
                }
            }
            edgeCount.push_back(static_cast<int>(edgeByte.size()) - edgeOffset.back());
        }
    }
};

struct TextTable {
    std::vector<std::size_t> offsets{0};
    std::string text;

    void add(std::string_view entry) {
        text += entry;
        offsets.push_back(text.size());
    }
};

void emitTables(std::ostream& out, const Grammar& grammar, const Analysis& analysis) {
    auto adapted = toLiblr(grammar);
    std::vector<std::size_t> ntIds(adapted.symbols().size());
    std::vector<lr::Symbol> nonterminals, terminals;
    TextTable names, patterns, nonterminalNames;
    std::vector<int> nfaStarts, ignored;
    portable::RegexProgram nfa;
    for (lr::Symbol symbol = 0; symbol < adapted.symbols().size(); ++symbol) {
        if (symbol == adapted.eof())
            continue;
        const auto& definition = adapted.symbols()[symbol];
        const std::string_view name = definition.name;
        if (!definition.terminal) {
            ntIds[symbol] = nonterminals.size();
            nonterminals.push_back(symbol);
            nonterminalNames.add(name.substr(NonterminalPrefix.size()));
            continue;
        }
        const bool regex = name.starts_with(RegexPrefix);
        const auto text = name.substr(regex ? RegexPrefix.size() : LiteralPrefix.size());
        terminals.push_back(symbol);
        names.add(text);
        patterns.add(text);
        ignored.push_back(0);
        if (regex) {
            nfaStarts.push_back(nfa.add(text));
        } else {
            // Fixed-width hex escapes keep every byte literal, including
            // regex metacharacters and non-ASCII bytes.
            std::string expression;
            constexpr std::string_view hex = "0123456789abcdef";
            for (const unsigned char byte : text) {
                expression += "\\x";
                expression += hex[byte >> 4];
                expression += hex[byte & 15];
            }
            nfaStarts.push_back(nfa.add(expression));
        }
    }
    const auto start = ntIds.at(adapted.start());
    std::vector<std::size_t> ruleLhs{start}, ruleLen{1};
    std::size_t maxRhs = 1;
    for (const auto& rule : adapted.productions()) {
        maxRhs = std::max(maxRhs, rule.rhs.size());
        ruleLhs.push_back(ntIds.at(rule.lhs));
        ruleLen.push_back(rule.rhs.size());
    }
    if (grammar.skip) {
        terminals.push_back(adapted.terminal("layout:" + *grammar.skip));
        names.add("%skip");
        patterns.add(*grammar.skip);
        ignored.push_back(1);
        nfaStarts.push_back(nfa.add(*grammar.skip));
    }
    DfaTables dfa;
    for (std::size_t i = 0; i < nfaStarts.size(); ++i) {
        const auto entry = nfaStarts[i];
        dfa.add(nfa, entry);
        if (!ignored[i] && dfa.accept[dfa.starts.back()])
            throw std::runtime_error("this callback profile requires nonempty terminal matches");
    }

    const auto table = lr::generateLRTable(adapted, lrMode(analysis.algorithm));
    if (table.stateCount() > 4194304 / (terminals.size() + nonterminals.size() + 1))
        throw std::runtime_error("callback LR table size limit exceeded");
    const auto termCount = terminals.size();
    terminals.push_back(adapted.eof());
    std::vector<std::size_t> actionOffsets{0}, actionCounts, actions;
    std::vector<int> gotos;
    std::size_t acceptState = 0;
    for (std::size_t state = 0; state < table.stateCount(); ++state) {
        for (const auto terminal : terminals) {
            const auto& cell = table.actions(state, terminal);
            for (const auto& action : cell) {
                switch (action.kind) {
                case lr::LRActionKind::shift:
                    actions.insert(actions.end(), {1, action.target});
                    break;
                case lr::LRActionKind::reduce:
                    actions.insert(actions.end(), {2, action.target + 1});
                    break;
                case lr::LRActionKind::accept:
                    actions.insert(actions.end(), {3, 0});
                    acceptState = state;
                    break;
                }
            }
            if (actions.size() > 4194304)
                throw std::runtime_error("callback LR action table size limit exceeded");
            actionCounts.push_back(cell.size());
            actionOffsets.push_back(actions.size() / 2);
        }
        for (const auto nt : nonterminals) {
            const auto target = table.goTo(state, nt);
            gotos.push_back(target ? static_cast<int>(*target) : -1);
        }
    }
    number(out, "TERM_COUNT", termCount);
    number(out, "NT_COUNT", nonterminals.size());
    number(out, "STATE_COUNT", table.stateCount());
    number(out, "RULE_COUNT", ruleLhs.size());
    number(out, "START_NT", start);
    number(out, "ACCEPT_STATE", acceptState);
    number(out, "MAX_RHS", maxRhs);
    number(out, "DFA_NSTATES", dfa.accept.size());
    number(out, "DFA_NEDGES", dfa.edgeByte.size());
    number(out, "ACTION_DATA_COUNT", actions.size());
    number(out, "GOTO_COUNT", gotos.size());
    number(out, "NAME_LEN", grammar.start.size());
    bytes(out, "NAME_BYTES", grammar.start);
    numbers(out, "NT_NAME_OFF", nonterminalNames.offsets);
    bytes(out, "NT_NAME_BYTES", nonterminalNames.text);
    numbers(out, "TERM_NAME_OFF", names.offsets);
    bytes(out, "TERM_NAME_BYTES", names.text);
    numbers(out, "PATTERN_OFF", patterns.offsets);
    bytes(out, "PATTERN_BYTES", patterns.text);
    numbers(out, "TERM_IGNORE", ignored);
    numbers(out, "DFA_START", dfa.starts);
    numbers(out, "DFA_ACCEPT", dfa.accept);
    numbers(out, "DFA_EDGE_OFF", dfa.edgeOffset);
    numbers(out, "DFA_EDGE_COUNT", dfa.edgeCount);
    numbers(out, "DFA_EDGE_BYTE", dfa.edgeByte);
    numbers(out, "DFA_EDGE_NEXT", dfa.edgeNext);
    numbers(out, "RULE_LHS", ruleLhs);
    numbers(out, "RULE_LEN", ruleLen);
    numbers(out, "ACTION_OFF", actionOffsets);
    numbers(out, "ACTION_COUNT", actionCounts);
    numbers(out, "ACTION_DATA", actions);
    numbers(out, "GOTO", gotos);
}

void divertNativeSource(std::ostream& out, std::string_view source) {
    std::string open = "<@aurocks-open@>", close = "<@aurocks-close@>";
    for (std::size_t n = 1; source.find(open) != source.npos || source.find(close) != source.npos; ++n) {
        open = "<@aurocks-open-" + std::to_string(n) + "@>";
        close = "<@aurocks-close-" + std::to_string(n) + "@>";
    }
    // Undiverting copies bytes directly, so C fragments are never
    // rescanned as macros. The fill and cleanup are private to the data.
    out << "m4_divert(731)m4_dnl\n"
        << "m4_changequote(@@" << open << "@@,@@" << close << "@@)m4_dnl\n"
        << open << source << close << "m4_dnl\n"
        << "m4_changequote(" << open << "@@" << close << ',' << open << "@@" << close << ")m4_dnl\n"
        << "m4_divert(0)m4_dnl\n";
}

} // namespace

std::string emitM4(const Grammar& grammar, const Analysis& analysis, std::string_view entrypoint,
                   std::vector<Diagnostic>& diagnostics) {
    const auto source = emit(grammar, analysis, entrypoint, diagnostics);
    if (source.empty())
        return {};
    std::ostringstream out;
    out << "m4_dnl Generated by Aurocks. Read a profile first with GNU m4 -P.\n";
    number(out, "FORMAT_VERSION", 1);
    std::string restriction(entrypoint.empty() ? tableRestriction(grammar, analysis)
                                                : "named C entrypoints require the C profile");
    if (restriction.empty()) {
        try {
            emitTables(out, grammar, analysis);
        } catch (const std::runtime_error& exception) {
            restriction = exception.what();
        }
    }
    if (!restriction.empty())
        out << "m4_define(@@AUROCK_TABLE_ERROR@@,@@aurocks: " << restriction << "@@)m4_dnl\n";
    divertNativeSource(out, source);
    // Unlike the profile's symmetric @@ delimiters, this pair permits
    // nested quoting of the conditional diagnostic branches.
    out << R"m4(m4_changequote(@@<[[@@,@@]]>@@)m4_dnl
m4_ifdef(<[[AUROCK_CALLBACK_PROFILE]]>,<[[m4_ifdef(<[[AUROCK_TABLE_ERROR]]>,<[[m4_errprint(m4_defn(<[[AUROCK_TABLE_ERROR]]>)<[[
]]>)m4_m4exit(1)]]>)]]>)m4_dnl
m4_ifdef(<[[AUROCK_EMIT]]>,<[[]]>,<[[m4_errprint(<[[aurocks: profile must define AUROCK_EMIT
]]>)m4_m4exit(1)]]>)m4_dnl
m4_changequote(<[[@@]]>,<[[@@]]>)m4_dnl
AUROCK_EMIT()@@@@m4_dnl
m4_divert(-1)m4_undivert(731)m4_divert(0)m4_dnl
)m4";
    return out.str();
}

} // namespace aurocks::detail
