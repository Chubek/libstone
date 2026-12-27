#pragma once

// A small, independent Scheme frontend on the Shiba30 language-provider ABI.
// No C grammar, preprocessor, type rules, or executable runtime are involved.
#include <shiba30.h>
#include <shiba30_diag.h>
#include <shiba30_semantic.h>
#include <shiba30_repair.h>
#include <algorithm>
#include <cstddef>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace shiba30::frontend {
namespace scheme_detail {
using std::size_t;
using std::string;
using std::string_view;
using Ids = std::vector<sh_id>;
inline constexpr size_t input_limit = 4 * 1024 * 1024;
inline constexpr size_t token_limit = 200000;
inline constexpr size_t nesting_limit = 128;
inline constexpr size_t spelling_limit = 4096;
inline constexpr size_t visible_limit = 256;

struct Failure : std::runtime_error {
    size_t begin, end;
    bool missing_close;
    Failure(string message, size_t b, size_t e, bool close = false)
        : std::runtime_error(std::move(message)), begin(b), end(e), missing_close(close) {}
};

inline void require(sh_context* ctx, bool ok, const char* message) {
    if (!ok) {
        const auto* error = sh_error(ctx);
        throw std::runtime_error(error && *error ? error : message);
    }
}
inline sh_id add(sh_context* ctx, sh_tree tree, const string& kind, const string& text,
                 size_t begin, size_t end, const Ids& children = {}) {
    sh_node n{kind.c_str(), text.c_str(), begin, end,
              children.empty() ? nullptr : children.data(), children.size()};
    const auto id = sh_add(ctx, tree, &n);
    require(ctx, id != SH_NONE, "cannot create Scheme syntax node");
    return id;
}
struct Node {
    string kind, text;
    size_t begin, end;
    Ids children;
};
inline Node get(sh_context* ctx, sh_id id) {
    sh_node n{};
    require(ctx, sh_get(ctx, SH_AST, id, &n) != 0, "missing Scheme AST node");
    Node copy{n.kind, n.text ? n.text : "", n.begin, n.end, {}};
    if (n.count) copy.children.assign(n.children, n.children + n.count);
    return copy;
}

enum class TokenKind {
    whitespace, comment, left, right, vector_left, quote, dot,
    identifier, integer, rational, real, boolean, string, character, eof
};
struct Token { TokenKind kind; size_t begin, end; };

inline bool space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v'; }
inline bool digit(char c) { return c >= '0' && c <= '9'; }
inline bool alpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
inline bool hex(char c) { return digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
inline bool delimiter(char c) {
    return space(c) || c == '(' || c == ')' || c == '"' || c == ';' || c == '\'' ||
           c == '`' || c == ',' || c == '|';
}
inline bool initial(char c) {
    return alpha(c) || string_view("!$%&*/:<=>?^_~+-").find(c) != string_view::npos;
}
inline bool subsequent(char c) { return initial(c) || digit(c) || c == '.' || c == '@'; }

inline std::optional<TokenKind> number_kind(string_view text) {
    size_t i = 0;
    if (!text.empty() && (text[0] == '+' || text[0] == '-')) ++i;
    size_t first = i;
    while (i < text.size() && digit(text[i])) ++i;
    const bool whole = i > first;
    if (i == text.size()) return whole ? std::optional{TokenKind::integer} : std::nullopt;
    if (whole && text[i] == '/') {
        ++i;
        const auto start = i;
        bool nonzero = false;
        while (i < text.size() && digit(text[i])) { nonzero |= text[i] != '0'; ++i; }
        if (i == text.size() && i != start && nonzero) return TokenKind::rational;
        return {};
    }
    bool dot = false, fraction = false, exponent = false;
    if (text[i] == '.') {
        dot = true; ++i;
        first = i;
        while (i < text.size() && digit(text[i])) ++i;
        fraction = i != first;
    }
    if (!whole && !fraction) return {};
    if (i < text.size() && (text[i] == 'e' || text[i] == 'E')) {
        exponent = true; ++i;
        if (i < text.size() && (text[i] == '+' || text[i] == '-')) ++i;
        first = i;
        while (i < text.size() && digit(text[i])) ++i;
        if (i == first) return {};
    }
    if (i == text.size() && (dot || exponent)) return TokenKind::real;
    return {};
}

inline void validate_utf8(string_view source) {
    for (size_t i = 0; i < source.size();) {
        const size_t start = i;
        const auto c = static_cast<unsigned char>(source[i++]);
        if (!c) throw Failure("NUL is not Scheme source text", start, i);
        if (c < 0x80) continue;
        unsigned n = 0, value = 0, min = 0;
        if (c >= 0xc2 && c <= 0xdf) { n = 1; value = c & 31; min = 0x80; }
        else if (c >= 0xe0 && c <= 0xef) { n = 2; value = c & 15; min = 0x800; }
        else if (c >= 0xf0 && c <= 0xf4) { n = 3; value = c & 7; min = 0x10000; }
        else throw Failure("invalid UTF-8", start, i);
        if (source.size() - i < n) throw Failure("truncated UTF-8", start, source.size());
        for (unsigned j = 0; j < n; ++j) {
            const auto part = static_cast<unsigned char>(source[i++]);
            if ((part & 0xc0) != 0x80) throw Failure("invalid UTF-8 continuation", start, i);
            value = (value << 6) | (part & 63);
        }
        if (value < min || value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff))
            throw Failure("invalid Unicode scalar", start, i);
    }
}

class Lexer {
    string_view source;
    size_t i = 0;
    std::vector<Token> tokens;
    bool ahead(string_view s) const { return source.substr(i, s.size()) == s; }
    void emit(TokenKind k, size_t begin) {
        if (tokens.size() >= token_limit) throw Failure("Scheme token limit exceeded", begin, i);
        tokens.push_back({k, begin, i});
    }
    void quoted_string(size_t begin) {
        ++i;
        while (i < source.size() && source[i] != '"') {
            if (source[i++] != '\\') continue;
            if (i == source.size()) throw Failure("unfinished string escape", begin, i);
            const auto esc = source[i++];
            if (string_view("abtnr\"\\|").find(esc) != string_view::npos) continue;
            if (esc == 'x') {
                const auto digits = i;
                unsigned value = 0;
                while (i < source.size() && hex(source[i])) {
                    const char c = source[i++];
                    const unsigned d = digit(c) ? c-'0' : (c >= 'a' ? c-'a'+10 : c-'A'+10);
                    if (value > (0x10ffffu - d)/16u)
                        throw Failure("string escape is outside Unicode", digits, i);
                    value = 16u * value + d;
                }
                if (i == digits || i == source.size() || source[i] != ';')
                    throw Failure("expected hexadecimal string escape ending in ';'", digits, i);
                if (value >= 0xd800 && value <= 0xdfff)
                    throw Failure("string escape is not a Unicode scalar", digits, i);
                ++i;
                continue;
            }
            throw Failure("unsupported string escape", i-2, i);
        }
        if (i == source.size()) throw Failure("unterminated string", begin, i);
        ++i;
        if (i < source.size() && !delimiter(source[i]))
            throw Failure("expected delimiter after string", i, i+1);
        emit(TokenKind::string, begin);
    }
    void character(size_t begin) {
        i += 2;
        if (i == source.size()) throw Failure("missing character literal", begin, i);
        if (delimiter(source[i])) ++i;
        else while (i < source.size() && !delimiter(source[i])) ++i;
        const auto text = source.substr(begin + 2, i - begin - 2);
        // Accept named ASCII controls, single UTF-8 scalar or #\xNN.
        const bool scalar = !text.empty() && (static_cast<unsigned char>(text.front()) < 128
            ? text.size() == 1
            : std::count_if(text.begin(), text.end(), [](char c){
                return (static_cast<unsigned char>(c)&0xc0) != 0x80;
              }) == 1);
        bool named = false;
        for (auto name : {"alarm", "backspace", "delete", "escape", "newline",
                          "null", "return", "space", "tab"}) named |= text == name;
        bool hexadecimal = text.size() > 1 && text[0] == 'x';
        if (hexadecimal) {
            unsigned value = 0;
            for (size_t p = 1; p < text.size(); ++p) {
                char c = text[p];
                if (!hex(c)) { hexadecimal = false; break; }
                unsigned d = digit(c) ? c-'0' : (c >= 'a' ? c-'a'+10 : c-'A'+10);
                if (value > (0x10ffffu-d)/16u) { hexadecimal = false; break; }
                value = value * 16u + d;
            }
            if (value >= 0xd800 && value <= 0xdfff) hexadecimal = false;
        }
        if (!scalar && !named && !hexadecimal)
            throw Failure("malformed character literal", begin, i);
        if (i < source.size() && !delimiter(source[i]))
            throw Failure("expected delimiter after character", i, i+1);
        emit(TokenKind::character, begin);
    }
    void atom(size_t begin) {
        while (i < source.size() && !delimiter(source[i])) ++i;
        auto text = source.substr(begin, i-begin);
        if (text.size() > spelling_limit) throw Failure("Scheme token spelling limit exceeded", begin, i);
        if (text == ".") { emit(TokenKind::dot, begin); return; }
        if (text == "#t" || text == "#f" || text == "#true" || text == "#false") {
            emit(TokenKind::boolean, begin); return;
        }
        if (auto k = number_kind(text)) { emit(*k, begin); return; }
        if (text == "..." || (!text.empty() && initial(text[0]) &&
                             std::all_of(text.begin()+1, text.end(), subsequent))) {
            // A sign followed by a digit or dot+digit denotes a number;
            // malformed numeric spellings must not turn into identifiers.
            if (text.size() > 1 && (text[0] == '+' || text[0] == '-') &&
                (digit(text[1]) || (text.size()>2 && text[1]=='.' && digit(text[2]))))
                throw Failure("malformed or unsupported numeric literal", begin, i);
            emit(TokenKind::identifier, begin); return;
        }
        throw Failure("unsupported or malformed Scheme token", begin, i);
    }
public:
    explicit Lexer(string_view text) : source(text) {}
    std::vector<Token> run() {
        if (source.size() > input_limit) throw Failure("Scheme input limit exceeded", 0, source.size());
        validate_utf8(source);
        while (i < source.size()) {
            const auto begin = i;
            const char c = source[i];
            if (space(c)) {
                do { ++i; } while (i < source.size() && space(source[i]));
                emit(TokenKind::whitespace, begin);
            } else if (c == ';') {
                while (i < source.size() && source[i] != '\n' && source[i] != '\r') ++i;
                emit(TokenKind::comment, begin);
            } else if (ahead("#|")) {
                size_t depth = 1; i += 2;
                while (i < source.size() && depth) {
                    if (ahead("#|")) {
                        if (++depth > nesting_limit) throw Failure("block-comment depth exceeded", begin, i+2);
                        i += 2;
                    } else if (ahead("|#")) { i += 2; --depth; }
                    else ++i;
                }
                if (depth) throw Failure("unterminated block comment", begin, i);
                emit(TokenKind::comment, begin);
            } else if (ahead("#(")) { i += 2; emit(TokenKind::vector_left, begin); }
            else if (ahead("#\\")) character(begin);
            else if (c == '(') { ++i; emit(TokenKind::left, begin); }
            else if (c == ')') { ++i; emit(TokenKind::right, begin); }
            else if (c == '\'') { ++i; emit(TokenKind::quote, begin); }
            else if (c == '"') quoted_string(begin);
            else if (c == '`' || c == ',' || c == '|' || ahead("#;"))
                throw Failure("unsupported reader syntax", begin, begin + 1);
            else atom(begin);
        }
        tokens.push_back({TokenKind::eof, i, i});
        return std::move(tokens);
    }
};

enum class DatumKind { atom, list, vector, quotation };
struct Datum {
    DatumKind kind = DatumKind::atom;
    size_t first = 0, last = 0; // token interval [first,last)
    bool dotted = false; // last child is the dotted tail when true
    std::vector<Datum> children;
};

class Reader {
    const std::vector<Token>& tokens;
    size_t i = 0;
    void skip() {
        while (tokens[i].kind == TokenKind::whitespace || tokens[i].kind == TokenKind::comment) ++i;
    }
    [[noreturn]] void error(string msg, bool close = false) const {
        const auto& t = tokens[i];
        throw Failure(std::move(msg), t.begin, t.end, close);
    }
    Datum read(size_t depth) {
        skip();
        if (depth > nesting_limit) error("Scheme datum nesting limit exceeded");
        Datum d;
        d.first = i;
        const auto k = tokens[i].kind;
        if (k == TokenKind::left || k == TokenKind::vector_left) {
            d.kind = k == TokenKind::left ? DatumKind::list : DatumKind::vector;
            ++i;
            skip();
            while (tokens[i].kind != TokenKind::right) {
                if (tokens[i].kind == TokenKind::eof) error("expected ')' before end of input", true);
                if (tokens[i].kind == TokenKind::dot) {
                    if (d.kind != DatumKind::list || d.children.empty()) error("misplaced dotted tail");
                    ++i;
                    d.dotted = true;
                    d.children.push_back(read(depth+1));
                    skip();
                    if (tokens[i].kind != TokenKind::right)
                        error("expected ')' immediately after dotted tail", tokens[i].kind == TokenKind::eof);
                    break;
                }
                d.children.push_back(read(depth+1));
                skip();
            }
            ++i;
        } else if (k == TokenKind::quote) {
            d.kind = DatumKind::quotation;
            ++i;
            d.children.push_back(read(depth+1));
        } else if (k == TokenKind::eof || k == TokenKind::right || k == TokenKind::dot) {
            error("expected Scheme datum");
        } else ++i;
        d.last = i;
        return d;
    }
public:
    explicit Reader(const std::vector<Token>& t) : tokens(t) {}
    std::vector<Datum> program() {
        std::vector<Datum> ds;
        skip();
        while (tokens[i].kind != TokenKind::eof) { ds.push_back(read(1)); skip(); }
        return ds;
    }
};

inline bool keyword(string_view s) {
    static constexpr string_view names[] = {
        "quote","quasiquote","unquote","unquote-splicing","lambda","define","define-values",
        "define-syntax","syntax-rules","let-syntax","letrec-syntax","define-record-type",
        "define-library","include","include-ci","import","export","cond-expand",
        "if","begin","set!","let","let*","letrec","letrec*","let-values","let*-values",
        "cond","else","=>","case","do","delay","delay-force","and","or","guard","parameterize"
    };
    return std::find(std::begin(names), std::end(names), s) != std::end(names);
}

class Builder {
    sh_context* ctx;
    string_view source;
    const std::vector<Token>& tokens;
    enum class Position { expression, top_level, body };
    string_view word(const Datum& d) const {
        if (d.kind != DatumKind::atom) return {};
        return source.substr(tokens[d.first].begin, tokens[d.first].end-tokens[d.first].begin);
    }
    string_view symbol(const Datum& d) const {
        return d.kind == DatumKind::atom && tokens[d.first].kind == TokenKind::identifier ? word(d) : string_view{};
    }
    size_t start(const Datum& d) const { return tokens[d.first].begin; }
    size_t end(const Datum& d) const { return tokens[d.last-1].end; }
    [[noreturn]] void error(const Datum& d, string message) const {
        throw Failure(std::move(message), start(d), end(d));
    }
    sh_id ast(const Datum& d, const string& kind, const string& text = "", const Ids& children = {}) {
        return add(ctx, SH_AST, "scheme."+kind, text, start(d), end(d), children);
    }
    sh_id binding(const Datum& d, bool rest = false) {
        auto name = symbol(d);
        if (name.empty() || keyword(name)) error(d, "expected non-keyword binding identifier");
        return ast(d, rest ? "rest-binding" : "binding", string(name));
    }
    sh_id formals(const Datum& d, size_t first_parameter = 0) {
        Ids entries;
        if (d.kind == DatumKind::atom && first_parameter == 0) {
            entries.push_back(binding(d, true));
        } else {
            if (d.kind != DatumKind::list) error(d, "expected Scheme formal parameter list");
            if (first_parameter > d.children.size() ||
                (d.dotted && d.children.size() == first_parameter))
                error(d, "missing formal parameter");
            // A signature list's first child is the defined procedure name.
            for (size_t i = first_parameter; i < d.children.size(); ++i)
                entries.push_back(binding(d.children[i], d.dotted && i+1 == d.children.size()));
        }
        return ast(d, "formals", "", entries);
    }
    bool define_form(const Datum& d) const {
        return d.kind == DatumKind::list && !d.children.empty() &&
            symbol(d.children.front()) == "define";
    }
    Ids body(const Datum& d, size_t first) {
        if (first >= d.children.size()) error(d,"expected nonempty body");
        Ids nodes;
        bool had_expression = false;
        for (size_t i = first; i < d.children.size(); ++i) {
            bool def = define_form(d.children[i]);
            if (def && had_expression) error(d.children[i],"internal definitions must precede body expressions");
            had_expression |= !def;
            nodes.push_back(expr(d.children[i], def ? Position::body : Position::expression));
        }
        if (!had_expression) error(d,"body requires a final expression");
        return nodes;
    }
    sh_id datum(const Datum& d) {
        Ids children;
        if (d.kind == DatumKind::quotation) {
            children.push_back(datum(d.children[0]));
            return ast(d,"datum-quote","",children);
        }
        if (d.kind == DatumKind::list || d.kind == DatumKind::vector) {
            for (auto& c : d.children) children.push_back(datum(c));
            return ast(d, d.kind == DatumKind::vector ? "datum-vector" :
                          d.dotted ? "datum-dotted-list" : "datum-list", "", children);
        }
        const auto k = tokens[d.first].kind;
        if (k == TokenKind::identifier) return ast(d,"datum-symbol",string(word(d)));
        return literal(d);
    }
    sh_id literal(const Datum& d) {
        switch(tokens[d.first].kind) {
            case TokenKind::integer: return ast(d,"integer",string(word(d)));
            case TokenKind::rational: return ast(d,"rational",string(word(d)));
            case TokenKind::real: return ast(d,"real",string(word(d)));
            case TokenKind::boolean: return ast(d,"boolean",string(word(d)));
            case TokenKind::string: return ast(d,"string",string(word(d)));
            case TokenKind::character: return ast(d,"character",string(word(d)));
            default: error(d,"expected literal");
        }
    }
    sh_id expr(const Datum& d, Position pos = Position::expression) {
        if (d.kind == DatumKind::atom) {
            if (tokens[d.first].kind != TokenKind::identifier) return literal(d);
            if (keyword(word(d))) error(d,"reserved syntax keyword is not an expression");
            return ast(d,"identifier",string(word(d)));
        }
        if (d.kind == DatumKind::quotation)
            return ast(d,"quote","",Ids{datum(d.children[0])});
        if (d.kind == DatumKind::vector) return datum(d);
        if (d.dotted) error(d,"dotted list is only allowed in quoted data and formals");
        const auto& args = d.children;
        if (args.empty()) error(d,"empty application");
        const auto head = symbol(args[0]);
        auto arity = [&](size_t min, size_t max, string_view form) {
            if (args.size()-1 < min || args.size()-1 > max)
                error(d,"invalid operand count for "+string(form));
        };
        Ids nodes;
        if (head == "quote") {
            arity(1,1,head);
            return ast(d,"quote","",Ids{datum(args[1])});
        }
        if (head == "lambda") {
            arity(2, std::numeric_limits<size_t>::max(), head);
            nodes.push_back(formals(args[1]));
            auto forms = body(d,2);
            nodes.insert(nodes.end(), forms.begin(), forms.end());
            return ast(d,"lambda","",nodes);
        }
        if (head == "define") {
            if (pos == Position::expression) error(d,"define is only allowed at top level or body start");
            arity(2,std::numeric_limits<size_t>::max(),head);
            if (args[1].kind == DatumKind::list) {
                if (args[1].children.empty()) error(args[1],"missing procedure name");
                nodes.push_back(binding(args[1].children.front()));
                Ids lambda{formals(args[1],1)};
                auto forms = body(d,2);
                lambda.insert(lambda.end(),forms.begin(),forms.end());
                nodes.push_back(add(ctx,SH_AST,"scheme.lambda","",start(args[1]),end(d),lambda));
            } else {
                arity(2,2,head);
                nodes.push_back(binding(args[1]));
                nodes.push_back(expr(args[2]));
            }
            return ast(d,"define","",nodes);
        }
        if (head == "if") {
            arity(2,3,head);
            for (size_t i=1;i<args.size();++i) nodes.push_back(expr(args[i]));
            return ast(d,"if","",nodes);
        }
        if (head == "begin" || head == "and" || head == "or") {
            if (head == "begin" && pos != Position::top_level && args.size()==1)
                error(d,"expression begin requires a body");
            for (size_t i=1;i<args.size();++i)
                nodes.push_back(expr(args[i],head == "begin" && pos == Position::top_level ?
                    Position::top_level : Position::expression));
            return ast(d,string(head),"",nodes);
        }
        if (head == "set!") {
            arity(2,2,head);
            if (symbol(args[1]).empty() || keyword(symbol(args[1])))
                error(args[1],"set! requires a variable name");
            nodes.push_back(ast(args[1],"identifier",string(word(args[1]))));
            nodes.push_back(expr(args[2]));
            return ast(d,"set!","",nodes);
        }
        if (head == "let" || head == "let*" || head == "letrec" || head == "letrec*") {
            arity(2,std::numeric_limits<size_t>::max(),head);
            size_t index = 1;
            const bool named = head == "let" && !symbol(args[1]).empty();
            if (named) {
                nodes.push_back(binding(args[index++]));
                arity(3,std::numeric_limits<size_t>::max(),head);
            }
            const auto& bindings = args[index++];
            if (bindings.kind != DatumKind::list || bindings.dotted)
                error(bindings,"expected proper binding list");
            Ids declarations;
            for (const auto& pair: bindings.children) {
                if (pair.kind != DatumKind::list || pair.dotted || pair.children.size()!=2)
                    error(pair,"expected (name initializer) binding");
                Ids entry;
                entry.push_back(binding(pair.children[0]));
                entry.push_back(expr(pair.children[1]));
                declarations.push_back(ast(pair,"binding-init","",entry));
            }
            nodes.push_back(ast(bindings,"bindings","",declarations));
            auto forms=body(d,index);
            nodes.insert(nodes.end(),forms.begin(),forms.end());
            return ast(d,named?"named-let":string(head),"",nodes);
        }
        if (head == "cond") {
            arity(1,std::numeric_limits<size_t>::max(),head);
            for (size_t i=1;i<args.size();++i) {
                const auto& clause=args[i];
                if (clause.kind!=DatumKind::list || clause.dotted || clause.children.empty())
                    error(clause,"expected cond clause");
                const bool otherwise=symbol(clause.children[0])=="else";
                if (otherwise && (i+1!=args.size() || clause.children.size()==1))
                    error(clause,"else must be the final cond clause and have a body");
                Ids expressions;
                for (size_t j=otherwise?1:0;j<clause.children.size();++j) {
                    if (symbol(clause.children[j])=="=>") error(clause.children[j],"cond => clause not supported");
                    expressions.push_back(expr(clause.children[j]));
                }
                nodes.push_back(ast(clause,otherwise?"cond-else":"cond-clause","",expressions));
            }
            return ast(d,"cond","",nodes);
        }
        if (!head.empty() && keyword(head)) error(args[0],"unsupported Scheme form: "+string(head));
        for(auto& c:args) nodes.push_back(expr(c));
        return ast(d,"call","",nodes);
    }
    const char* token_name(TokenKind k) const {
        switch(k) {
            case TokenKind::whitespace: return "whitespace";
            case TokenKind::comment: return "comment";
            case TokenKind::left: return "lparen";
            case TokenKind::right: return "rparen";
            case TokenKind::vector_left: return "vector-prefix";
            case TokenKind::quote: return "quote-prefix";
            case TokenKind::dot: return "dot";
            case TokenKind::identifier: return "identifier";
            case TokenKind::integer: return "integer";
            case TokenKind::rational: return "rational";
            case TokenKind::real: return "real";
            case TokenKind::boolean: return "boolean";
            case TokenKind::string: return "string";
            case TokenKind::character: return "character";
            default: return "eof";
        }
    }
    sh_id token(size_t i) {
        auto t=tokens[i];
        return add(ctx,SH_CST,"scheme.cst."+string(token_name(t.kind)),
                   string(source.substr(t.begin,t.end-t.begin)),t.begin,t.end);
    }
    Ids concrete_children(size_t first,size_t last,const std::vector<Datum>& children) {
        Ids ids;
        size_t cursor=first;
        for(const auto& child:children) {
            for (;cursor<child.first;++cursor) ids.push_back(token(cursor));
            ids.push_back(concrete(child));
            cursor=child.last;
        }
        for(;cursor<last;++cursor) ids.push_back(token(cursor));
        return ids;
    }
    sh_id concrete(const Datum& d) {
        if(d.kind==DatumKind::atom) return token(d.first);
        auto children=concrete_children(d.first,d.last,d.children);
        string kind=d.kind==DatumKind::quotation?"quotation":
                    d.kind==DatumKind::vector?"vector":d.dotted?"dotted-list":"list";
        return add(ctx,SH_CST,"scheme.cst."+kind,"",start(d),end(d),children);
    }
public:
    Builder(sh_context* c,string_view s,const std::vector<Token>& ts):ctx(c),source(s),tokens(ts){}
    void build(const std::vector<Datum>& ds) {
        Ids children;
        for(auto& d:ds) children.push_back(expr(d,Position::top_level));
        auto root=add(ctx,SH_AST,"scheme.program","",0,source.size(),children);
        require(ctx,sh_set_root(ctx,SH_AST,root),"invalid Scheme AST root");
        auto concrete_ids=concrete_children(0,tokens.size()-1,ds);
        root=add(ctx,SH_CST,"scheme.cst.program","",0,source.size(),concrete_ids);
        require(ctx,sh_set_root(ctx,SH_CST,root),"invalid Scheme CST root");
    }
};

inline int parse(sh_context* ctx,const sh_request* request,void*) noexcept {
    try {
        if(!ctx || !request || (!request->data && request->size))
            return sh_fail(ctx,"invalid Scheme input");
        string_view source(request->data ? static_cast<const char*>(request->data) : "",request->size);
        auto tokens=Lexer(source).run();
        auto ds=Reader(tokens).program();
        Builder(ctx,source,tokens).build(ds);
        return 1;
    } catch(const Failure& failure) {
        const char* file=nullptr; size_t line=0;
        sh_location(ctx,failure.begin,&file,&line);
        size_t begin=0,end=0,edit_at=0,edit_end=0;
        bool mapped=sh_source_span(ctx,failure.begin,failure.end,&begin,&end);
        if(failure.missing_close && mapped &&
                sh_source_span(ctx,failure.begin,failure.begin,&edit_at,&edit_end)) {
            sh_diag_edit edit{edit_at,edit_end,")",1};
            sh_diag_fix fix{"Insert missing ')'", &edit, 1, SH_DIAG_MAYBE_INCORRECT};
            sh_diag_details details{};
            details.fixes=&fix; details.fix_count=1;
            if(!sh_diag_report_details(ctx,"scheme.syntax",failure.what(),1,begin,
                                       end,file,line,&details))
                sh_diag_report(ctx,"scheme.syntax",failure.what(),0,0,0,file,line);
        } else if(!sh_diag_report(ctx,"scheme.syntax",failure.what(),mapped,begin,end,file,line))
            sh_diag_report(ctx,"scheme.syntax",failure.what(),0,0,0,file,line);
        return sh_fail(ctx,failure.what());
    } catch(const std::exception& e) { return sh_fail(ctx,e.what()); }
    catch(...) {return sh_fail(ctx,"unknown Scheme parser failure");}
}

struct Primitive {
    string_view name;
    size_t min, max;
    string_view result;
};
inline constexpr auto many = std::numeric_limits<size_t>::max();
inline constexpr Primitive primitives[] = {
    {"+",0,many,"scheme.number"},{"-",1,many,"scheme.number"},{"*",0,many,"scheme.number"},{"/",1,many,"scheme.number"},
    {"=",2,many,"scheme.boolean"},{"<",2,many,"scheme.boolean"},{">",2,many,"scheme.boolean"},
    {"<=",2,many,"scheme.boolean"},{">=",2,many,"scheme.boolean"},{"zero?",1,1,"scheme.boolean"},
    {"positive?",1,1,"scheme.boolean"},{"negative?",1,1,"scheme.boolean"},{"even?",1,1,"scheme.boolean"},
    {"odd?",1,1,"scheme.boolean"},{"abs",1,1,"scheme.number"},{"max",1,many,"scheme.number"},
    {"min",1,many,"scheme.number"},{"modulo",2,2,"scheme.integer"},{"remainder",2,2,"scheme.integer"},
    {"quotient",2,2,"scheme.integer"},{"number?",1,1,"scheme.boolean"},{"integer?",1,1,"scheme.boolean"},
    {"real?",1,1,"scheme.boolean"},{"rational?",1,1,"scheme.boolean"},{"not",1,1,"scheme.boolean"},
    {"boolean?",1,1,"scheme.boolean"},{"eq?",2,2,"scheme.boolean"},{"eqv?",2,2,"scheme.boolean"},
    {"equal?",2,2,"scheme.boolean"},{"cons",2,2,"scheme.pair"},{"car",1,1,"scheme.dynamic"},
    {"cdr",1,1,"scheme.dynamic"},{"caar",1,1,"scheme.dynamic"},{"cadr",1,1,"scheme.dynamic"},
    {"cdar",1,1,"scheme.dynamic"},{"cddr",1,1,"scheme.dynamic"},{"null?",1,1,"scheme.boolean"},
    {"pair?",1,1,"scheme.boolean"},{"list?",1,1,"scheme.boolean"},{"list",0,many,"scheme.list"},
    {"length",1,1,"scheme.integer"},{"append",0,many,"scheme.dynamic"},{"reverse",1,1,"scheme.list"},
    {"list-ref",2,2,"scheme.dynamic"},{"list-tail",2,2,"scheme.dynamic"},{"member",2,3,"scheme.dynamic"},
    {"memq",2,2,"scheme.dynamic"},{"assoc",2,3,"scheme.dynamic"},{"assq",2,2,"scheme.dynamic"},
    {"set-car!",2,2,"scheme.unspecified"},{"set-cdr!",2,2,"scheme.unspecified"},
    {"map",2,many,"scheme.list"},{"for-each",2,many,"scheme.unspecified"},{"apply",2,many,"scheme.dynamic"},
    {"symbol?",1,1,"scheme.boolean"},{"symbol->string",1,1,"scheme.string"},
    {"string->symbol",1,1,"scheme.symbol"},{"string?",1,1,"scheme.boolean"},
    {"string",0,many,"scheme.string"},{"make-string",1,2,"scheme.string"},
    {"string-length",1,1,"scheme.integer"},{"string-ref",2,2,"scheme.character"},
    {"string-append",0,many,"scheme.string"},{"substring",3,3,"scheme.string"},
    {"string=?",2,many,"scheme.boolean"},{"string<?",2,many,"scheme.boolean"},
    {"string->number",1,2,"scheme.dynamic"},{"number->string",1,2,"scheme.string"},
    {"char?",1,1,"scheme.boolean"},{"char=?",2,many,"scheme.boolean"},
    {"char->integer",1,1,"scheme.integer"},{"integer->char",1,1,"scheme.character"},
    {"vector?",1,1,"scheme.boolean"},{"vector",0,many,"scheme.vector"},
    {"make-vector",1,2,"scheme.vector"},{"vector-length",1,1,"scheme.integer"},
    {"vector-ref",2,2,"scheme.dynamic"},{"vector-set!",3,3,"scheme.unspecified"},
    {"vector->list",1,3,"scheme.list"},{"list->vector",1,1,"scheme.vector"},
    {"procedure?",1,1,"scheme.boolean"},{"values",0,many,"scheme.dynamic"},
    {"call-with-values",2,2,"scheme.dynamic"},{"call/cc",1,1,"scheme.dynamic"},
    {"call-with-current-continuation",1,1,"scheme.dynamic"},{"error",1,many,"scheme.dynamic"},
    {"display",1,2,"scheme.unspecified"},{"write",1,2,"scheme.unspecified"},{"newline",0,1,"scheme.unspecified"},
    {"read",0,1,"scheme.dynamic"},{"eof-object?",1,1,"scheme.boolean"}
};
inline const Primitive* primitive(string_view name) {
    for(const auto& p:primitives) if(p.name==name) return &p;
    return nullptr;
}

inline bool valid_symbol(string_view s) {
    if(s.empty() || keyword(s) || s.size()>spelling_limit) return false;
    if(s=="...") return true;
    return initial(s[0]) && std::all_of(s.begin()+1,s.end(),subsequent);
}
inline unsigned edit_distance(string_view a,string_view b) {
    std::vector<unsigned> row(b.size()+1), next(b.size()+1);
    for(size_t j=0;j<=b.size();++j) row[j]=static_cast<unsigned>(j);
    for(size_t i=0;i<a.size();++i) {
        next[0]=static_cast<unsigned>(i+1);
        for(size_t j=0;j<b.size();++j)
            next[j+1]=std::min({row[j+1]+1,next[j]+1,row[j]+unsigned(a[i]!=b[j])});
        row.swap(next);
    }
    return row.back();
}
struct SemanticRejected {};

// Independent dynamic lexical model. No C conversions or type facts are used.
class Semantic {
    sh_context* ctx;
    std::vector<std::map<string,sh_id,std::less<>>> scopes{1};
    bool incomplete=false;
    size_t recursion=0;
    struct Depth {
        Semantic& s;
        explicit Depth(Semantic& x):s(x){++s.recursion;}
        ~Depth(){--s.recursion;}
    };
    void type(sh_id id,string_view name) {
        string spelling(name);
        sh_semantic_type value{spelling.c_str(),0,0,0,0,0};
        require(ctx,sh_semantic_publish_type(ctx,id,&value),"Scheme type publication failed");
    }
    [[noreturn]] void reject(sh_id id,const char* code,const string& msg) {
        require(ctx,sh_semantic_emit(ctx,id,code,msg.c_str(),0),"Scheme diagnostic publication failed");
        throw SemanticRejected{};
    }
    void warn(sh_id id,const char* code,const string& msg) {
        require(ctx,sh_semantic_emit(ctx,id,code,msg.c_str(),1),"Scheme warning publication failed");
    }
    void check_depth(sh_id id) {
        if(recursion>nesting_limit*2) reject(id,"scheme.structure","Scheme AST nesting limit exceeded");
    }
    static string_view short_kind(const Node& n) {
        constexpr string_view prefix="scheme.";
        if(!string_view(n.kind).starts_with(prefix)) return {};
        return string_view(n.kind).substr(prefix.size());
    }
    void shape(sh_id id,const Node& n,size_t min,size_t max) {
        if(n.children.size()<min || n.children.size()>max)
            reject(id,"scheme.structure","invalid Scheme node shape: "+n.kind);
    }
    Node expected(sh_id id,string_view kind) {
        auto n=get(ctx,id);
        if(short_kind(n)!=kind) reject(id,"scheme.structure","expected Scheme "+string(kind)+" node");
        return n;
    }
    std::optional<sh_id> resolve(string_view name) const {
        for(auto scope=scopes.rbegin();scope!=scopes.rend();++scope)
            if(auto i=scope->find(name); i!=scope->end()) return i->second;
        return {};
    }
    std::vector<string> visible() {
        std::set<string,std::less<>> names;
        for(auto scope=scopes.rbegin();scope!=scopes.rend();++scope)
            for(const auto& [name,id]:*scope) {
                (void)id;
                if(names.size()>=visible_limit && !names.contains(name)) {
                    incomplete=true;
                    break;
                }
                names.insert(name);
            }
        for(const auto& p:primitives) {
            if(names.size()>=visible_limit && !names.contains(p.name)) {
                incomplete=true; break;
            }
            names.emplace(p.name);
        }
        return {names.begin(),names.end()};
    }
    void publish_names(sh_id id,const std::vector<string>& names) {
        for(const auto& name:names)
            require(ctx,sh_semantic_publish_visible(ctx,id,name.c_str()),"Scheme scope publication failed");
    }
    [[noreturn]] void unbound(sh_id id,const Node& n,const std::vector<string>& names) {
        string message="unbound Scheme identifier '"+n.text+"'";
        // An explicitly uncertain, unique nearest spelling with guarded source
        // text becomes an attached LibDiag fix candidate. The profile's raw
        // input policy is required; the repair engine never changes the source.
        string nearest;
        unsigned best=3;
        bool tied=false;
        if(!incomplete && n.text.size()>=3 && n.text.size()<=64) {
            for(const auto& name:names) {
                if(name.size()>64) continue;
                auto dist=edit_distance(n.text,name);
                if(dist<best) { best=dist; nearest=name; tied=false; }
                else if(dist==best) tied=true;
            }
        }
        const unsigned threshold=n.text.size()<6 ? 1u : 2u;
        size_t source_size=0;
        const char* data=sh_source(ctx,&source_size);
        size_t physical_begin=0,physical_end=0;
        if(!nearest.empty() && !tied && best<=threshold && data && n.end<=source_size &&
           string_view(data,source_size).substr(n.begin,n.end-n.begin)==n.text &&
           sh_source_span(ctx,n.begin,n.end,&physical_begin,&physical_end)) {
            string label="Replace with visible Scheme name '"+nearest+"'";
            sh_diag_edit edit{physical_begin,physical_end,nearest.data(),nearest.size()};
            sh_diag_fix fix{label.c_str(),&edit,1,SH_DIAG_MAYBE_INCORRECT};
            sh_diag_details details{};
            details.fixes=&fix; details.fix_count=1;
            const char* file=nullptr; size_t line=0; sh_location(ctx,n.begin,&file,&line);
            if(sh_diag_report_details(ctx,"scheme.binding.unbound",message.c_str(),1,physical_begin,physical_end,
                                      file,line,&details))
                throw SemanticRejected{};
        }
        reject(id,"scheme.binding.unbound",message);
    }
    void declare(sh_id id,bool shadow=false) {
        auto n=get(ctx,id);
        auto k=short_kind(n);
        if((k!="binding" && k!="rest-binding") || !n.children.empty() || !valid_symbol(n.text))
            reject(id,"scheme.structure","expected Scheme binding identifier");
        auto& current=scopes.back();
        if(!shadow && current.contains(n.text))
            reject(id,"scheme.binding.duplicate","duplicate Scheme binding '"+n.text+"'");
        current.insert_or_assign(n.text,id);
        type(id,"scheme.dynamic");
    }
    const Primitive* reference(sh_id id,bool assignment=false) {
        auto n=expected(id,"identifier");
        shape(id,n,0,0);
        if(!valid_symbol(n.text)) reject(id,"scheme.structure","invalid Scheme identifier");
        auto names=visible();
        publish_names(id,names);
        if(auto binding=resolve(n.text)) {
            require(ctx,sh_semantic_publish_declaration(ctx,id,*binding),"Scheme binding publication failed");
            type(id,"scheme.dynamic");
            return nullptr;
        }
        if(auto p=primitive(n.text)) {
            if(assignment) reject(id,"scheme.binding.immutable","cannot assign to imported primitive '"+n.text+"'");
            type(id,"scheme.procedure");
            return p;
        }
        unbound(id,n,names);
    }
    bool is_define(sh_id id) { return short_kind(get(ctx,id))=="define"; }
    void predeclare_define(sh_id id) {
        auto n=expected(id,"define");
        shape(id,n,2,2);
        declare(n.children[0]);
    }
    void define(sh_id id) {
        auto n=expected(id,"define");
        shape(id,n,2,2);
        // Initial definition binding has already been published.
        expression(n.children[1]);
        type(id,"scheme.unspecified");
    }
    void top_declarations(sh_id id) {
        Depth depth(*this); check_depth(id);
        auto n=get(ctx,id);
        if(short_kind(n)=="define") predeclare_define(id);
        else if(short_kind(n)=="program" || short_kind(n)=="begin")
            for(auto child:n.children) top_declarations(child);
    }
    void top_form(sh_id id) {
        Depth depth(*this); check_depth(id);
        auto n=get(ctx,id);
        auto k=short_kind(n);
        if(k=="define") define(id);
        else if(k=="program" || k=="begin") {
            for(auto child:n.children) top_form(child);
            type(id,k=="program"?"scheme.module":"scheme.dynamic");
        } else expression(id);
    }
    void body(sh_id owner,const Ids& children,size_t start) {
        if(start>=children.size()) reject(owner,"scheme.structure","empty Scheme body");
        scopes.emplace_back(); // internal definitions denote their own lexical region
        bool expression_seen=false;
        for(size_t i=start;i<children.size();++i) {
            if(is_define(children[i])) {
                if(expression_seen)
                    reject(children[i],"scheme.structure","internal definition after expression");
                predeclare_define(children[i]);
            } else expression_seen=true;
        }
        if(!expression_seen) reject(owner,"scheme.structure","body requires an expression");
        for(size_t i=start;i<children.size();++i) {
            if(is_define(children[i])) define(children[i]); else expression(children[i]);
        }
        scopes.pop_back();
    }
    size_t formals(sh_id id) {
        auto n=expected(id,"formals");
        bool rest_seen=false;
        for(size_t i=0;i<n.children.size();++i) {
            auto formal=get(ctx,n.children[i]);
            auto k=short_kind(formal);
            if(rest_seen || (k=="rest-binding" && i+1!=n.children.size()))
                reject(n.children[i],"scheme.structure","rest parameter must be last");
            declare(n.children[i]);
            if(k=="rest-binding") rest_seen=true;
        }
        type(id,"scheme.formals");
        return rest_seen?many:n.children.size();
    }
    std::pair<sh_id,sh_id> binding_init(sh_id id) {
        auto n=expected(id,"binding-init");
        shape(id,n,2,2);
        expected(n.children[0],"binding");
        type(id,"scheme.binding-initializer");
        return {n.children[0],n.children[1]};
    }
    void let(sh_id id,const Node& n,string_view k) {
        const bool named=k=="named-let";
        const bool sequential=k=="let*";
        const bool recursive=k=="letrec" || k=="letrec*";
        shape(id,n,named?3:2,many);
        auto bindings=expected(n.children[named?1:0],"bindings");
        type(n.children[named?1:0],"scheme.bindings");
        std::vector<std::pair<sh_id,sh_id>> pairs;
        for(auto child:bindings.children) pairs.push_back(binding_init(child));
        // let and named let initializers occur in the enclosing environment;
        // let* initializers see preceding names; letrec predeclares all names.
        if(!sequential && !recursive) for(auto p:pairs) expression(p.second);
        scopes.emplace_back();
        if(named) {
            declare(n.children[0]);
            // The named procedure encloses its parameters; a parameter may
            // shadow the procedure name without being a duplicate binding.
            scopes.emplace_back();
        }
        if(recursive) {
            for(auto p:pairs) declare(p.first);
            for(auto p:pairs) expression(p.second);
        } else if(sequential) {
            for(auto p:pairs) { expression(p.second); declare(p.first,true); }
        } else for(auto p:pairs) declare(p.first);
        body(id,n.children,named?2:1);
        scopes.pop_back();
        if(named) scopes.pop_back();
        type(id,"scheme.dynamic");
    }
    bool single_token(const Node& n,TokenKind expected_kind) {
        try {
            auto tokens=Lexer(n.text).run();
            return tokens.size()==2 && tokens[0].kind==expected_kind &&
                tokens[0].begin==0 && tokens[0].end==n.text.size();
        } catch(const Failure&) { return false; }
    }
    void datum(sh_id id) {
        Depth depth(*this); check_depth(id);
        auto n=get(ctx,id);
        auto k=short_kind(n);
        if(k=="datum-symbol") {
            shape(id,n,0,0);
            if(!single_token(n,TokenKind::identifier))
                reject(id,"scheme.structure","invalid Scheme datum symbol");
            type(id,"scheme.symbol");
        } else if(k=="datum-list" || k=="datum-dotted-list" || k=="datum-vector" || k=="datum-quote") {
            if(k=="datum-dotted-list") shape(id,n,2,many);
            if(k=="datum-quote") shape(id,n,1,1);
            for(auto child:n.children) datum(child);
            type(id,k=="datum-vector"?"scheme.vector":k=="datum-dotted-list"?"scheme.pair":"scheme.list");
        } else if(!literal_type(id,n,k)) reject(id,"scheme.structure","unexpected quoted data node");
    }
    bool literal_type(sh_id id,const Node& n,string_view kind) {
        if(kind=="integer" || kind=="rational" || kind=="real" ||
           kind=="boolean" || kind=="string" || kind=="character") {
            shape(id,n,0,0);
            const auto token=kind=="integer"?TokenKind::integer:
                kind=="rational"?TokenKind::rational:kind=="real"?TokenKind::real:
                kind=="boolean"?TokenKind::boolean:kind=="string"?TokenKind::string:TokenKind::character;
            if(!single_token(n,token)) reject(id,"scheme.structure","malformed Scheme literal");
            type(id,n.kind);
            return true;
        }
        return false;
    }
    void expression(sh_id id) {
        Depth depth(*this);check_depth(id);
        auto n=get(ctx,id);
        auto k=short_kind(n);
        if(literal_type(id,n,k)) return;
        if(k=="identifier") { reference(id); return; }
        if(k=="quote" || k=="datum-vector") {
            if(k=="quote") {
                shape(id,n,1,1);
                datum(n.children[0]);
                type(id,"scheme.datum");
            } else datum(id);
            return;
        }
        if(k=="lambda") {
            shape(id,n,2,many);
            scopes.emplace_back();
            formals(n.children[0]);
            body(id,n.children,1);
            scopes.pop_back();
            type(id,"scheme.procedure");
            return;
        }
        if(k=="let" || k=="let*" || k=="letrec" || k=="letrec*" || k=="named-let") {
            let(id,n,k);return;
        }
        if(k=="set!") {
            shape(id,n,2,2);
            reference(n.children[0],true);
            expression(n.children[1]);
            type(id,"scheme.unspecified");
            return;
        }
        if(k=="call") {
            shape(id,n,1,many);
            auto callee=get(ctx,n.children[0]);
            const Primitive* p=nullptr;
            if(short_kind(callee)=="identifier") p=reference(n.children[0]);
            else expression(n.children[0]);
            for(size_t i=1;i<n.children.size();++i) expression(n.children[i]);
            if(p) {
                auto argc=n.children.size()-1;
                // Scheme is dynamic. Arity errors in unevaluated code are not
                // rejected as static type errors. Emit bounded advisory warnings.
                if(argc<p->min || argc>p->max)
                    warn(id,"scheme.call.arity","possible arity error calling '"+string(p->name)+"'");
                type(id,p->result);
            } else {
                if(short_kind(callee)=="lambda") {
                    shape(n.children[0],callee,2,many);
                    auto formal=get(ctx,callee.children[0]);
                    bool rest=!formal.children.empty() && short_kind(get(ctx,formal.children.back()))=="rest-binding";
                    auto argc=n.children.size()-1;
                    size_t min=formal.children.size()-(rest?1:0);
                    if(argc<min || (!rest && argc>min))
                        warn(id,"scheme.call.arity","possible arity error applying literal lambda");
                } else if(short_kind(callee)=="integer" || short_kind(callee)=="rational" ||
                          short_kind(callee)=="real" || short_kind(callee)=="boolean" ||
                          short_kind(callee)=="string" || short_kind(callee)=="character" ||
                          short_kind(callee)=="quote" || short_kind(callee)=="datum-vector")
                    warn(id,"scheme.call.nonprocedure","possible application of non-procedure literal");
                type(id,"scheme.dynamic");
            }
            return;
        }
        if(k=="cond") {
            shape(id,n,1,many);
            for(size_t i=0;i<n.children.size();++i) {
                auto clause=get(ctx,n.children[i]);
                auto ckind=short_kind(clause);
                if(ckind!="cond-clause" && ckind!="cond-else")
                    reject(n.children[i],"scheme.structure","invalid cond clause");
                if(ckind=="cond-else" && i+1!=n.children.size())
                    reject(n.children[i],"scheme.structure","else must be final cond clause");
                shape(n.children[i],clause,1,many);
                for(auto child:clause.children) expression(child);
                type(n.children[i],"scheme.dynamic");
            }
            type(id,"scheme.dynamic");return;
        }
        if(k=="if" || k=="begin" || k=="and" || k=="or") {
            shape(id,n,k=="if"?2:k=="begin"?1:0,k=="if"?3:many);
            for(auto child:n.children) expression(child);
            type(id,"scheme.dynamic");return;
        }
        reject(id,"scheme.structure","unrecognized executable Scheme node "+n.kind);
    }
public:
    explicit Semantic(sh_context* c):ctx(c){}
    sh_semantic_state run() {
        const auto root=sh_root(ctx,SH_AST);
        expected(root,"program");
        top_declarations(root);
        top_form(root);
        return incomplete?SH_SEMANTIC_INCOMPLETE:SH_SEMANTIC_CHECKED;
    }
};
inline sh_semantic_state semantic(sh_context* ctx,void*) noexcept {
    try {return Semantic(ctx).run();}
    catch(const SemanticRejected&) {return SH_SEMANTIC_INVALID;}
    catch(const std::exception& e){sh_fail(ctx,e.what());return SH_SEMANTIC_INVALID;}
    catch(...){sh_fail(ctx,"unknown Scheme semantic failure");return SH_SEMANTIC_INVALID;}
}

inline string relation(const Node& n,size_t index) {
    if(n.kind=="scheme.program" || n.kind=="scheme.begin") return "form";
    if(n.kind=="scheme.call") return index?"argument":"callee";
    if(n.kind=="scheme.define" || n.kind=="scheme.binding-init")
        return index?"initializer":"declaration";
    if(n.kind=="scheme.lambda") return index?"body":"formals";
    if(n.kind=="scheme.if") return index==0?"test":index==1?"then":"else";
    if(n.kind=="scheme.set!") return index?"value":"target";
    if(n.kind=="scheme.named-let") return index==0?"name":index==1?"bindings":"body";
    if(n.kind=="scheme.let" || n.kind=="scheme.let*" || n.kind=="scheme.letrec" || n.kind=="scheme.letrec*")
        return index?"body":"bindings";
    if(n.kind=="scheme.formals" || n.kind=="scheme.bindings") return "binding";
    if(n.kind=="scheme.quote") return "datum";
    return "operand";
}
inline int adapt(sh_context* ctx,void*) noexcept {
    try {
        require(ctx,sh_clear_ir(ctx),"cannot clear Scheme frontend IR");
        Ids order;
        auto collect=[](void* data,sh_id id,const sh_node*,size_t)->int {
            try {static_cast<Ids*>(data)->push_back(id);return 1;} catch(...){return 0;}
        };
        require(ctx,sh_walk(ctx,SH_AST,collect,&order),"cannot traverse Scheme AST");
        std::vector<sh_id> ir(sh_count(ctx,SH_AST),SH_NONE);
        for(auto id:order) {
            auto n=get(ctx,id);
            if(!string_view(n.kind).starts_with("scheme."))
                throw std::runtime_error("non-Scheme AST node in Scheme IR adapter");
            const auto operation="scheme.frontend."+n.kind.substr(7);
            sh_instruction ins{operation.c_str(),n.text.c_str(),id};
            ir[id]=sh_emit(ctx,&ins);
            require(ctx,ir[id]!=SH_NONE,"cannot emit Scheme frontend IR");
        }
        for(auto id:order) {
            auto n=get(ctx,id);
            for(size_t i=0;i<n.children.size();++i) {
                auto name=relation(n,i);
                sh_edge e{ir.at(id),ir.at(n.children[i]),name.c_str()};
                require(ctx,sh_connect(ctx,&e),"cannot connect Scheme operand");
            }
            auto decl=sh_semantic_declaration(ctx,id);
            if(decl!=SH_NONE) {
                if(decl>=ir.size() || ir[decl]==SH_NONE)
                    throw std::runtime_error("Scheme binding points outside reachable frontend IR");
                sh_edge e{ir[id],ir[decl],"lexical-target"};
                require(ctx,sh_connect(ctx,&e),"cannot connect Scheme binding");
            }
        }
        return 1;
    } catch(const std::exception& e){return sh_fail(ctx,e.what());}
    catch(...){return sh_fail(ctx,"unknown Scheme IR failure");}
}
} // namespace scheme_detail

// Services are separately registerable for derived profiles. The usual
// installer registers/selects Scheme syntax and semantics plus its IR adapter.
// Compile with sh_options.no_preprocess = 1 (raw Scheme source).
inline bool register_scheme_parser(sh_context* ctx) {
    if(!ctx)return false;
    static constexpr sh_diag_descriptor desc{"scheme.syntax","Scheme syntax error","syntax",
        "Scheme subset reader/parser",SH_DIAG_ERROR};
    return sh_diag_register(ctx,&desc) &&
        sh_register(ctx,SH_LANGUAGE,"scheme",scheme_detail::parse,nullptr);
}
inline bool register_scheme_semantics(sh_context* ctx) {
    if(!ctx)return false;
    static constexpr sh_diag_descriptor descriptors[] = {
        {"scheme.structure","Malformed Scheme AST","syntax","Scheme AST contract",SH_DIAG_ERROR},
        {"scheme.binding.unbound","Unbound Scheme identifier","binding","Lexical reference resolution",SH_DIAG_ERROR},
        {"scheme.binding.duplicate","Duplicate Scheme binding","binding","Lexical declaration resolution",SH_DIAG_ERROR},
        {"scheme.binding.immutable","Assignment to imported primitive","binding","Implicit primitive environment",SH_DIAG_ERROR},
        {"scheme.call.arity","Possible Scheme arity error","semantic","Dynamic call advisory",SH_DIAG_WARNING},
        {"scheme.call.nonprocedure","Possible non-procedure application","semantic","Dynamic call advisory",SH_DIAG_WARNING}
    };
    for(const auto& d:descriptors) if(!sh_diag_register(ctx,&d)) return false;
    return sh_semantic_register(ctx,"scheme",scheme_detail::semantic,nullptr);
}
inline bool register_scheme_contracts(sh_context* ctx) {
    if(!ctx)return false;
    using scheme_detail::many;
    struct Contract{const char* kind;size_t min,max;};
    static constexpr Contract contracts[] = {
        {"scheme.program",0,many},{"scheme.binding",0,0},{"scheme.rest-binding",0,0},
        {"scheme.identifier",0,0},{"scheme.integer",0,0},{"scheme.rational",0,0},
        {"scheme.real",0,0},{"scheme.boolean",0,0},{"scheme.string",0,0},{"scheme.character",0,0},
        {"scheme.formals",0,many},{"scheme.lambda",2,many},{"scheme.define",2,2},
        {"scheme.if",2,3},{"scheme.begin",0,many},{"scheme.and",0,many},{"scheme.or",0,many},
        {"scheme.set!",2,2},{"scheme.let",2,many},{"scheme.let*",2,many},{"scheme.letrec",2,many},
        {"scheme.letrec*",2,many},{"scheme.named-let",3,many},{"scheme.bindings",0,many},
        {"scheme.binding-init",2,2},{"scheme.call",1,many},{"scheme.quote",1,1},
        {"scheme.datum-quote",1,1},{"scheme.datum-symbol",0,0},{"scheme.datum-list",0,many},
        {"scheme.datum-dotted-list",2,many},{"scheme.datum-vector",0,many},
        {"scheme.cond",1,many},{"scheme.cond-clause",1,many},{"scheme.cond-else",1,many}
    };
    for(auto contract:contracts) if(!sh_contract(ctx,contract.kind,contract.min,contract.max))return false;
    static constexpr struct {const char* parent;size_t index;const char* child;} checks[] = {
        {"scheme.lambda",0,"scheme.formals"},{"scheme.define",0,"scheme.binding"},
        {"scheme.set!",0,"scheme.identifier"},{"scheme.binding-init",0,"scheme.binding"},
        {"scheme.let",0,"scheme.bindings"},{"scheme.let*",0,"scheme.bindings"},
        {"scheme.letrec",0,"scheme.bindings"},{"scheme.letrec*",0,"scheme.bindings"},
        {"scheme.named-let",0,"scheme.binding"},{"scheme.named-let",1,"scheme.bindings"}
    };
    for(auto c:checks)if(!sh_contract_child(ctx,c.parent,c.index,c.child,nullptr))return false;
    return true;
}
inline bool register_scheme_ir(sh_context* ctx) {
    return ctx && sh_add_pass(ctx,SH_ADAPT,scheme_detail::adapt,nullptr);
}
inline bool install_scheme(sh_context* ctx);
namespace scheme_detail {
inline sh_repair_verdict validate_repair(void*,const sh_repair_request* r,
                                        const char* preview,size_t size) noexcept {
    try {
        if(!r || !preview || size>input_limit) return SH_REPAIR_UNKNOWN;
        std::unique_ptr<sh_context,decltype(&sh_free)> fresh(sh_new(),sh_free);
        if(!fresh || !install_scheme(fresh.get())) return SH_REPAIR_UNKNOWN;
        sh_options options{};
        options.target="ast";
        options.sink="memory";
        options.no_preprocess=1;
        options.no_scripts=1;
        const bool ok=sh_compile(fresh.get(),preview,size,r->file,&options);
        if(!ok)return SH_REPAIR_FAIL;
        return sh_semantic_status(fresh.get())==SH_SEMANTIC_CHECKED?SH_REPAIR_PASS:SH_REPAIR_UNKNOWN;
    } catch(...) {return SH_REPAIR_UNKNOWN;}
}
}
inline bool install_scheme(sh_context* ctx) {
    return register_scheme_parser(ctx) && register_scheme_contracts(ctx) &&
           register_scheme_semantics(ctx) && register_scheme_ir(ctx) &&
           sh_repair_add_validator(ctx,"scheme.reference-syntax-binding",scheme_detail::validate_repair,nullptr) &&
           sh_set_language(ctx,"scheme") && sh_semantic_select(ctx,"scheme");
}

} // namespace shiba30::frontend
