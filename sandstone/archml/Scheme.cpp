#include "Scheme.hpp"
#include "SchemeSource.hpp"
#include "s7.h"
#include <charconv>
#include <mutex>

namespace sandstone::archml {
namespace {
std::size_t invalid_utf8(std::string_view text) {
    for (std::size_t i = 0; i < text.size();) {
        const auto start = i;
        const auto first = static_cast<unsigned char>(text[i++]);
        if (first < 0x80) continue;
        unsigned count = 0, value = 0, minimum = 0;
        if (first >= 0xc2 && first <= 0xdf) { count = 1; value = first & 0x1f; minimum = 0x80; }
        else if (first >= 0xe0 && first <= 0xef) { count = 2; value = first & 0x0f; minimum = 0x800; }
        else if (first >= 0xf0 && first <= 0xf4) { count = 3; value = first & 7; minimum = 0x10000; }
        else return start;
        if (text.size() - i < count) return start;
        while (count--) {
            const auto next = static_cast<unsigned char>(text[i++]);
            if ((next & 0xc0) != 0x80) return start;
            value = (value << 6) | (next & 0x3f);
        }
        if (value < minimum || value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff)) return start;
    }
    return std::string_view::npos;
}

constexpr std::string_view separators = "()\"; \t\r\n";
enum class TokenKind { Open, Close, Atom, String };
struct Token {
    TokenKind kind;
    std::size_t offset;
    std::string_view spelling;
};

struct Source {
    std::string_view text;
    const std::string &name;
    std::vector<std::size_t> lines{0};
    std::vector<Token> tokens;
    std::string scheme;

    Source(std::string_view input, const std::string &name) : text(input), name(name) {
        for (std::size_t i = 0; i < text.size(); ++i)
            if (text[i] == '\n') lines.push_back(i + 1);
        if (const auto offset = text.find('\0'); offset != text.npos)
            fail(offset, "NUL byte in source");
        if (const auto offset = invalid_utf8(text); offset != text.npos)
            fail(offset, "source is not valid UTF-8");
    }

    Location location(std::size_t offset) const {
        const auto line = std::upper_bound(lines.begin(), lines.end(), offset) - lines.begin();
        return {offset, static_cast<std::size_t>(line), offset - lines[line - 1] + 1};
    }

    [[noreturn]] void fail(std::size_t offset, const char *message) const {
        throw Error(name, location(offset), message);
    }

    // Keep ArchML v1's original spelling and source positions. Some atoms
    // (e.g. UINT64_MAX in decimal or a lone dot) have a different meaning to
    // s7's reader. A harmless symbol stands in for those while reading.
    void atom(std::string_view spelling) {
        const auto first = spelling.front();
        auto numeric = spelling;
        if (numeric.starts_with('+') || numeric.starts_with('-')) numeric.remove_prefix(1);
        if (!numeric.empty() && numeric.front() >= '0' && numeric.front() <= '9') {
            s7_int integer;
            const auto result = std::from_chars(numeric.data(), numeric.data() + numeric.size(), integer);
            if (result.ec != std::errc{} || result.ptr != numeric.data() + numeric.size()) {
                scheme += "_archml_atom";
                return;
            }
        }
        if (spelling == "." || (first == '#' && spelling != "#t" && spelling != "#f") ||
            first == '\'' || first == '`' || first == ',' || first == '\f' || first == '\v') {
            scheme += "_archml_atom";
            return;
        }
        scheme += spelling;
    }

    std::size_t string(std::size_t start) {
        scheme += '"';
        for (std::size_t i = start + 1; i < text.size(); ++i) {
            const char c = text[i];
            if (c == '\n' || c == '\r') break;
            scheme += c;
            if (c == '"') return i + 1;
            if (c != '\\') continue;
            if (++i == text.size()) break;
            switch (text[i]) {
            case 'r': scheme += "x0d"; break;
            case 'b': scheme += "x08"; break;
            case 'f': scheme += "x0c"; break;
            case 'n': case 't': case '"': case '\\': scheme += text[i]; break;
            case 'x':
                if (text.size() - i < 3 ||
                    text.substr(i + 1, 2).find_first_not_of("0123456789abcdefABCDEF") != text.npos)
                    fail(start, "expected two hexadecimal digits after \\x");
                scheme += text.substr(i, 3);
                i += 2;
                break;
            default: fail(start, "unknown string escape");
            }
        }
        fail(start, "invalid ArchML syntax: unterminated string");
    }

    void scan() {
        scheme.reserve(text.size());
        unsigned depth = 0;
        for (std::size_t i = 0; i < text.size();) {
            const auto start = i;
            switch (text[i]) {
            case ' ': case '\t': case '\r': case '\n': ++i; continue;
            case ';':
                i = text.find_first_of("\r\n", i);
                if (i == text.npos) i = text.size();
                continue;
            default: break;
            }
            if (depth == 0 && !tokens.empty())
                fail(i, "invalid ArchML syntax: trailing input");
            if (depth >= 512) fail(i, "ArchML nesting limit exceeded");
            TokenKind kind;
            switch (text[i]) {
            case '(':
                kind = TokenKind::Open;
                ++depth;
                scheme += text[i++];
                break;
            case ')':
                if (depth == 0) fail(i, "invalid ArchML syntax: unexpected ')'");
                kind = TokenKind::Close;
                --depth;
                scheme += text[i++];
                break;
            case '"':
                kind = TokenKind::String;
                i = string(i);
                break;
            default:
                kind = TokenKind::Atom;
                i = text.find_first_of(separators, i);
                if (i == text.npos) i = text.size();
                atom(text.substr(start, i - start));
                break;
            }
            tokens.push_back({kind, start, text.substr(start, i - start)});
            scheme += ' ';
        }
        if (depth != 0 || tokens.empty()) fail(text.size(), "invalid ArchML syntax: expected one form");
    }

    Node lower(s7_scheme *sc, s7_pointer value, std::size_t &next) const {
        if (next == tokens.size()) fail(text.size(), "invalid ArchML syntax");
        const auto &token = tokens[next++];
        Node node;
        node.location = location(token.offset);
        switch (token.kind) {
        case TokenKind::Open:
            node.kind = Node::Kind::List;
            for (; s7_is_pair(value); value = s7_cdr(value))
                node.children.push_back(lower(sc, s7_car(value), next));
            if (!s7_is_null(sc, value) || next == tokens.size() || tokens[next++].kind != TokenKind::Close)
                fail(token.offset, "invalid ArchML syntax: expected a proper list");
            break;
        case TokenKind::Close: fail(token.offset, "invalid ArchML syntax");
        case TokenKind::Atom:
            if (s7_is_pair(value) || s7_is_null(sc, value) || s7_is_string(value))
                fail(token.offset, "invalid ArchML syntax: expected an atom");
            node.text = token.spelling;
            break;
        case TokenKind::String:
            if (!s7_is_string(value)) fail(token.offset, "invalid ArchML string syntax");
            node.kind = Node::Kind::String;
            node.text.assign(s7_string(value), s7_string_length(value));
            if (invalid_utf8(node.text) != node.text.npos)
                fail(token.offset, "string is not valid UTF-8");
            break;
        }
        return node;
    }
};

s7_scheme *make_interpreter() {
    auto *sc = s7_init();
    if (!sc) throw std::bad_alloc();
    s7_eval_c_string(sc, archml_scheme_source);
    return sc;
}

// s7 4.14 has no interpreter destruction API. The two process-wide
// interpreters share a lock because this release has global runtime state.
std::mutex interpreter_mutex;

class ErrorPort {
    s7_scheme *sc_;
    s7_pointer port_, previous_;
    unsigned saved_port_, saved_previous_;
public:
    explicit ErrorPort(s7_scheme *sc)
        : sc_(sc), port_(s7_open_output_string(sc)), previous_(s7_set_current_error_port(sc, port_)),
          saved_port_(s7_gc_protect(sc, port_)), saved_previous_(s7_gc_protect(sc, previous_)) {}
    ~ErrorPort() {
        s7_set_current_error_port(sc_, previous_);
        s7_close_output_port(sc_, port_);
        s7_gc_unprotect_at(sc_, saved_port_);
        s7_gc_unprotect_at(sc_, saved_previous_);
    }
    const char *message() const { return s7_get_output_string(sc_, port_); }
};

Node lower_result(s7_scheme *sc, s7_pointer value, const Source &source, unsigned depth = 0) {
    if (depth >= 512) source.fail(0, "ArchML nesting limit exceeded");
    Node node;
    if (s7_is_pair(value) || s7_is_null(sc, value)) {
        node.kind = Node::Kind::List;
        if (s7_is_pair(value) && s7_list_length(sc, value) <= 0)
            source.fail(0, "Scheme result must contain only proper, acyclic lists");
        for (; s7_is_pair(value); value = s7_cdr(value))
            node.children.push_back(lower_result(sc, s7_car(value), source, depth + 1));
    } else if (s7_is_string(value)) {
        node.kind = Node::Kind::String;
        node.text.assign(s7_string(value), s7_string_length(value));
        if (invalid_utf8(node.text) != node.text.npos) source.fail(0, "string is not valid UTF-8");
    } else if (s7_is_symbol(value)) {
        node.text = s7_symbol_name(value);
        if (node.text.empty() || node.text.find_first_of(separators) != node.text.npos ||
            invalid_utf8(node.text) != node.text.npos)
            source.fail(0, "Scheme symbol is not representable as an ArchML atom");
    } else if (s7_is_integer(value)) {
        node.text = std::to_string(s7_integer(value));
    } else if (s7_is_boolean(value)) {
        node.text = value == s7_t(sc) ? "#t" : "#f";
    } else {
        source.fail(0, "Scheme result must contain only lists, symbols, strings, integers or booleans");
    }
    return node;
}
} // namespace

Node read_scheme(std::string_view text, const std::string &name) {
    Source source(text, name);
    source.scan();
    std::lock_guard lock(interpreter_mutex);
    static auto *sc = make_interpreter();
    ErrorPort errors(sc);
    const auto port = s7_open_input_string(sc, source.scheme.c_str());
    auto form = s7_read(sc, port);
    s7_close_input_port(sc, port);
    // Only the ArchML declaration macro is evaluated. Arbitrary Scheme
    // applications in a document remain inert, including in canonical input.
    if (source.tokens.size() > 1 && source.tokens[0].kind == TokenKind::Open &&
        source.tokens[1].kind == TokenKind::Atom && source.tokens[1].spelling == "archml" &&
        s7_is_pair(form))
        form = s7_eval(sc, form, s7_rootlet(sc));
    if (*errors.message() || form == s7_eof_object(sc))
        source.fail(source.tokens.front().offset, "invalid ArchML syntax");
    std::size_t next = 0;
    auto result = source.lower(sc, form, next);
    if (next != source.tokens.size()) source.fail(source.tokens[next].offset, "invalid ArchML syntax");
    return result;
}

Node eval_scheme(std::string_view text, const std::string &name) {
    Source source(text, name);
    const std::string input(text);
    std::lock_guard lock(interpreter_mutex);
    static auto *sc = make_interpreter();
    ErrorPort errors(sc);
    const auto port = s7_open_input_string(sc, input.c_str());
    const auto saved_port = s7_gc_protect(sc, port);
    const auto form = s7_read(sc, port);
    const auto saved_form = s7_gc_protect(sc, form);
    const bool trailing = !*errors.message() && s7_read(sc, port) != s7_eof_object(sc);
    s7_close_input_port(sc, port);
    s7_gc_unprotect_at(sc, saved_port);
    if (*errors.message() || form == s7_eof_object(sc) || trailing) {
        s7_gc_unprotect_at(sc, saved_form);
        if (*errors.message()) throw Error(name, {}, errors.message());
        source.fail(0, "expected exactly one Scheme expression");
    }
    const auto env = s7_sublet(sc, s7_rootlet(sc), s7_nil(sc));
    const auto result = s7_eval(sc, form, env);
    s7_gc_unprotect_at(sc, saved_form);
    if (*errors.message()) throw Error(name, {}, errors.message());
    return lower_result(sc, result, source);
}
}
