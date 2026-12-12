// Byte input, storage and JSON transport for the generated frontend.
#include "Parser.hpp"

#include <algorithm>
#include <iostream>
#include <iterator>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
struct Token { int kind, start, end; };
struct Node {
    const char* kind;
    int start, end, value;
    std::vector<int> children;
};

std::string source;
std::vector<Token> tokens;
std::vector<Node> nodes;
std::vector<int> line_starts{0}, continuation_bytes;
int cursor, error_offset;
const char* error_message;

std::pair<int, int> location(int offset) {
    auto line = std::upper_bound(line_starts.begin(), line_starts.end(), offset);
    int start = *std::prev(line);
    auto first = std::lower_bound(continuation_bytes.begin(), continuation_bytes.end(), start);
    auto last = std::lower_bound(first, continuation_bytes.end(), offset);
    return {line - line_starts.begin(), 1 + offset - start - (last - first)};
}

void json_string(std::string_view text) {
    static constexpr char hex[] = "0123456789abcdef";
    std::cout << '"';
    for (unsigned char byte : text) {
        if (byte == '"' || byte == '\\') std::cout << '\\' << byte;
        else if (byte < 0x20) std::cout << "\\u00" << hex[byte >> 4] << hex[byte & 15];
        else std::cout << byte;
    }
    std::cout << '"';
}

void json_span(int start, int end) {
    auto [line, column] = location(start);
    auto [end_line, end_column] = location(end);
    std::cout << '[' << start << ',' << end << ',' << line << ',' << column
              << ',' << end_line << ',' << end_column << ']';
}

void json_text(const Token& token) {
    json_string(std::string_view(source).substr(token.start, token.end - token.start));
}

void json_tokens() {
    std::cout << '[';
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        const auto& token = tokens[i];
        if (i) std::cout << ',';
        std::cout << "{\"kind\":";
        json_string(jy_token_name(token.kind));
        std::cout << ",\"span\":";
        json_span(token.start, token.end);
        std::cout << ",\"text\":";
        json_text(token);
        std::cout << '}';
    }
    std::cout << "]\n";
}

void json_node(int id) {
    const auto& node = nodes[id - 1];
    std::cout << "{\"kind\":";
    json_string(node.kind);
    std::cout << ",\"span\":";
    json_span(node.start, node.end);
    if (node.value >= 0) {
        std::cout << ",\"text\":";
        json_text(tokens[node.value]);
    }
    if (!node.children.empty()) {
        std::cout << ",\"children\":[";
        for (std::size_t i = 0; i < node.children.size(); ++i) {
            if (i) std::cout << ',';
            json_node(node.children[i]);
        }
        std::cout << ']';
    }
    std::cout << '}';
}

int fail() {
    auto [line, column] = location(error_offset);
    std::cerr << line << ':' << column << ": "
              << (error_message ? error_message : "invalid syntax") << '\n';
    return 1;
}
}

int jy_byte(int offset) {
    return static_cast<std::size_t>(offset) < source.size()
        ? static_cast<unsigned char>(source[offset]) : -1;
}

int jy_token(int kind, int start, int end) {
    tokens.push_back({kind, start, end});
    return 1;
}

int jy_error(int at, const char* message) {
    if (!error_message) {
        error_offset = at;
        error_message = message;
    }
    return 0;
}

int jy_peek(int lookahead) {
    auto index = static_cast<std::size_t>(cursor) + lookahead;
    return index < tokens.size() ? tokens[index].kind : tokens.back().kind;
}

int jy_cursor() { return cursor; }

int jy_advance() {
    if (static_cast<std::size_t>(cursor) + 1 == tokens.size()) return cursor;
    return cursor++;
}

int jy_start(int token) { return tokens[token].start; }
int jy_end(int token) { return tokens[token].end; }

int jy_node(const char* kind, int start, int end, int value) {
    nodes.push_back({kind, start, end, value, {}});
    return static_cast<int>(nodes.size());
}

int jy_child(int parent, int child) {
    nodes[parent - 1].children.push_back(child);
    return parent;
}

int jy_finish(int node, int end) {
    nodes[node - 1].end = end;
    return node;
}

int main(int argc, char** argv) {
    bool token_mode = argc == 2 && std::string_view(argv[1]) == "--tokens";
    source.assign(std::istreambuf_iterator<char>(std::cin), {});
    // Leave room for lexer lookahead beyond the final byte.
    constexpr int max_source_bytes = std::numeric_limits<int>::max() - 8;
    if (source.size() > static_cast<std::size_t>(max_source_bytes)) {
        jy_error(0, "source exceeds byte limit");
        return fail();
    }
    for (int i = 0; i < static_cast<int>(source.size()); ++i) {
        unsigned char byte = source[i];
        if (byte == '\n') line_starts.push_back(i + 1);
        if ((byte & 0xc0) == 0x80) continuation_bytes.push_back(i);
    }
    if (!jy_lex()) return fail();
    if (token_mode) {
        json_tokens();
        return 0;
    }
    int root = jy_program();
    if (!root) return fail();

    // Long chains can build a deep tree even with bounded parser recursion.
    std::vector<std::pair<int, int>> pending{{root, 1}};
    while (!pending.empty()) {
        auto [id, depth] = pending.back();
        pending.pop_back();
        const auto& node = nodes[id - 1];
        if (depth > 256) {
            jy_error(node.start, "AST exceeds nesting limit");
            return fail();
        }
        for (int child : node.children) pending.emplace_back(child, depth + 1);
    }
    json_node(root);
    std::cout << '\n';
}
