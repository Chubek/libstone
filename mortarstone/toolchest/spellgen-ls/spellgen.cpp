#include "mini-ls-backend.hpp"
#include <array>
#include <charconv>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <stdexcept>
#include <string_view>
#include <vector>

using namespace libstone::firestone::synth;

struct Spec {
    std::vector<Op> operators;
    std::vector<Example> examples;
    SearchBudget budget;
    Strategy strategy = Strategy::BottomUp;
};

static std::runtime_error at(std::size_t line, std::string_view message) {
    return std::runtime_error("line " + std::to_string(line) + ": " + std::string(message));
}

static bool boolean(std::string_view token, std::size_t line) {
    if (token == "true") return true;
    if (token == "false") return false;
    throw at(line,"expected true or false");
}

static std::size_t number(std::string_view token, std::size_t maximum, std::size_t line) {
    std::size_t value = 0;
    auto [end,error] = std::from_chars(token.data(),token.data()+token.size(),value);
    if (error != std::errc{} || end != token.data()+token.size() || value > maximum)
        throw at(line,"invalid or out-of-range budget");
    return value;
}

static Spec parse(std::istream& source) {
    Spec spec;
    std::map<std::string,std::size_t> seen;
    std::array<bool,4> table{};
    std::string line;
    std::size_t line_no = 0;
    while (std::getline(source,line)) {
        ++line_no;
        if (line_no > 256 || line.size() > 4096) throw at(line_no,"specification too large");
        if (auto comment = line.find('#'); comment != std::string::npos) line.resize(comment);
        std::istringstream input(line);
        std::vector<std::string> tokens;
        for (std::string word; input >> word;) tokens.push_back(word);
        if (tokens.empty()) continue;
        const auto& directive = tokens[0];
        if (directive == "example") {
            if (tokens.size() != 5 || tokens[3] != "->")
                throw at(line_no,"expected: example BOOL BOOL -> BOOL");
            const auto a = boolean(tokens[1],line_no), b = boolean(tokens[2],line_no);
            const auto output = boolean(tokens[4],line_no);
            const auto index = 2 * static_cast<unsigned>(a) + static_cast<unsigned>(b);
            if (table[index]) throw at(line_no,"duplicate input pair; use one row per Boolean pair");
            table[index] = true;
            spec.examples.push_back({{a,b},output});
            continue;
        }
        if (!seen.emplace(directive,line_no).second) throw at(line_no,"repeated directive");
        if (directive == "spell") {
            if (tokens != std::vector<std::string>{"spell","ls"}) throw at(line_no,"expected: spell ls");
        } else if (directive == "target") {
            if (tokens != std::vector<std::string>{"target","directory-list"})
                throw at(line_no,"this prototype supports only target directory-list");
        } else if (directive == "inputs") {
            if (tokens != std::vector<std::string>{"inputs","show_all","hidden"})
                throw at(line_no,"expected: inputs show_all hidden");
        } else if (directive == "allow") {
            if (tokens.size() < 2) throw at(line_no,"name at least one operator");
            for (std::size_t i = 1; i < tokens.size(); ++i) {
                Op op;
                if (tokens[i] == "not") op = Op::Not;
                else if (tokens[i] == "and") op = Op::And;
                else if (tokens[i] == "or") op = Op::Or;
                else throw at(line_no,"unsupported Boolean operator");
                if (std::find(spec.operators.begin(),spec.operators.end(),op) != spec.operators.end())
                    throw at(line_no,"duplicate operator");
                spec.operators.push_back(op);
            }
        } else if (directive == "strategy") {
            if (tokens.size() != 2 || (tokens[1] != "bottom-up" && tokens[1] != "type-directed"))
                throw at(line_no,"expected strategy bottom-up or type-directed");
            if (tokens[1] == "type-directed") spec.strategy = Strategy::TypeDirected;
        } else if (directive == "budget") {
            if (tokens.size() != 4) throw at(line_no,"expected: budget MAX_NODES MAX_WORK MAX_TERMS");
            spec.budget = {number(tokens[1],128,line_no),number(tokens[2],5000000,line_no),
                           number(tokens[3],500000,line_no)};
        } else throw at(line_no,"unknown directive: " + directive);
    }
    if (!source.eof()) throw std::runtime_error("could not read specification");
    for (const auto* key : {"spell","target","inputs","allow","budget"})
        if (!seen.contains(key)) throw std::runtime_error(std::string("missing directive: ") + key);
    if (spec.examples.size() != 4) throw std::runtime_error("the four Boolean input pairs are required");
    return spec;
}

int main(int argc, char** argv) {
    if (argc != 2) { std::cerr << "usage: spellgen INPUT.spell\n"; return 2; }
    try {
        std::ifstream input(argv[1]);
        if (!input) throw std::runtime_error("cannot open specification");
        auto spec = parse(input);
        Grammar g({Sort::Bool,Sort::Bool});
        const auto root = g.add_hole("Visible",Sort::Bool);
        g.add_leaf(root,Expr::input(0,Sort::Bool));
        g.add_leaf(root,Expr::input(1,Sort::Bool));
        g.add_leaf(root,Expr::literal(false));
        g.add_leaf(root,Expr::literal(true));
        for (auto op : spec.operators)
            g.add_rule(root,op,op == Op::Not ? std::vector<HoleId>{root} : std::vector<HoleId>{root,root});

        const auto result = synthesize_examples(g,root,spec.examples,spec.budget,spec.strategy);
        if (result.status != SearchStatus::Found)
            throw std::runtime_error(result.status == SearchStatus::Limit
                ? "search resource budget exhausted" : "no matching rule within the permitted grammar and size");
        const auto proof = extract_derivation(g,root,result.term);
        if (!check_derivation(g,root,result.term,proof) || !agrees_all(result.term,spec.examples))
            throw std::runtime_error("synthesized rule did not pass replay");
        // Diagnostics belong to stderr; stdout is a compilable standalone source.
        spellgen::emit_ls(std::cout,result.term);
        if (!std::cout) throw std::runtime_error("could not write generated source");
        std::cerr << "spellgen: " << term_text(result.term) << " validated on all four Boolean pairs"
                  << " (grammar derivation replayed, work=" << result.work << ")\n";
    } catch (const std::exception& e) {
        std::cerr << "spellgen: " << argv[1] << ": " << e.what() << '\n';
        return 1;
    }
}
