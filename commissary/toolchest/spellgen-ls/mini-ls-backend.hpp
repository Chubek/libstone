#ifndef SPELLGEN_MINI_LS_BACKEND_HPP
#define SPELLGEN_MINI_LS_BACKEND_HPP
#include "LibSynth.hpp"
#include <ostream>
#include <stdexcept>
#include <string>

namespace spellgen {
using namespace libstone::firestone::synth;

// Narrow code generator for the allowed, already type-checked grammar.
inline std::string emit_cpp(const Term& term) {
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

inline void emit_ls(std::ostream& out, const Term& term) {
    out << "// Synthesized visibility: " << term_text(term) << '\n';
    out << R"cpp(#include <algorithm>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

static bool visible(bool show_all, bool hidden) {
    return )cpp" << emit_cpp(term) << R"cpp(;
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
}
} // namespace spellgen
#endif
