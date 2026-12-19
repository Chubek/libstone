// Byte input, storage and JSON transport for the generated compiler.
#include "Compiler.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <deque>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {
struct Token { int kind, start, end; std::string text; };
struct Node {
    const char* kind;
    int start, end, value;
    std::vector<int> children;
    std::array<int, 32> metadata{};
    const char* replacement = nullptr;
    const char* external_module = nullptr;
    const char* external_symbol = nullptr;
    int origin = 0;
};
struct Source {
    std::filesystem::path physical;
    std::string display, bytes;
    int start;
    std::vector<int> lines, continuations, supplementary;
    int root = 0;
    int origin_path = 0;
};
enum class JsonKind { array, object, string, boolean, integer };
struct Json {
    JsonKind kind;
    std::vector<int> items{};
    std::vector<std::pair<std::string, int>> members{};
    std::string text{};
    bool flag = false;
    int number = 0;
};

std::deque<Source> sources;
std::unordered_map<std::string, std::size_t> source_paths;
std::size_t active_source = 0;
std::vector<Token> tokens;
std::vector<Node> nodes;
std::array<std::vector<std::vector<int>>, 32> arenas;
std::deque<std::string> labels;
std::deque<std::string> buffers;
std::vector<Json> json;
int cursor, error_offset;
const char* error_message;
bool lexing = false;

Source& source_at(int offset) {
    auto next = std::upper_bound(sources.begin(), sources.end(), offset,
                                 [](int at, const Source& entry) { return at < entry.start; });
    return *std::prev(next);
}

std::pair<int, int> location(const Source& source, int offset) {
    const auto& line_starts = source.lines;
    const auto& continuation_bytes = source.continuations;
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
    const auto& source = source_at(start);
    auto [line, column] = location(source, start);
    auto [end_line, end_column] = location(source, end);
    std::cout << '[' << start - source.start << ',' << end - source.start << ',' << line << ',' << column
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

void json_sources() {
    std::cout << '[';
    for (std::size_t i = 0; i < sources.size(); ++i) {
        if (i) std::cout << ',';
        json_string(sources[i].physical.string());
    }
    std::cout << ']';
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

    static std::string_view variant_name(int type) {
        int declaration = jy_data_id(type);
        if (declaration == -1) return "option";
        if (declaration == -2) return "result";
        int name = jy_at(declaration, 0);
        if (std::string_view(jy_kind(name)) == "type_params") name = jy_at(declaration, 1);
        return jy_source_text(name);
    }

    void write_parts(int type, bool named) {
        std::cout << '[';
        for (int i = 0; i < jy_data_size(type); ++i) {
            if (i) std::cout << ',';
            if (named) {
                std::cout << '[';
                json_string(jy_data_field(type, i));
                std::cout << ',';
            }
            std::cout << add(jy_data_at(type, i));
            if (named) std::cout << ']';
        }
        std::cout << ']';
    }

    void write_data(int type) {
        int tag = jy_data_kind(type);
        std::cout << "{\"kind\":";
        switch (tag) {
        case JYD_TUPLE: json_string("tuple"); break;
        case JYD_RECORD: json_string("record"); break;
        case JYD_LIST: json_string("list"); break;
        case JYD_ARRAY: json_string("array"); break;
        case JYD_REF: json_string("ref"); break;
        case JYD_NODE: json_string("Node"); break;
        case JYD_ELEMENT: json_string("Element"); break;
        case JYD_FRAGMENT: json_string("Fragment"); break;
        case JYD_TEMPLATE: json_string("Template"); break;
        case JYD_DOM: json_string("DOM"); break;
        case JYD_HANDLE: json_string("Handle"); break;
        case JYD_SELECTOR: json_string("Selector"); break;
        case JYD_XPATH: json_string("XPath"); break;
        case JYD_ATTRIBUTE: json_string("Attribute"); break;
        case JYD_EVENT: json_string("Event"); break;
        case JYD_LISTENER: json_string("Listener"); break;
        case JYD_PROMISE: json_string("Promise"); break;
        case JYD_HTML_TAG:
            json_string("html_tag");
            std::cout << ",\"name\":";
            json_string(std::string("tag_") + jy_text(jy_data_id(type)));
            break;
        case JYD_VARIANT:
            json_string("variant");
            std::cout << ",\"name\":";
            json_string(variant_name(type));
            std::cout << ",\"identity\":" << jy_data_id(type);
            break;
        case JYD_ABSTRACT:
            json_string("abstract");
            std::cout << ",\"name\":";
            json_string(variant_name(type));
            std::cout << ",\"identity\":" << jy_data_id(type);
            break;
        }
        if (tag == JYD_RECORD) {
            if (jy_data_open(type)) std::cout << ",\"open\":true";
            std::cout << ",\"fields\":";
        } else {
            std::cout << ",\"args\":";
        }
        write_parts(type, tag == JYD_RECORD);
        std::cout << '}';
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
            int tag = jy_type_tag(current);
            if (tag == JYT_ARROW) {
                pending.push_back(jy_type_right(current));
                pending.push_back(jy_type_left(current));
            } else if (tag == JYT_DATA) {
                for (int i = jy_data_size(current) - 1; i >= 0; --i) {
                    pending.push_back(jy_data_at(current, i));
                }
            } else if (tag == JYT_VAR && jy_quantifies(binding, current)) {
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
            case JYT_DATA: write_data(type); break;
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
    if (node.replacement || node.value >= 0) {
        std::cout << ",\"text\":";
        if (node.replacement) json_string(node.replacement);
        else json_text(tokens[node.value]);
    }
    if (types) {
        std::cout << ",\"id\":" << id;
        const auto& source = source_at(node.start);
        if (source.start != 0) {
            std::cout << ",\"sourcePath\":";
            json_string(source.display);
        }
        if (node.replacement) {
            std::string_view original(source.bytes);
            original = original.substr(node.start - source.start, node.end - node.start);
            if (original != node.replacement) {
                std::cout << ",\"sourceText\":";
                json_string(original);
            }
        }
        if (!jy_module_public(id)) std::cout << ",\"private\":true";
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
    case JsonKind::integer: std::cout << value.number; break;
    }
}

int fail() {
    const auto& source = source_at(error_offset);
    auto [line, column] = location(source, error_offset);
    if (!source.display.empty()) std::cerr << source.display << ':';
    std::cerr << line << ':' << column << ": "
              << (error_message ? error_message : "invalid syntax") << '\n';
    return 1;
}
}

int jy_byte(int offset) {
    const auto& source = sources[active_source].bytes;
    return static_cast<std::size_t>(offset) < source.size()
        ? static_cast<unsigned char>(source[offset]) : -1;
}

int jy_source_byte(int offset) {
    return jy_byte(offset - sources[active_source].start);
}

int jy_token(int kind, int start, int end) {
    const auto& source = sources[active_source];
    tokens.push_back({kind, source.start + start, source.start + end,
                      source.bytes.substr(start, end - start)});
    return 1;
}

int jy_error(int at, const char* message) {
    if (!error_message) {
        error_offset = lexing ? sources[active_source].start + at : at;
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

int jy_text_node(const char* kind, int start, int end, const char* text) {
    int id = jy_node(kind, start, end, -1);
    nodes[id - 1].replacement = jy_join("", text);
    return id;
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
    if (id && nodes[id - 1].replacement) return nodes[id - 1].replacement;
    int value = id ? nodes[id - 1].value : -1;
    return value < 0 ? "" : tokens[value].text.c_str();
}
const char* jy_source_text(int id) {
    int value = id ? nodes[id - 1].value : -1;
    return value < 0 ? jy_text(id) : tokens[value].text.c_str();
}
int jy_node_start(int node) { return node ? nodes[node - 1].start : 0; }
int jy_node_end(int node) { return node ? nodes[node - 1].end : 0; }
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
int jy_clone(int id, const char* kind, const char* text) {
    const auto& node = nodes[id - 1];
    const char* replacement = text ? jy_join("", text) : node.replacement;
    nodes.push_back({kind ? kind : node.kind, node.start, node.end, node.value, {}, {}, replacement});
    return static_cast<int>(nodes.size());
}

int jy_string_buffer() {
    buffers.emplace_back();
    return static_cast<int>(buffers.size());
}
int jy_append_byte(int buffer, int byte) {
    buffers[buffer - 1].push_back(static_cast<char>(byte));
    return buffer;
}
int jy_append_scalar(int buffer, int scalar) {
    if (scalar < 0x80) return jy_append_byte(buffer, scalar);
    if (scalar >= 0x10000) {
        jy_append_byte(buffer, 0xf0 | (scalar >> 18));
        jy_append_byte(buffer, 0x80 | ((scalar >> 12) & 0x3f));
    } else if (scalar >= 0x800) {
        jy_append_byte(buffer, 0xe0 | (scalar >> 12));
    } else {
        jy_append_byte(buffer, 0xc0 | (scalar >> 6));
    }
    if (scalar >= 0x800) jy_append_byte(buffer, 0x80 | ((scalar >> 6) & 0x3f));
    return jy_append_byte(buffer, 0x80 | (scalar & 0x3f));
}
const char* jy_buffer_text(int buffer) { return buffers[buffer - 1].c_str(); }
int jy_module_public(int node) { return !jy_meta(node, 20); }

const char* jy_path_stem(const char* path) {
    std::string_view spelling(path);
    if (spelling.starts_with("std:")) spelling.remove_prefix(4);
    return jy_join("", std::filesystem::path(spelling).stem().string().c_str());
}

int jy_set_external(int id, const char* specifier, const char* symbol) {
    auto& node = nodes[id - 1];
    std::filesystem::path path(specifier);
    if (std::string_view(specifier).starts_with("./") || std::string_view(specifier).starts_with("../")) {
        path = (source_at(node.start).physical.parent_path() / path).lexically_normal();
    }
    node.external_module = jy_join("", path.string().c_str());
    node.external_symbol = jy_join("", symbol);
    return id;
}
const char* jy_external_module(int node) { return nodes[node - 1].external_module; }
const char* jy_external_symbol(int node) { return nodes[node - 1].external_symbol; }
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

int jy_json_count(int array) {
    return array ? static_cast<int>(json[array - 1].items.size()) : 0;
}
int jy_json_at(int array, int index) {
    return index >= 0 && index < jy_json_count(array) ? json[array - 1].items[index] : 0;
}
const char* jy_json_text(int value) { return value ? json[value - 1].text.c_str() : ""; }
int jy_json_truth(int value) { return value && json[value - 1].flag; }
int jy_json_member(int object, const char* name) {
    for (const auto& [key, value] : json[object - 1].members) {
        if (key == name) return value;
    }
    return 0;
}

int jy_origin(int id) {
    auto& node = nodes[id - 1];
    if (node.origin) return node.origin;
    auto& source = source_at(node.start);
    if (!source.origin_path) {
        source.origin_path = jy_json_string(source.physical.empty()
            ? "<stdin>" : source.physical.c_str());
    }

    int span = jy_push(jy_array(), source.origin_path);
    for (int offset : {node.start, node.end}) {
        auto [line, column] = location(source, offset);
        auto first = std::lower_bound(source.supplementary.begin(), source.supplementary.end(),
                                      source.lines[line - 1]);
        auto last = std::lower_bound(first, source.supplementary.end(), offset);
        int utf16_column = column - 1 + static_cast<int>(last - first);
        jy_push(span, json_add({.kind = JsonKind::integer, .number = line - 1}));
        jy_push(span, json_add({.kind = JsonKind::integer, .number = utf16_column}));
    }
    node.origin = span;
    return span;
}

namespace {
bool add_source(std::filesystem::path path, std::string display, std::string bytes, int site) {
    constexpr int max_source_bytes = std::numeric_limits<int>::max() - 8;
    std::size_t start = sources.empty() ? 0 : sources.back().start + sources.back().bytes.size() + 1;
    if (sources.size() == 256 || start > max_source_bytes || bytes.size() > max_source_bytes - start) {
        return jy_error(site, "source graph exceeds size limit");
    }
    std::vector<int> lines{static_cast<int>(start)}, continuations, supplementary;
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        unsigned char byte = bytes[i];
        if (byte == '\n') lines.push_back(static_cast<int>(start + i + 1));
        if ((byte & 0xc0) == 0x80) continuations.push_back(static_cast<int>(start + i));
        if (byte >= 0xf0 && byte <= 0xf4) supplementary.push_back(static_cast<int>(start + i));
    }
    active_source = sources.size();
    if (!path.empty()) source_paths.emplace(path.string(), active_source);
    sources.push_back({std::move(path), std::move(display), std::move(bytes),
                       static_cast<int>(start), std::move(lines), std::move(continuations),
                       std::move(supplementary)});
    return true;
}

int read_source(bool only_tokens = false, bool repl = false) {
    auto& source = sources[active_source];
    cursor = static_cast<int>(tokens.size());
    lexing = true;
    int lexed = jy_lex();
    lexing = false;
    if (!lexed) return 0;
    if (only_tokens) return 1;
    int root = repl ? jy_repl_program() : jy_program();
    if (!root) return 0;
    nodes[root - 1].start = source.start;

    // Long chains can build a deep tree even with bounded parser recursion.
    std::vector<std::pair<int, int>> pending{{root, 1}};
    while (!pending.empty()) {
        auto [id, depth] = pending.back();
        pending.pop_back();
        const auto& node = nodes[id - 1];
        if (depth > 256) {
            return jy_error(node.start, "AST exceeds nesting limit");
        }
        for (int child : node.children) pending.emplace_back(child, depth + 1);
    }
    source.root = root;
    return root;
}
}

int jy_import_source(int site, const char* name) {
    auto path = source_at(jy_node_start(site)).physical.parent_path() / name;
    std::string_view spelling(name);
    if (spelling.starts_with("std:")) {
        auto package = spelling.substr(4);
        const char* root = std::getenv("JYML_STDLIB");
        if (!root || package.empty() || !std::all_of(package.begin(), package.end(), [](char c) {
            return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                   (c >= '0' && c <= '9') || c == '_';
        })) return jy_error(jy_node_start(site), "invalid standard library import");
        path = std::filesystem::path(root) / package / "main.jyml";
    }
    std::error_code error;
    path = std::filesystem::canonical(path, error);
    if (error || path.extension() != ".jyml") {
        return jy_error(jy_node_start(site), jy_join("cannot import JyML source ", name));
    }
    auto existing = source_paths.find(path.string());
    if (existing != source_paths.end()) return sources[existing->second].root;
    if (!std::filesystem::is_regular_file(path, error)) {
        return jy_error(jy_node_start(site), jy_join("import is not a regular file: ", name));
    }
    std::ifstream input(path, std::ios::binary);
    if (!input) return jy_error(jy_node_start(site), jy_join("cannot read import ", name));
    std::string bytes;
    try {
        bytes.assign(std::istreambuf_iterator<char>(input), {});
    } catch (const std::ios_base::failure&) {
        return jy_error(jy_node_start(site), jy_join("cannot read import ", name));
    }
    if (!add_source(path, path.string(), std::move(bytes), jy_node_start(site))) return 0;
    return read_source();
}

int main(int argc, char** argv) {
    std::string_view mode = argc >= 2 ? argv[1] : "--ast";
    std::string display = argc >= 3 ? argv[2] : "";
    bool repl = mode == "--repl";
    int repl_slots = 0;
    if (repl) {
        std::string_view slots = argc >= 4 ? argv[3] : "";
        auto [end, status] = std::from_chars(slots.data(), slots.data() + slots.size(), repl_slots);
        if (status != std::errc{} || end != slots.data() + slots.size() || repl_slots < 0) {
            std::cerr << "invalid REPL slot count\n";
            return 2;
        }
    }
    std::error_code error;
    auto physical = std::filesystem::canonical(display, error);
    if (error && !display.empty()) physical = std::filesystem::absolute(display).lexically_normal();
    std::string bytes(std::istreambuf_iterator<char>(std::cin), {});
    if (!add_source(physical, display, std::move(bytes), 0)) {
        std::cerr << display << ":1:1: " << error_message << '\n';
        return 1;
    }
    int root = read_source(mode == "--tokens", repl);
    if (!root) return fail();
    int parsed_root = root;
    if (mode == "--tokens") {
        json_tokens();
        return 0;
    }
    if (mode == "--ast") {
        json_node(root);
    } else {
        root = repl ? jy_link_repl(root) : jy_link(root);
        if (!root || !jy_infer(root) || !jy_check_signatures()) return fail();
        if (mode == "--typed") {
            TypeGraph types;
            std::cout << "{\"tree\":";
            json_node(root, &types);
            std::cout << ",\"types\":";
            types.write();
            std::cout << ",\"sources\":";
            json_sources();
            std::cout << '}';
        } else {
            int unit = repl ? jy_lower_repl(root, repl_slots) : jy_lower(root);
            if (!unit) return fail();
            bool optimize = argc >= 4 && std::string_view(argv[3]) == "-O2";
            unit = jy_normalize(unit, optimize);
            std::cout << "{\"unit\":";
            json_write(unit);
            std::cout << ",\"aliases\":";
            json_write(jy_lower_aliases());
            std::cout << ",\"sources\":";
            json_sources();
            if (repl) {
                TypeGraph types;
                std::cout << ",\"slots\":" << jy_lower_repl_slots() << ",\"results\":";
                json_write(jy_lower_repl_results());
                std::cout << ",\"tree\":";
                json_node(root, &types);
                std::cout << ",\"types\":";
                types.write();
                std::cout << ",\"phrases\":[";
                for (int i = 0; i < jy_count(parsed_root); ++i) {
                    if (i) std::cout << ',';
                    std::cout << jy_node_start(jy_at(parsed_root, i));
                }
                std::cout << ']';
            }
            std::cout << '}';
        }
    }
    std::cout << '\n';
}
