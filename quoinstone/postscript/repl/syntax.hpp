#pragma once

#include <cstddef>
#include <string_view>
#include <vector>

namespace quoinstone::postscript::repl {

enum class Syntax { plain, comment, string, literal, number, word, bracket, directive };

struct Span {
    std::size_t begin, end;
    Syntax kind;
};

struct BracketPair {
    std::size_t open, close, width;
};

struct Analysis {
    std::vector<Span> spans;
    std::vector<BracketPair> pairs;
    bool incomplete = false;
};

constexpr std::size_t input_limit = 64 * 1024;
std::string_view trim(std::string_view source);
bool is_directive(std::string_view source);
Analysis analyze(std::string_view source);

} // namespace quoinstone::postscript::repl
