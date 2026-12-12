// Bootstrap scanner and reduction stream for the generated parser.
#include "Parser.hpp"
#include <cctype>
#include <iostream>
#include <iterator>
#include <string>

static std::string source, token;
static size_t pos, start;
static int kind;

static void scan() {
    while (pos < source.size() && std::isspace((unsigned char)source[pos])) ++pos;
    start = pos;
    if (pos == source.size()) { kind = JY_END; return; }
    unsigned char c = source[pos++];
    if (std::isalpha(c) || c == '_') {
        while (pos < source.size() &&
               (std::isalnum((unsigned char)source[pos]) || source[pos] == '_')) ++pos;
        token = source.substr(start, pos-start);
        kind = token == "let" ? JY_LET : token == "true" ? JY_TRUE :
               token == "false" ? JY_FALSE : JY_NAME;
    } else if (std::isdigit(c)) {
        while (pos < source.size() && std::isdigit((unsigned char)source[pos])) ++pos;
        token = source.substr(start, pos-start);
        kind = JY_INT;
    } else {
        switch (c) {
        case '=': kind = JY_EQ; break;
        case '(': kind = JY_LP; break;
        case ')': kind = JY_RP; break;
        case '+': kind = JY_PLUS; break;
        case '-': kind = JY_MINUS; break;
        case '*': kind = JY_TIMES; break;
        case '/': kind = JY_DIV; break;
        case ';':
            if (source[pos] == ';') { ++pos; kind = JY_SEP; break; }
            [[fallthrough]];
        default: kind = -1;
        }
    }
}

int jy_peek() { return kind; }

int jy_emit(int action) {
    switch (action) {
    case JY_BIND: std::cout << "bind " << token; break;
    case JY_NAME: std::cout << "var " << token; break;
    case JY_TRUE: case JY_FALSE: std::cout << "bool " << token; break;
    case JY_INT: std::cout << "int " << token; break;
    case JY_PLUS: std::cout << "+"; break;
    case JY_MINUS: std::cout << "-"; break;
    case JY_TIMES: std::cout << "*"; break;
    case JY_DIV: std::cout << "/"; break;
    case JY_DEF: std::cout << "end"; break;
    default: return 0;
    }
    std::cout << '\n';
    return 1;
}

int jy_take(int expected, int action) {
    if (kind != expected || (action && !jy_emit(action))) return 0;
    scan();
    return 1;
}

int main() {
    source.assign(std::istreambuf_iterator<char>(std::cin), {});
    scan();
    if (jy_program()) return 0;
    std::cerr << "invalid syntax or nesting limit at byte " << start << '\n';
    return 1;
}
