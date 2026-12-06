#include "liblr/ALLStar.hpp"
#include "liblr/ATN.hpp"
#include "liblr/AdaptiveLookahead.hpp"
#include "liblr/ContextFreeGrammar.hpp"
#include "liblr/GeneralMemoize.hpp"
#include "liblr/GLL.hpp"
#include "liblr/GLR.hpp"
#include "liblr/LLFunctionDriven.hpp"
#include "liblr/LLTableDriven.hpp"
#include "liblr/PEG.hpp"
#include "liblr/ParserCombinator.hpp"
#include "liblr/RecursiveDescent.hpp"
#include "liblr/RegularGrammar.hpp"

#include <algorithm>
#include <cstddef>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace firestone::lr;

#define CHECK(...) do { \
    if (!(__VA_ARGS__)) throw std::runtime_error("lr_top_down.cpp:" + std::to_string(__LINE__) \
        + ": " #__VA_ARGS__); \
} while (false)

template<class Exception = std::invalid_argument, class Function>
void expectError(Function test, const std::string& text) {
    try {
        test();
    } catch (const Exception& error) {
        CHECK(std::string(error.what()).find(text) != std::string::npos);
        return;
    }
    throw std::runtime_error("expected exception containing: " + text);
}

void checkTree(const Grammar& grammar, const std::vector<Symbol>& tokens, const ParseNode& root) {
    CHECK(root.symbol == grammar.start());
    CHECK(root.begin == 0 && root.end == tokens.size());
    std::vector<const ParseNode*> work{&root};
    while (!work.empty()) {
        const auto& node = *work.back();
        work.pop_back();
        CHECK(node.symbol < grammar.symbols().size());
        CHECK(node.begin <= node.end && node.end <= tokens.size());
        if (grammar.symbols()[node.symbol].terminal) {
            CHECK(node.children.empty());
            CHECK(node.end > node.begin && node.end - node.begin == 1);
            CHECK(tokens[node.begin] == node.symbol);
            continue;
        }
        std::vector<Symbol> body;
        auto offset = node.begin;
        for (const auto& child : node.children) {
            CHECK(child.begin == offset);
            offset = child.end;
            body.push_back(child.symbol);
            work.push_back(&child);
        }
        CHECK(offset == node.end);
        CHECK(std::any_of(grammar.productions().begin(), grammar.productions().end(),
            [&](const Production& rule) { return rule.lhs == node.symbol && rule.rhs == body; }));
    }
}

struct Parentheses {
    Grammar grammar;
    Symbol open = grammar.terminal("(");
    Symbol close = grammar.terminal(")");
    Symbol start = grammar.nonterminal("S");

    Parentheses() {
        grammar.setStart(start);
        grammar.addProduction(start, {open, start, close, start});
        grammar.addProduction(start, {});
    }
};

void testLL() {
    const Parentheses g;
    const LLTable table(g.grammar);
    CHECK(table.isLL1());
    CHECK(table.nullable(g.start) && !table.nullable(g.open));
    CHECK(table.first(g.start).count(g.open) == 1);
    CHECK(table.first(g.start).count(g.grammar.eof()) == 0);
    CHECK(table.follow(g.start).count(g.close) == 1);
    CHECK(table.follow(g.start).count(g.grammar.eof()) == 1);
    CHECK(table.lookup(g.start, g.open) == 0);
    CHECK(table.lookup(g.start, g.close) == 1);
    CHECK(table.lookup(g.start, g.grammar.eof()) == 1);

    const LLTableDriven tableParser(table);
    const LLFunctionDriven original(table);
    const auto functionParser = original; // closures do not borrow another parser's state
    for (const std::vector<Symbol>& tokens :
         {std::vector<Symbol>{}, {g.open, g.open, g.close, g.close, g.open, g.close}}) {
        const auto fromTable = tableParser.parse(tokens);
        const auto fromFunctions = functionParser.parse(tokens);
        CHECK(fromTable && fromFunctions);
        checkTree(g.grammar, tokens, *fromTable);
        checkTree(g.grammar, tokens, *fromFunctions);
        if (!tokens.empty()) CHECK(fromTable->children[3].begin == 4);
    }
    for (const std::vector<Symbol>& tokens :
         {std::vector<Symbol>{g.open}, {g.close}, {g.open, g.close, g.close}}) {
        CHECK(!tableParser.parse(tokens));
        CHECK(!functionParser.parse(tokens));
    }

    Grammar grammar;
    const auto token = grammar.terminal("x");
    const auto start = grammar.nonterminal("Start");
    const auto rule = grammar.nonterminal("Rule");
    grammar.setStart(start);
    grammar.addProduction(start, {rule, token});
    grammar.addProduction(rule, {token});
    grammar.addProduction(rule, {});
    grammar.addProduction(rule, {token, token});
    const LLTable conflicts(grammar);
    CHECK(!conflicts.isLL1() && conflicts.leftRecursion().empty());
    CHECK(conflicts.conflicts().size() == 1);
    CHECK(conflicts.conflicts()[0].nonterminal == rule && conflicts.conflicts()[0].lookahead == token);
    CHECK(conflicts.conflicts()[0].productions == std::vector<std::size_t>({1, 2, 3}));
    CHECK(!conflicts.lookup(rule, token));
    expectError([&] { (void)LLTableDriven(conflicts); }, "conflict for Rule on x");
    expectError([&] { (void)LLFunctionDriven(conflicts); }, "productions 1 2 3");

    Grammar cycle;
    const auto a = cycle.nonterminal("A");
    const auto b = cycle.nonterminal("B");
    const auto epsilon = cycle.nonterminal("Empty");
    cycle.setStart(a);
    cycle.addProduction(a, {epsilon, b});
    cycle.addProduction(b, {a});
    cycle.addProduction(epsilon, {});
    const LLTable left(cycle);
    CHECK(left.conflicts().empty());
    CHECK(left.leftRecursion() == std::vector<Symbol>({a, b, a}));
    expectError([&] { (void)LLTableDriven(left); }, "left recursion: A -> B -> A");
    expectError([&] { (void)LLFunctionDriven(left); }, "left recursion");
}

void testALLStar() {
    // Section 3.1 of Adaptive LL(*) Parsing: the same "b a" lookahead
    // chooses different alternatives of A in the two calling rules.
    const auto context = readEBNF(R"(
        S = 'x' B | 'y' C;
        B = A 'a';
        C = A 'b' 'a';
        A = 'b' | ;
    )");
    const auto x = *context.findTerminal("x");
    const auto y = *context.findTerminal("y");
    const auto a = *context.findTerminal("a");
    const auto b = *context.findTerminal("b");
    const ALLStar contextual(context);
    for (const auto caller : {x, y, x, y}) {
        const std::vector<Symbol> tokens{caller, b, a};
        const auto tree = contextual.parse(tokens);
        CHECK(tree);
        checkTree(context, tokens, *tree);
        CHECK(tree->children[1].children[0].end == (caller == x ? 2 : 1));
    }
    CHECK(contextual.accepts({x, a}));
    CHECK(contextual.accepts({y, b, b, a}));
    CHECK(!contextual.accepts({x, b, b, a}));
    CHECK(!contextual.accepts({y, a}));
    const auto copy = contextual;
    copy.clearCache();
    CHECK(contextual.accepts({x, b, a}));
    CHECK(copy.accepts({y, b, a}));

    // Figure 8: the alternatives can share an arbitrarily long prefix.
    const auto shared = readEBNF(R"(
        S = A 'c' | A 'd';
        A = 'a' A | 'b';
    )");
    const auto repeat = *shared.findTerminal("a");
    const auto stop = *shared.findTerminal("b");
    const auto c = *shared.findTerminal("c");
    const auto d = *shared.findTerminal("d");
    const ALLStar adaptive(shared);
    std::vector<Symbol> tokens(128, repeat);
    tokens.push_back(stop);
    CHECK(!adaptive.accepts(tokens));
    tokens.push_back(c);
    CHECK(adaptive.accepts(tokens));
    tokens.back() = d;
    const auto tree = adaptive.parse(tokens);
    CHECK(tree);
    checkTree(shared, tokens, *tree);

    // Two alternatives can converge on the same accepting state while
    // a third is still viable with additional lookahead.
    const auto overlap = readEBNF("S = A | B | 'a' 'b'; A = 'a'; B = 'a';");
    const auto first = *overlap.findTerminal("a");
    const auto second = *overlap.findTerminal("b");
    const ALLStar ordered(overlap);
    CHECK(ordered.accepts({first, second}));
    const auto ambiguous = ordered.parse({first});
    CHECK(ambiguous && ambiguous->children[0].symbol == overlap.findNonterminal("A"));
    CHECK(!ordered.accepts({first, second, first}));
    expectError([&] { (void)ordered.parse({overlap.eof()}); }, "invalid input");
    const auto leftRecursive = readEBNF("S = Empty S 'a' | 'b'; Empty = ;");
    expectError([&] { (void)ALLStar(leftRecursive); }, "left recursion");
}

void testMemoTable() {
    const auto collision = [](int) { return std::size_t{0}; };
    MemoTable<int, std::optional<Symbol>, decltype(collision)> memo(2, collision);
    CHECK(memo.find(1) == nullptr);
    memo.remember(1, std::nullopt);
    const auto* failed = memo.find(1);
    CHECK(failed && !failed->has_value());
    memo.remember(2, Symbol{20});
    const auto* matched = memo.find(2);
    CHECK(matched && *matched == Symbol{20});
    memo.remember(1, Symbol{10});
    CHECK(memo.find(1) && *memo.find(1) == Symbol{10});
    memo.remember(3, Symbol{30});
    CHECK(memo.size() == 2 && memo.find(1) == nullptr);
    CHECK(memo.find(2) == matched && memo.find(3) && *memo.find(3) == Symbol{30});
    memo.clear();
    CHECK(memo.size() == 0 && memo.find(2) == nullptr);

    MemoTable<int, Symbol> disabled(0);
    disabled.remember(1, Symbol{10});
    CHECK(disabled.size() == 0 && disabled.find(1) == nullptr);
}

void testAdaptiveLookahead() {
    const AdaptiveLookahead lookahead(readEBNF("S = 'x' A 'a' | 'y' A 'b' 'a'; A = 'b' | ;"));
    const auto& grammar = lookahead.grammar();
    const auto x = *grammar.findTerminal("x");
    const auto y = *grammar.findTerminal("y");
    const auto a = *grammar.findTerminal("a");
    const auto b = *grammar.findTerminal("b");
    const auto rule = *grammar.findNonterminal("A");
    const auto& atn = lookahead.atn();
    const auto continuation = [&](std::size_t production) {
        const auto call = atn.states()[atn.productionEntry(production)].front().target;
        return atn.states()[call].front().target;
    };
    const auto afterX = continuation(0);
    const auto afterY = continuation(1);

    for (const std::size_t capacity : {0, 8}) {
        auto decision = lookahead.session({x, b, a}, capacity);
        CHECK(decision.predict(grammar.start()) == 0);
        // Same input, rule, and token offset; only the caller changes.
        CHECK(decision.predict(rule, 1, {afterX}) == 2);
        CHECK(decision.predict(rule, 1, {afterY}) == 3);
        CHECK(!decision.predict(rule, 1));
        CHECK(!decision.predict(rule, 1));
        CHECK(decision.predict(rule, 1, {afterX}) == 2);

        auto otherInput = lookahead.session({y, b, a}, capacity);
        CHECK(otherInput.predict(grammar.start()) == 1);
        expectError<std::out_of_range>([&] { (void)decision.predict(rule, 4); }, "outside input");
    }
    expectError([&] { (void)lookahead.session({grammar.eof()}); }, "invalid input");

    const AdaptiveLookahead shared(readEBNF("S = A 'c' | A 'd'; A = 'a' A | 'b';"));
    const auto& sharedGrammar = shared.grammar();
    std::vector<Symbol> tokens(128, *sharedGrammar.findTerminal("a"));
    tokens.push_back(*sharedGrammar.findTerminal("b"));
    tokens.push_back(*sharedGrammar.findTerminal("d"));
    CHECK(shared.session(std::move(tokens)).predict(sharedGrammar.start()) == 1);

    const AdaptiveLookahead cyclic(readEBNF("S = S | ;"));
    CHECK(cyclic.session({}).predict(cyclic.grammar().start()) == 0);
}

void testDeepPredictiveRejection() {
    const auto grammar = readEBNF("S = 'a' S | 'b';");
    const auto a = *grammar.findTerminal("a");
    const auto b = *grammar.findTerminal("b");
    // The parsers can descend without a limit on the call stack. Failing at
    // EOF must not recursively destroy a partial tree that deep.
    const std::vector<Symbol> tokens(200000, a);
    const LLTableDriven table(grammar);
    const LLFunctionDriven functions(grammar);
    const ALLStar adaptive(grammar);
    CHECK(!table.parse(tokens));
    CHECK(!functions.parse(tokens));
    CHECK(!adaptive.parse(tokens));
    const auto failure = table.parseWithDiagnostics(tokens);
    const auto* error = std::get_if<LLSyntaxError>(&failure);
    CHECK(error && error->position == tokens.size() && error->found == grammar.eof());
    CHECK(error->expected == std::vector<Symbol>({a, b}));
}

void testGrammarViews() {
    const ContextFreeGrammar grammar = readEBNF("S = 'a' S 'a' | | 'a' S 'a';");
    const auto a = *grammar.findTerminal("a");
    const auto tree = grammarTree(grammar);
    CHECK(tree.node.kind == GrammarNodeKind::grammar && tree.node.symbol == grammar.start());
    const auto& alternatives = tree.children.at(0).children;
    CHECK(alternatives.size() == 3 && alternatives[1].children.empty());
    CHECK(alternatives[0].node.production == 0 && alternatives[2].node.production == 2);
    CHECK(alternatives[0].children[1].node.kind == GrammarNodeKind::reference);
    CHECK(alternatives[0].children[1].children.empty());
    std::size_t occurrences = 0;
    tree.visit([&](const GrammarTree&) { ++occurrences; });
    CHECK(occurrences == 11);

    const auto dag = grammarDAG(grammar);
    const auto rule = dag.node(dag.root()).children.at(0);
    const auto& branches = dag.node(rule).children;
    CHECK(branches[0] != branches[2] && dag.node(branches[1]).children.empty());
    const auto& rhs = dag.node(branches[0]).children;
    CHECK(rhs.size() == 3 && rhs[0] == rhs[2] && dag.node(rhs[0]).node.symbol == a);
    CHECK(rhs == dag.node(branches[2]).children);
    std::vector<GrammarDAG::NodeId> visited;
    dag.visit([&](auto id, const GrammarDAG::Node&) { visited.push_back(id); });
    CHECK(visited.size() == 7 && visited.front() == dag.root());
    CHECK(std::count(visited.begin(), visited.end(), rhs[0]) == 1);
    const auto parsed = ATN(grammar).parse({a, a});
    CHECK(parsed);
    std::vector<Symbol> derivation;
    visitParseTree(*parsed, [&](const ParseNode& node) { derivation.push_back(node.symbol); });
    CHECK(derivation == std::vector<Symbol>({grammar.start(), a, grammar.start(), a}));

    RegularGrammar regular;
    const auto root = regular.nonterminal("S");
    const auto token = regular.terminal("a");
    regular.setStart(root);
    regular.addProduction(root, {token, root});
    regular.addProduction(root, {});
    expectError([&] { (void)regular.addProduction(root, {root, token}); }, "orientation");
    expectError([&] { (void)regular.addProduction(root, {root, root}); }, "orientation");
    CHECK(regular.productions().size() == 2);
    CHECK(grammarTree(regular).children.size() == 1);
    CHECK(grammarDAG(regular).nodes().size() == 6);
    CHECK(LLTableDriven(regular.grammar()).accepts({token, token}));

    const auto left = readEBNF("S = S 'a' | ;");
    expectError([&] { (void)RegularGrammar(left); }, "orientation");
    const RegularGrammar leftLinear(left, RegularGrammar::Orientation::LeftLinear);
    CHECK(ATN(leftLinear.grammar()).accepts({*leftLinear.findTerminal("a")}));
    expectError([&] { (void)RegularGrammar(grammar); }, "orientation");
}

void testRecursiveDescent() {
    const Parentheses g;
    const std::vector<Symbol> tokens{g.open, g.open, g.close, g.close};
    RecursiveDescent cursor(g.grammar, tokens);
    CHECK(cursor.peek(1) == g.open);
    CHECK(!cursor.peek(std::numeric_limits<std::size_t>::max()));
    CHECK(!cursor.attempt([&](auto& p) { return p.consume(g.open) && p.consume(g.close); }));
    CHECK(cursor.position() == 0);
    expectError<std::runtime_error>([&] {
        cursor.attempt([](auto& p) -> bool {
            p.take();
            throw std::runtime_error("test");
        });
    }, "test");
    CHECK(cursor.position() == 0);

    auto parse = [&](auto& self) -> bool {
        return cursor.rule(g.start, [&](auto& p) {
            if (!p.consume(g.open)) return true;
            return self(self) && p.consume(g.close);
        });
    };
    CHECK(parse(parse) && cursor.atEnd());
    CHECK(!cursor.take());
    cursor.restore(0);
    expectError([&] {
        cursor.rule(g.start, [&](auto& p) {
            return p.rule(g.open, [&](auto& q) {
                return q.rule(g.start, [](auto&) { return true; });
            });
        });
    }, "left recursion");
    CHECK(cursor.position() == 0 && parse(parse));
    expectError<std::out_of_range>([&] { cursor.restore(99); }, "outside input");
}

template<class Parser>
void checkGeneralized(const Parser& parser, const std::vector<Symbol>& tokens, bool accepted) {
    CHECK(parser.accepts(tokens) == accepted);
    const auto tree = parser.parse(tokens);
    CHECK(static_cast<bool>(tree) == accepted);
    if (tree) checkTree(parser.grammar(), tokens, *tree);
}

void testGeneralized() {
    Grammar grammar;
    const auto x = grammar.terminal("x");
    const auto y = grammar.terminal("y");
    const auto start = grammar.nonterminal("S");
    const auto a = grammar.nonterminal("A");
    grammar.setStart(start);
    grammar.addProduction(start, {a, y});
    grammar.addProduction(a, {a, a});  // ambiguous, and can recurse without progress
    grammar.addProduction(a, {start, x}); // indirect recursion
    grammar.addProduction(a, {x});
    grammar.addProduction(a, {});

    const GLL gll(grammar);
    const ATN atn(grammar);
    CHECK(!atn.entry(x));
    CHECK(atn.entry(start) && atn.entry(a));
    const auto& branches = atn.states()[*atn.entry(start)];
    CHECK(branches.size() == 1 && branches.front().kind == ATN::ArcKind::epsilon);
    const auto& call = atn.states()[branches.front().target].front();
    CHECK(call.kind == ATN::ArcKind::call && call.symbol == a);
    const auto& match = atn.states()[call.target].front();
    CHECK(match.kind == ATN::ArcKind::match && match.symbol == y);
    CHECK(atn.states()[match.target].front().kind == ATN::ArcKind::return_);

    for (const std::vector<Symbol>& tokens :
         {std::vector<Symbol>{y}, {x, x, x, y}, {y, x, y}, {y, x, y, x, y}}) {
        checkGeneralized(gll, tokens, true);
        checkGeneralized(atn, tokens, true);
    }
    for (const std::vector<Symbol>& tokens :
         {std::vector<Symbol>{}, {x}, {y, y}, {y, x, y, x}}) {
        checkGeneralized(gll, tokens, false);
        checkGeneralized(atn, tokens, false);
    }

    Grammar replay;
    const auto root = replay.nonterminal("Root");
    const auto empty = replay.nonterminal("Empty");
    replay.setStart(root);
    replay.addProduction(root, {empty, empty, empty});
    replay.addProduction(empty, {empty});
    replay.addProduction(empty, {});
    // Later callers at the same offset must see already recorded returns.
    checkGeneralized(GLL(replay), {}, true);
    checkGeneralized(ATN(replay), {}, true);

    Grammar unproductive;
    const auto cycle = unproductive.nonterminal("Cycle");
    unproductive.setStart(cycle);
    unproductive.addProduction(cycle, {cycle});
    checkGeneralized(GLL(unproductive), {}, false);
    checkGeneralized(ATN(unproductive), {}, false);
}

// Independent bottom-up closure oracle for short inputs. It does not use
// parser descriptors, lookahead, or transition networks.
bool cfgAccepts(const Grammar& grammar, const std::vector<Symbol>& tokens) {
    const auto n = tokens.size() + 1;
    std::vector<std::vector<bool>> spans(grammar.symbols().size(), std::vector<bool>(n * n));
    for (std::size_t i = 0; i < tokens.size(); ++i) spans[tokens[i]][i * n + i + 1] = true;
    bool changed;
    do {
        changed = false;
        for (const auto& production : grammar.productions()) {
            for (std::size_t begin = 0; begin < n; ++begin) {
                std::vector<bool> positions(n);
                positions[begin] = true;
                for (const auto symbol : production.rhs) {
                    std::vector<bool> next(n);
                    for (std::size_t i = begin; i < n; ++i)
                        if (positions[i])
                            for (std::size_t j = i; j < n; ++j)
                                next[j] = next[j] || spans[symbol][i * n + j];
                    positions = std::move(next);
                }
                for (std::size_t end = begin; end < n; ++end) {
                    if (positions[end] && !spans[production.lhs][begin * n + end]) {
                        spans[production.lhs][begin * n + end] = true;
                        changed = true;
                    }
                }
            }
        }
    } while (changed);
    return spans[grammar.start()][tokens.size()];
}

void checkGeneralizedLR(const GLRParser& parser, const std::vector<Symbol>& tokens, bool accepted) {
    CHECK(parser.accepts(tokens) == accepted);
    const auto forest = parser.parse(tokens);
    CHECK(static_cast<bool>(forest) == accepted);
    if (!forest) return;
    const auto& root = forest->nodes.at(forest->root);
    CHECK(root.symbol == parser.table().grammar().start());
    CHECK(root.begin == 0 && root.end == tokens.size());
    CHECK(!root.alternatives.empty());
    const auto tree = forest->tree();
    CHECK(tree);
    checkTree(parser.table().grammar(), tokens, *tree);
}

void testGeneralizedAgainstOracle() {
    std::mt19937 rng(0x4180u);
    for (int trial = 0; trial < 60; ++trial) {
        Grammar grammar;
        const auto x = grammar.terminal("x");
        const auto y = grammar.terminal("y");
        const auto a = grammar.nonterminal("A");
        const auto b = grammar.nonterminal("B");
        const auto c = grammar.nonterminal("C");
        const std::vector<Symbol> symbols{x, y, a, b, c};
        grammar.setStart(a);
        for (const auto rule : {a, b, c}) {
            const auto count = 1 + rng() % 4;
            for (std::size_t branch = 0; branch < count; ++branch) {
                std::vector<Symbol> body(rng() % 4);
                for (auto& item : body) item = symbols[rng() % symbols.size()];
                grammar.addProduction(rule, std::move(body));
            }
        }
        const GLL gll(grammar);
        const ATN atn(grammar);
        const GLRParser canonical(grammar);
        const GLRParser lalr(grammar, LRMode::lalr1);
        const GLRParser slr(grammar, LRMode::slr1);
        for (unsigned length = 0; length <= 4; ++length) {
            for (unsigned mask = 0; mask < (1u << length); ++mask) {
                std::vector<Symbol> tokens(length);
                for (unsigned i = 0; i < length; ++i) tokens[i] = mask & (1u << i) ? x : y;
                const bool accepted = cfgAccepts(grammar, tokens);
                checkGeneralized(gll, tokens, accepted);
                checkGeneralized(atn, tokens, accepted);
                checkGeneralizedLR(canonical, tokens, accepted);
                checkGeneralizedLR(lalr, tokens, accepted);
                checkGeneralizedLR(slr, tokens, accepted);
            }
        }
    }
}

void testPEG() {
    using P = PEGExpression;
    Grammar grammar;
    const auto x = grammar.terminal("x");
    const auto y = grammar.terminal("y");
    const auto start = grammar.nonterminal("Start");
    grammar.setStart(start);
    grammar.addProduction(start, {x});
    grammar.addProduction(start, {x, y});
    const PEG ordered(grammar);
    CHECK(ordered.matchPrefix({x, y}) == 1);
    CHECK(!ordered.parse({x, y}));
    const auto first = ordered.parse({x});
    CHECK(first);
    checkTree(grammar, {x}, *first);

    const auto tx = P::token(x);
    const auto ty = P::token(y);
    const PEG fallback(grammar, {{start, P::choice({P::sequence({tx, ty}), tx})}});
    CHECK(fallback.accepts({x, y}));
    CHECK(fallback.accepts({x})); // the failed first sequence consumed x before failing
    CHECK(!fallback.matchPrefix({y}));

    const auto rule = grammar.nonterminal("Test");
    const PEG predicates(grammar, {
        {start, P::sequence({P::andPredicate(P::rule(rule)), P::notPredicate(ty),
            P::rule(rule), P::optional(ty), P::end()})},
        {rule, P::oneOrMore(tx)}
    });
    const auto tree = predicates.parse({x, x, y});
    CHECK(tree && tree->children.size() == 2);
    CHECK(tree->children[0].symbol == rule && tree->children[0].end == 2);
    CHECK(tree->children[0].children.size() == 2 && tree->children[1].symbol == y);
    CHECK(predicates.accepts({x}) && !predicates.accepts({}) && !predicates.accepts({y}));
    CHECK(!predicates.accepts({x, y, y}));

    const PEG greedy(grammar, {{start, P::sequence({P::repeat(tx), tx})}, {rule, P::fail()}});
    CHECK(!greedy.accepts({x, x}));
    const PEG repeatingEmpty(grammar, {{start, P::repeat(P::rule(rule))}, {rule, P::empty()}});
    expectError([&] { (void)repeatingEmpty.accepts({}); }, "without consuming");
    expectError([&] {
        (void)PEG(grammar, {
            {start, P::rule(rule)}, {rule, P::sequence({P::andPredicate(tx), P::rule(start)})}
        });
    }, "left recursion: Start -> Test -> Start");
    expectError([&] {
        (void)PEG(grammar, {{rule, P::notPredicate(P::rule(rule))}});
    }, "left recursion: Test -> Test"); // even a rule unreachable from Start is checked
    expectError([&] {
        (void)PEG(grammar, {{start, P::choice({P::empty(), P::rule(start)})}, {rule, P::fail()}});
    }, "left recursion: Start -> Start"); // ordered alternatives are checked conservatively
    for (const auto& prefix : {P::optional(tx), P::repeat(tx), P::end()}) {
        expectError([&] {
            (void)PEG(grammar, {
                {start, P::sequence({prefix, P::rule(start)})}, {rule, P::fail()}
            });
        }, "left recursion: Start -> Start");
    }

    auto nullable = grammar;
    nullable.addProduction(rule, {});
    nullable.addProduction(start, {rule, start});
    expectError([&] { (void)PEG(nullable); }, "left recursion: Start -> Start");
    const PEG overridden(nullable, {{start, tx}});
    CHECK(overridden.accepts({x}));

    const PEG right(grammar, {
        {start, P::optional(P::sequence({tx, P::rule(start), ty}))}, {rule, P::fail()}
    });
    CHECK(right.accepts({x, x, y, y}) && right.accepts({}));
    CHECK(!right.accepts({x, y, y}));
    const PEG consumingPrefix(grammar, {
        {start, P::optional(P::sequence({P::rule(rule), P::rule(start)}))},
        {rule, P::oneOrMore(tx)}
    });
    CHECK(consumingPrefix.accepts({x, x}));
    expectError([&] { (void)PEG(grammar); }, "no PEG expression for rule");
    expectError([&] {
        (void)PEG(grammar, {{rule, P::token(grammar.eof())}});
    }, "invalid PEG token symbol");
    expectError([&] {
        (void)PEG(grammar, {{rule, P::rule(x)}});
    }, "invalid PEG rule reference");
}

void testCombinators() {
    using namespace combinator;
    const Parentheses g;
    const auto tx = token(g.open);
    const auto ty = token(g.close);
    const auto pair = tx.then(ty).map([](auto) { return 1u; });
    const auto choice = pair.orElse(tx.map([](Symbol) { return 2u; }));
    CHECK(choice.parse({g.open, g.close}) == 1);
    CHECK(choice.parse(g.grammar, {g.open}) == 2);
    CHECK(choice.match({g.close, g.open}, 1)->end == 2);
    CHECK(!choice.parse({g.open, g.close, g.open}));
    CHECK(!choice.match({g.close}));
    CHECK(pair.many(1).parse({g.open, g.close, g.open, g.close}) == std::vector<unsigned>({1, 1}));
    CHECK(!pair.many(1).parse({}));
    CHECK(pair.many().parse({}) == std::vector<unsigned>{});
    const auto absent = pair.optional().parse({});
    CHECK(absent && !*absent);
    const auto present = pair.optional().parse({g.open, g.close});
    CHECK(present && *present == 1);
    CHECK(tx.lookahead().then(tx).parse({g.open}));
    CHECK(tx.notFollowedBy().then(ty).then(end()).parse({g.close}));
    CHECK(!tx.notFollowedBy().match({g.open}));
    const auto moved = tx.map([](Symbol) { return std::make_unique<int>(4); }).parse({g.open});
    CHECK(moved && **moved == 4);
    expectError([&] { (void)pure(0).many().parse({}); }, "did not consume");
    expectError<std::out_of_range>([&] { (void)tx.match({}, 1); }, "outside input");
    const ParserCombinator<int> invalid([](const auto&, auto start) {
        return CombinatorMatch<int>{0, start + 2};
    });
    expectError<std::logic_error>([&] { (void)invalid.match({}); }, "invalid end position");
}

void testInvalidInputs() {
    const Parentheses g;
    const LLTableDriven table(g.grammar);
    const LLFunctionDriven functions(g.grammar);
    const GLL gll(g.grammar);
    const ATN atn(g.grammar);
    const PEG peg(g.grammar);
    for (const auto symbol : {g.grammar.eof(), g.start, g.grammar.symbols().size()}) {
        const std::vector<Symbol> tokens{symbol};
        expectError([&] { (void)table.parse(tokens); }, "invalid input");
        expectError([&] { (void)functions.parse(tokens); }, "invalid input");
        expectError([&] { (void)gll.accepts(tokens); }, "invalid input");
        expectError([&] { (void)atn.parse(tokens); }, "invalid input");
        expectError([&] { (void)peg.matchPrefix(tokens); }, "invalid input");
        expectError([&] { (void)RecursiveDescent(g.grammar, tokens); }, "invalid input");
        expectError([&] { (void)combinator::end().parse(g.grammar, tokens); }, "invalid input");
    }
    Grammar invalid;
    expectError([&] { (void)LLTable(invalid); }, "nonterminal");
    expectError([&] { (void)GLL(invalid); }, "nonterminal");
    expectError([&] { (void)ATN(invalid); }, "nonterminal");
    expectError([&] { (void)PEG(invalid); }, "start rule");
}

} // namespace

int main() {
    try {
        testLL();
        testALLStar();
        testMemoTable();
        testAdaptiveLookahead();
        testDeepPredictiveRejection();
        testGrammarViews();
        testRecursiveDescent();
        testGeneralized();
        testGeneralizedAgainstOracle();
        testPEG();
        testCombinators();
        testInvalidInputs();
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
