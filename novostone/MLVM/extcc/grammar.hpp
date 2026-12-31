#ifndef MLVM_EXTCC_GRAMMAR_HPP
#define MLVM_EXTCC_GRAMMAR_HPP

#include "../ffi/service_records.hpp"

#include <map>
#include <set>

namespace mlvm::ilkern::detail::records {

using SymbolSet = std::set<std::string_view>;

inline SymbolSet grammar_symbols(Node input, std::string_view key)
{
    SymbolSet symbols;
    for (auto item : sequence(input, key, 128)) {
        const auto symbol = name(item, key);
        if (symbol == "$" || !symbols.insert(symbol).second)
            throw std::invalid_argument("duplicate or reserved grammar symbol: " + std::string(symbol));
    }
    return symbols;
}

struct Grammar {
    struct Production {
        std::string_view id;
        std::string_view lhs;
        std::vector<std::string_view> rhs;
    };

    std::string_view start;
    SymbolSet nonterminals;
    SymbolSet terminals;
    std::vector<Production> productions;
    std::map<std::string_view, std::string_view> extension_points;

    explicit Grammar(Node input)
        : start(name(get(input, "start"), "start symbol")),
          nonterminals(grammar_symbols(get(input, "nonterminals"), "nonterminals")),
          terminals(grammar_symbols(get(input, "terminals"), "terminals"))
    {
        if (!nonterminals.contains(start))
            throw std::invalid_argument("start must name a nonterminal");
        for (auto symbol : nonterminals)
            if (terminals.contains(symbol))
                throw std::invalid_argument("grammar symbol is both terminal and nonterminal");
        if (const auto *points = get(input, "extension_points")) {
            require(points, MLVM_K_OBJECT, "extension points");
            if (points->as.object.len > 128)
                throw std::invalid_argument("too many grammar extension points");
            for (size_t i = 0; i < points->as.object.len; ++i) {
                const std::string_view point = points->as.object.keys[i];
                const auto target = name(points->as.object.values[i], "extension point target");
                if (point.empty() || !nonterminals.contains(target))
                    throw std::invalid_argument("extension point must name a nonterminal");
                extension_points.emplace(point, target);
            }
        }
        SymbolSet ids;
        for (auto entry : sequence(get(input, "productions"), "grammar productions", 512)) {
            const auto id = name(get(entry, "id"), "production id");
            const auto lhs = name(get(entry, "lhs"), "production lhs");
            if (!ids.insert(id).second || !nonterminals.contains(lhs))
                throw std::invalid_argument("duplicate production id or unknown production lhs");
            Production production{id, lhs, {}};
            for (auto item : sequence(get(entry, "rhs"), "production rhs", 32)) {
                const auto symbol = name(item, "production symbol");
                if (!nonterminals.contains(symbol) && !terminals.contains(symbol))
                    throw std::invalid_argument("unknown production symbol: " + std::string(symbol));
                production.rhs.push_back(symbol);
            }
            productions.push_back(std::move(production));
        }
    }

    std::string_view target(Node input) const
    {
        const auto point = name(input, "extension point");
        const auto found = extension_points.find(point);
        if (found == extension_points.end())
            throw std::invalid_argument("unknown grammar extension point: " + std::string(point));
        return found->second;
    }
};

struct Prediction {
    std::map<std::string_view, SymbolSet> first, follow;
    SymbolSet nullable;

    explicit Prediction(const Grammar &grammar)
    {
        for (auto symbol : grammar.nonterminals) {
            first[symbol];
            follow[symbol];
        }
        bool changed;
        do {
            changed = false;
            for (const auto &production : grammar.productions) {
                auto &destination = first.at(production.lhs);
                const auto count = destination.size();
                if (add_first(production.rhs, grammar, destination))
                    changed |= nullable.insert(production.lhs).second;
                changed |= destination.size() != count;
            }
        } while (changed);
        follow.at(grammar.start).insert("$");
        do {
            changed = false;
            for (const auto &production : grammar.productions) {
                SymbolSet trailer = follow.at(production.lhs);
                for (auto symbol = production.rhs.rbegin(); symbol != production.rhs.rend(); ++symbol) {
                    if (grammar.terminals.contains(*symbol)) {
                        trailer = {*symbol};
                    } else {
                        auto &destination = follow.at(*symbol);
                        const auto count = destination.size();
                        destination.insert(trailer.begin(), trailer.end());
                        changed |= destination.size() != count;
                        if (!nullable.contains(*symbol))
                            trailer.clear();
                        const auto &symbol_first = first.at(*symbol);
                        trailer.insert(symbol_first.begin(), symbol_first.end());
                    }
                }
            }
        } while (changed);
    }

    bool add_first(const std::vector<std::string_view> &symbols, const Grammar &grammar,
                   SymbolSet &destination) const
    {
        for (auto symbol : symbols) {
            if (grammar.terminals.contains(symbol)) {
                destination.insert(symbol);
                return false;
            }
            const auto &symbol_first = first.at(symbol);
            if (&symbol_first != &destination)
                destination.insert(symbol_first.begin(), symbol_first.end());
            if (!nullable.contains(symbol))
                return false;
        }
        return true;
    }
};

using PredictionTable = std::map<std::pair<std::string_view, std::string_view>, std::vector<size_t>>;

inline PredictionTable predictive_table(const Grammar &grammar, const Prediction &prediction)
{
    PredictionTable table;
    for (size_t index = 0; index < grammar.productions.size(); ++index) {
        const auto &production = grammar.productions[index];
        SymbolSet predicted;
        if (prediction.add_first(production.rhs, grammar, predicted)) {
            const auto &follow = prediction.follow.at(production.lhs);
            predicted.insert(follow.begin(), follow.end());
        }
        for (auto token : predicted)
            table[{production.lhs, token}].push_back(index);
    }
    return table;
}

inline Value parse_combinator(const Grammar &grammar, const PredictionTable &table, Node input)
{
    const auto tokens = sequence(input, "parse tokens");
    for (auto token : tokens)
        if (!grammar.terminals.contains(name(token, "parse token")))
            throw std::invalid_argument("token is not a terminal in the grammar");
    size_t position = 0;
    size_t count = 0;
    const auto parse = [&](auto &&self, std::string_view symbol, size_t depth) -> Value {
        if (depth >= 64 || ++count > record_limit)
            throw std::invalid_argument("predictive parse exceeds supported bounds");
        const auto lookahead = position == tokens.size() ? "$" : text(tokens[position]);
        if (grammar.terminals.contains(symbol)) {
            if (lookahead != symbol)
                throw std::invalid_argument("expected terminal " + std::string(symbol));
            ++position;
            return wrap("token", string(symbol));
        }
        const auto choice = table.find({symbol, lookahead});
        if (choice == table.end())
            throw std::invalid_argument("no predictive choice for " + std::string(symbol) +
                                        " with lookahead " + std::string(lookahead));
        const auto &production = grammar.productions[choice->second.front()];
        auto children = array();
        for (auto child : production.rhs)
            push(children.get(), self(self, child, depth + 1));
        auto tree = wrap("production", string(production.id));
        put(tree.get(), "children", std::move(children));
        return tree;
    };
    auto tree = parse(parse, grammar.start, 0);
    if (position != tokens.size())
        throw std::invalid_argument("trailing tokens after predictive parse");
    return tree;
}

inline Value generate_combinator(const Grammar &grammar, const PredictionTable &table, Node source)
{
    auto choices = array();
    bool start_productive = false;
    for (const auto &[cell, productions] : table) {
        if (productions.size() != 1)
            throw std::invalid_argument("predictive combinators require an LL(1) parse table");
        start_productive |= cell.first == grammar.start;
        const auto &production = grammar.productions[productions.front()];
        auto choice = wrap("nonterminal", string(cell.first));
        put(choice.get(), "token", string(cell.second));
        put(choice.get(), "production", string(production.id));
        auto operands = array();
        for (auto symbol : production.rhs)
            push(operands.get(), string(symbol));
        put(choice.get(), "sequence", std::move(operands));
        push(choices.get(), std::move(choice));
    }
    if (!start_productive)
        throw std::invalid_argument("start symbol has no predictive alternatives");
    auto result = wrap("choices", std::move(choices));
    put(result.get(), "start", string(grammar.start));
    auto terminals = array();
    for (auto terminal : grammar.terminals)
        push(terminals.get(), string(terminal));
    put(result.get(), "terminals", std::move(terminals));
    if (const auto *tokens = get(source, "tokens"))
        put(result.get(), "tree", parse_combinator(grammar, table, tokens));
    return result;
}

inline Value rewrite_parse(const Grammar &grammar, Node source)
{
    std::map<std::string_view, const Grammar::Production *> productions;
    for (const auto &production : grammar.productions)
        productions.emplace(production.id, &production);
    const auto lookup = [&](Node id) {
        const auto found = productions.find(name(id, "parse production id"));
        if (found == productions.end())
            throw std::invalid_argument("parse uses a production not in its grammar");
        return found->second;
    };
    struct Rewrite {
        const Grammar::Production *replacement;
        std::vector<size_t> projection;
    };
    std::map<std::string_view, Rewrite> rules;
    for (auto rule : sequence(get(source, "rewrites"), "parse rewrites", 512)) {
        const auto *from = lookup(get(rule, "from"));
        const auto *to = lookup(get(rule, "to"));
        if (from->lhs != to->lhs)
            throw std::invalid_argument("parse rewrites must preserve the production nonterminal");
        Rewrite rewrite{to, {}};
        std::set<size_t> used;
        const auto positions = sequence(get(rule, "children"), "parse rewrite projection", 32);
        if (positions.size() != to->rhs.size())
            throw std::invalid_argument("parse rewrite projection does not fit its result rule");
        for (size_t i = 0; i < positions.size(); ++i) {
            const auto position = nonnegative(positions[i], "parse child index");
            if (static_cast<unsigned long long>(position) >= from->rhs.size() ||
                from->rhs[static_cast<size_t>(position)] != to->rhs[i] ||
                !used.insert(static_cast<size_t>(position)).second)
                throw std::invalid_argument("parse projection duplicates or changes a grammar symbol");
            rewrite.projection.push_back(static_cast<size_t>(position));
        }
        if (!rules.emplace(from->id, std::move(rewrite)).second)
            throw std::invalid_argument("duplicate rewrite for source production");
    }
    size_t count = 0;
    const auto rewrite = [&](auto &&self, Node tree, std::string_view symbol, size_t depth) -> Value {
        if (depth >= 64 || ++count > record_limit)
            throw std::invalid_argument("parse rewrite exceeds supported bounds");
        if (grammar.terminals.contains(symbol)) {
            if (text(get(tree, "token")) != symbol)
                throw std::invalid_argument("parse leaf does not match expected terminal");
            return wrap("token", string(symbol));
        }
        const auto *production = lookup(get(tree, "production"));
        const auto children = sequence(get(tree, "children"), "parse children", 32);
        if (production->lhs != symbol || children.size() != production->rhs.size())
            throw std::invalid_argument("parse node does not match its production");
        std::vector<Value> rewritten;
        for (size_t i = 0; i < children.size(); ++i)
            rewritten.push_back(self(self, children[i], production->rhs[i], depth + 1));
        auto output = array();
        const auto rule = rules.find(production->id);
        if (rule == rules.end())
            for (auto &child : rewritten)
                push(output.get(), std::move(child));
        else {
            production = rule->second.replacement;
            for (auto position : rule->second.projection)
                push(output.get(), std::move(rewritten[position]));
        }
        auto node = wrap("production", string(production->id));
        put(node.get(), "children", std::move(output));
        return node;
    };
    return wrap("tree", rewrite(rewrite, get(source, "tree"), grammar.start, 0));
}

inline Value grammar_set(const SymbolSet &symbols)
{
    auto output = array();
    for (auto symbol : symbols)
        push(output.get(), string(symbol));
    return output;
}

inline void append_production(mlvm_k_value *destination, Node input, std::string_view target)
{
    require(input, MLVM_K_OBJECT, "production");
    if (const auto *lhs = get(input, "lhs"))
        if (name(lhs, "production lhs") != target)
            throw std::invalid_argument("production lhs does not match the grammar extension point");
    auto production = clone(input);
    put(production.get(), "lhs", string(target));
    push(destination, std::move(production));
}

inline Value grammar_operations(std::string_view operation, Node source)
{
    if (operation != "merge_grammars" && operation != "resolve_extension_point" &&
        operation != "inject_production" && operation != "compute_first_follow" &&
        operation != "build_parse_table" && operation != "detect_ambiguities" &&
        operation != "generate_combinator" && operation != "rewrite_extension_parses")
        return {};
    const auto *input = get(source, "grammar");
    const Grammar grammar(input);
    if (operation == "resolve_extension_point")
        return wrap("nonterminal", string(grammar.target(get(source, "point"))));
    if (operation == "rewrite_extension_parses")
        return rewrite_parse(grammar, source);
    if (operation == "inject_production") {
        auto output = clone(input);
        append_production(get(output.get(), "productions"), get(source, "production"),
                          grammar.target(get(source, "point")));
        Grammar(output.get());
        return wrap("grammar", std::move(output));
    }
    if (operation == "merge_grammars") {
        auto output = clone(input);
        for (auto extension : sequence(get(source, "extensions"), "grammar extensions", 32)) {
            const auto local_nonterminals = grammar_symbols(get(extension, "nonterminals"), "nonterminals");
            const auto local_terminals = grammar_symbols(get(extension, "terminals"), "terminals");
            for (auto symbol : local_nonterminals)
                push(get(output.get(), "nonterminals"), string(symbol));
            for (auto symbol : local_terminals)
                push(get(output.get(), "terminals"), string(symbol));
            for (auto production : sequence(get(extension, "productions"), "grammar productions", 512)) {
                auto *destination = get(output.get(), "productions");
                if (const auto *point = get(production, "point")) {
                    append_production(destination, production, grammar.target(point));
                } else {
                    const auto lhs = name(get(production, "lhs"), "production lhs");
                    if (!local_nonterminals.contains(lhs))
                        throw std::invalid_argument("extensions can only augment host rules at declared extension points");
                    append_production(destination, production, lhs);
                }
            }
        }
        Grammar(output.get());
        return wrap("grammar", std::move(output));
    }

    const Prediction prediction(grammar);
    if (operation == "compute_first_follow") {
        auto first = object();
        auto follow = object();
        for (auto symbol : grammar.nonterminals) {
            put(first.get(), symbol, grammar_set(prediction.first.at(symbol)));
            put(follow.get(), symbol, grammar_set(prediction.follow.at(symbol)));
        }
        auto output = wrap("first", std::move(first));
        put(output.get(), "follow", std::move(follow));
        put(output.get(), "nullable", grammar_set(prediction.nullable));
        return output;
    }
    const auto table = predictive_table(grammar, prediction);
    if (operation == "generate_combinator")
        return generate_combinator(grammar, table, source);
    auto cells = array();
    for (const auto &[cell, productions] : table) {
        if (operation == "detect_ambiguities" && productions.size() < 2)
            continue;
        auto entry = wrap("nonterminal", string(cell.first));
        put(entry.get(), "lookahead", string(cell.second));
        auto ids = array();
        for (auto production : productions)
            push(ids.get(), string(grammar.productions[production].id));
        put(entry.get(), "productions", std::move(ids));
        push(cells.get(), std::move(entry));
    }
    return wrap(operation == "detect_ambiguities" ? "ll1_conflicts" : "parse_table", std::move(cells));
}

} // namespace mlvm::ilkern::detail::records

#endif
