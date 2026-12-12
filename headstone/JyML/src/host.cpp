// Byte input, storage and JSON transport for the generated compiler.
#include "Compiler.hpp"

#include <algorithm>
#include <array>
#include <deque>
#include <iostream>
#include <iterator>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {
struct Token { int kind, start, end; std::string text; };
struct Node {
    const char* kind;
    int start, end, value;
    std::vector<int> children;
    std::array<int, 16> metadata{};
};
enum class JsonKind { array, object, string, boolean };
struct Json {
    JsonKind kind;
    std::vector<int> items{};
    std::vector<std::pair<std::string, int>> members{};
    std::string text{};
    bool flag = false;
};

std::string source;
std::vector<Token> tokens;
std::vector<Node> nodes;
std::array<std::vector<std::vector<int>>, 20> arenas;
std::deque<std::string> labels;
std::vector<Json> json;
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
    json_string(token.text);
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

struct TypeGraph {
    std::vector<int> ids;
    std::unordered_set<int> known;

    int add(int type) {
        if (!type) return 0;
        int root = jy_type_root(type);
        if (known.insert(root).second) ids.push_back(root);
        return root;
    }

    void write_quantifiers(int binding, int type) {
        std::vector<int> pending{type};
        std::unordered_set<int> visited;
        bool first = true;
        std::cout << '[';
        while (!pending.empty()) {
            int current = jy_type_root(pending.back());
            pending.pop_back();
            if (!visited.insert(current).second) continue;
            if (jy_type_tag(current) == JYT_ARROW) {
                pending.push_back(jy_type_right(current));
                pending.push_back(jy_type_left(current));
            } else if (jy_type_tag(current) == JYT_VAR && jy_quantifies(binding, current)) {
                if (!first) std::cout << ',';
                std::cout << current;
                first = false;
            }
        }
        std::cout << ']';
    }

    void write() {
        std::cout << '{';
        for (std::size_t i = 0; i < ids.size(); ++i) {
            int type = ids[i];
            if (i) std::cout << ',';
            std::cout << '"' << type << "\":";
            switch (jy_type_tag(type)) {
            case JYT_VAR: json_string("var"); break;
            case JYT_UNIT: json_string("unit"); break;
            case JYT_BOOL: json_string("bool"); break;
            case JYT_INT: json_string("int"); break;
            case JYT_FLOAT: json_string("float"); break;
            case JYT_CHAR: json_string("char"); break;
            case JYT_STRING: json_string("string"); break;
            case JYT_BYTES: json_string("bytes"); break;
            case JYT_ARROW: {
                int parameter = add(jy_type_left(type));
                int result = add(jy_type_right(type));
                std::cout << '[' << parameter << ',' << result << ']';
                break;
            }
            }
        }
        std::cout << '}';
    }
};

void json_node(int id, TypeGraph* types = nullptr) {
    const auto& node = nodes[id - 1];
    std::cout << "{\"kind\":";
    json_string(node.kind);
    std::cout << ",\"span\":";
    json_span(node.start, node.end);
    if (node.value >= 0) {
        std::cout << ",\"text\":";
        json_text(tokens[node.value]);
    }
    if (types) {
        std::cout << ",\"id\":" << id;
        int type = types->add(jy_type_of(id));
        if (type) std::cout << ",\"type\":" << type;
        if (int binding = jy_binding_of(id)) std::cout << ",\"binding\":" << binding;
        if (type && jy_polymorphic(id)) {
            std::cout << ",\"quantified\":";
            types->write_quantifiers(id, type);
        }
    }
    if (!node.children.empty()) {
        std::cout << ",\"children\":[";
        for (std::size_t i = 0; i < node.children.size(); ++i) {
            if (i) std::cout << ',';
            json_node(node.children[i], types);
        }
        std::cout << ']';
    }
    std::cout << '}';
}

int json_add(Json value) {
    json.push_back(std::move(value));
    return static_cast<int>(json.size());
}

void json_write(int id) {
    const auto& value = json[id - 1];
    switch (value.kind) {
    case JsonKind::array:
        std::cout << '[';
        for (std::size_t i = 0; i < value.items.size(); ++i) {
            if (i) std::cout << ',';
            json_write(value.items[i]);
        }
        std::cout << ']';
        break;
    case JsonKind::object:
        std::cout << '{';
        for (std::size_t i = 0; i < value.members.size(); ++i) {
            if (i) std::cout << ',';
            const auto& [key, item] = value.members[i];
            json_string(key);
            std::cout << ':';
            json_write(item);
        }
        std::cout << '}';
        break;
    case JsonKind::string: json_string(value.text); break;
    case JsonKind::boolean: std::cout << (value.flag ? "true" : "false"); break;
    }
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
    tokens.push_back({kind, start, end, source.substr(start, end - start)});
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

const char* jy_kind(int node) { return node ? nodes[node - 1].kind : ""; }
const char* jy_text(int id) {
    int value = id ? nodes[id - 1].value : -1;
    return value < 0 ? "" : tokens[value].text.c_str();
}
int jy_node_start(int node) { return node ? nodes[node - 1].start : 0; }
int jy_count(int node) { return node ? static_cast<int>(nodes[node - 1].children.size()) : 0; }
int jy_at(int node, int child) {
    return child >= 0 && child < jy_count(node) ? nodes[node - 1].children[child] : 0;
}
int jy_same(const char* left, const char* right) { return std::string_view(left) == right; }

int jy_alloc(int arena, int width) {
    auto& records = arenas[arena];
    records.emplace_back(width);
    return static_cast<int>(records.size());
}
int jy_get(int arena, int id, int field) { return id ? arenas[arena][id - 1][field] : 0; }
int jy_set(int arena, int id, int field, int value) {
    return arenas[arena][id - 1][field] = value;
}
int jy_meta(int node, int field) { return node ? nodes[node - 1].metadata[field] : 0; }
int jy_set_meta(int node, int field, int value) { return nodes[node - 1].metadata[field] = value; }
const char* jy_join(const char* prefix, const char* text) {
    labels.emplace_back(prefix);
    labels.back() += text;
    return labels.back().c_str();
}
const char* jy_label(const char* prefix, int number) {
    return jy_join(prefix, std::to_string(number).c_str());
}
int jy_safe_name(const char* text) {
    auto initial = [](char c) {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
    };
    if (!initial(*text)) return 0;
    return std::all_of(text + 1, text + std::char_traits<char>::length(text),
                       [&](char c) { return initial(c) || (c >= '0' && c <= '9'); });
}

int jy_array() { return json_add({JsonKind::array}); }
int jy_push(int array, int item) {
    json[array - 1].items.push_back(item);
    return array;
}
int jy_object() { return json_add({JsonKind::object}); }
int jy_put(int object, const char* key, int value) {
    json[object - 1].members.emplace_back(key, value);
    return object;
}
int jy_json_string(const char* text) { return json_add({JsonKind::string, {}, {}, text}); }
int jy_json_bool(int value) { return json_add({JsonKind::boolean, {}, {}, {}, value != 0}); }

int main(int argc, char** argv) {
    std::string_view mode = argc == 2 ? argv[1] : "--ast";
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
    if (mode == "--tokens") {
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
    if (mode == "--ast") {
        json_node(root);
    } else {
        if (!jy_infer(root)) return fail();
        if (mode == "--typed") {
            TypeGraph types;
            std::cout << "{\"tree\":";
            json_node(root, &types);
            std::cout << ",\"types\":";
            types.write();
            std::cout << '}';
        } else {
            int unit = jy_lower(root);
            if (!unit) return fail();
            std::cout << "{\"unit\":";
            json_write(unit);
            std::cout << ",\"aliases\":";
            json_write(jy_lower_aliases());
            std::cout << '}';
        }
    }
    std::cout << '\n';
}
