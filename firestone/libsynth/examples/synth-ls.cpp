// Build from libstone root:
//   c++ -std=c++20 -Ifirestone/libsynth synth-ls.cpp -o synth-ls
//   ./synth-ls > mini-ls.cpp
//   c++ -std=c++17 mini-ls.cpp -o mini-ls
#include "LibSynth.hpp"
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace libstone::firestone::synth;

// Narrow code generator for the allowed, already type-checked grammar.
static std::string emit_cpp(const Term& term) {
    const auto& a = term->args();
    switch (term->op()) {
    case Op::Input:
        if (term->input_index() == 0) return "show_all";
        if (term->input_index() == 1) return "hidden";
        break;
    case Op::Constant:
        return std::get<bool>(term->value()) ? "true" : "false";
    case Op::Not: return "(!" + emit_cpp(a[0]) + ")";
    case Op::And: return "(" + emit_cpp(a[0]) + " && " + emit_cpp(a[1]) + ")";
    case Op::Or:  return "(" + emit_cpp(a[0]) + " || " + emit_cpp(a[1]) + ")";
    default: break;
    }
    throw std::logic_error("unexpected visibility term");
}

int main() {
    Grammar grammar({Sort::Bool, Sort::Bool}); // show_all, hidden
    const auto b = grammar.add_hole("Visible", Sort::Bool);
    grammar.add_leaf(b, Expr::input(0, Sort::Bool));
    grammar.add_leaf(b, Expr::input(1, Sort::Bool));
    grammar.add_leaf(b, Expr::literal(false));
    grammar.add_leaf(b, Expr::literal(true));
    grammar.add_rule(b, Op::Not, {b});
    grammar.add_rule(b, Op::And, {b, b});
    grammar.add_rule(b, Op::Or, {b, b});

    // Inputs: {-a enabled, name starts with '.'}; output: print the name.
    const std::vector<Example> examples{
        {{false, false}, true},
        {{false, true},  false},
        {{true,  false}, true},
        {{true,  true},  true},
    };
    const auto result = synthesize_examples(grammar, b, examples, {4, 100000, 10000});
    if (result.status != SearchStatus::Found || !agrees_all(result.term, examples)) {
        std::cerr << "Could not synthesize visibility within the search budget\n";
        return 1;
    }

    std::cout << "// Synthesized visibility: " << term_text(result.term) << '\n';
    std::cout << R"cpp(#include <algorithm>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

static bool visible(bool show_all, bool hidden) {
    return )cpp" << emit_cpp(result.term) << R"cpp(;
}

int main(int argc, char** argv) {
    namespace fs = std::filesystem;
    fs::path directory = ".";
    bool show_all = false, parse_options = true, got_directory = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (parse_options && arg == "--") { parse_options = false; continue; }
        if (parse_options && arg == "-a") { show_all = true; continue; }
        if (got_directory || (parse_options && !arg.empty() && arg.front() == '-')) {
            std::cerr << "usage: mini-ls [-a] [--] [directory]\n";
            return 2;
        }
        directory = arg;
        got_directory = true;
        parse_options = false;
    }

    std::vector<std::string> names;
    auto collect = [&](const std::string& name) {
        if (visible(show_all, !name.empty() && name.front() == '.')) names.push_back(name);
    };
    // std::filesystem::directory_iterator omits these entries.
    collect(".");
    collect("..");

    std::error_code ec;
    for (fs::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec))
        collect(it->path().filename().string());
    if (ec) {
        std::cerr << "mini-ls: " << directory << ": " << ec.message() << '\n';
        return 1;
    }

    std::sort(names.begin(), names.end());
    for (const auto& name : names) std::cout << name << '\n';
    return std::cout ? 0 : 1;
}
)cpp";
    return std::cout ? 0 : 1;
}
