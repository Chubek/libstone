#pragma once

// A standalone, language-independent SDK consumer. No private sh_context
// implementation, C23 AST conventions or C parser are used by this profile.
#include <shiba30.h>
#include <shiba30_diag.h>
#include <shiba30_repair.h>
#include <shiba30_semantic.h>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace shiba30::frontend {
inline bool install_pascal(sh_context *);
namespace pascal_detail {

using Text = std::string;
using View = std::string_view;
using Ids = std::vector<sh_id>;
inline constexpr size_t input_limit = 4u << 20;
inline constexpr size_t token_limit = 100000;
inline constexpr size_t nesting_limit = 192;
inline constexpr size_t names_limit = 4096;
inline constexpr size_t visible_limit = 200000;
inline constexpr size_t visible_scope_limit = 1024;

inline bool alpha(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
inline bool digit(char c) { return c >= '0' && c <= '9'; }
inline bool space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f'; }
inline Text lower(View s) {
    Text result(s);
    for (char &c : result) if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return result;
}
inline bool keyword(View word) {
    static const std::set<Text, std::less<>> reserved{
        "and","array","begin","case","class","const","div","do","downto","else","end",
        "external","file","for","forward","function","goto","if","implementation","in",
        "interface","label","mod","nil","not","object","of","or","packed","procedure",
        "program","record","repeat","set","then","to","true","false","type","unit",
        "until","uses","var","while","with","xor"};
    return reserved.contains(word);
}
struct Fault : std::runtime_error {
    Text code;
    size_t begin{}, end{};
    Text replacement;
    bool insertion{};
    Fault(View c, Text message, size_t b, size_t e, Text fix = {}, bool insert = false)
        : std::runtime_error(std::move(message)), code(c), begin(b), end(e),
          replacement(std::move(fix)), insertion(insert) {}
};
inline void report(sh_context *ctx, const Fault &f) {
    const char *file = nullptr;
    size_t line = 0;
    (void)sh_location(ctx, f.begin, &file, &line);
    size_t mapped_begin=0,mapped_end=0,edit_begin=0,edit_end=0;
    bool mapped=sh_source_span(ctx,f.begin,f.end,&mapped_begin,&mapped_end);
    if (mapped && !f.replacement.empty() &&
            sh_source_span(ctx,f.begin,f.insertion?f.begin:f.end,&edit_begin,&edit_end)) {
        sh_diag_edit edit{edit_begin, edit_end,
                          f.replacement.data(), f.replacement.size()};
        sh_diag_fix fix{f.insertion ? "Insert the missing delimiter" : "Replace with a visible declaration",
                        &edit, 1, SH_DIAG_MAYBE_INCORRECT};
        sh_diag_details details{};
        details.fixes = &fix;
        details.fix_count = 1;
        if (sh_diag_report_details(ctx, f.code.c_str(), f.what(), 1, mapped_begin, mapped_end,
                                   file, line, &details)) return;
    }
    (void)sh_diag_report(ctx, f.code.c_str(), f.what(), mapped, mapped_begin, mapped_end, file, line);
}
struct Depth {
    size_t &d;
    explicit Depth(size_t &n, size_t at) : d(n) {
        if (d >= nesting_limit)
            throw Fault("pascal.limit", "Pascal nesting limit exceeded", at, at);
        ++d;
    }
    ~Depth() { --d; }
};

enum class Tk { id, key, integer, real, string, symbol, whitespace, comment, eof };
struct Token { Tk kind; size_t begin, end; Text folded; };
inline const char *kind_name(Tk kind) {
    switch (kind) {
        case Tk::id: return "pascal.token.identifier";
        case Tk::key: return "pascal.token.keyword";
        case Tk::integer: return "pascal.token.integer";
        case Tk::real: return "pascal.token.real";
        case Tk::string: return "pascal.token.string";
        case Tk::symbol: return "pascal.token.symbol";
        case Tk::whitespace: return "pascal.token.whitespace";
        case Tk::comment: return "pascal.token.comment";
        default: return "pascal.token.eof";
    }
}
struct Lexed { std::vector<Token> tokens, concrete; };
inline Lexed lex(View source) {
    if (source.size() > input_limit)
        throw Fault("pascal.limit", "Pascal input exceeds 4 MiB limit", 0, 0);
    if (const auto i = source.find('\0'); i != View::npos)
        throw Fault("pascal.lexical", "NUL byte is not Pascal source", i, i+1);
    Lexed result;
    size_t i = 0;
    auto prefix = [&](View s) { return source.substr(i).starts_with(s); };
    auto append = [&](Tk kind, size_t begin) {
        if (result.concrete.size() >= token_limit)
            throw Fault("pascal.limit", "Pascal token limit exceeded", begin, i);
        const View raw = source.substr(begin, i-begin);
        Text norm = (kind == Tk::id || kind == Tk::key) ? lower(raw) :
                    (kind == Tk::symbol ? Text(raw) : Text());
        Token t{kind,begin,i,std::move(norm)};
        result.concrete.push_back(t);
        if (kind != Tk::whitespace && kind != Tk::comment) result.tokens.push_back(std::move(t));
    };
    while (i < source.size()) {
        const size_t b = i;
        char c = source[i];
        if (space(c)) {
            do { ++i; } while (i < source.size() && space(source[i]));
            append(Tk::whitespace,b);
        } else if (prefix("//")) {
            i += 2;
            while (i < source.size() && source[i] != '\n') ++i;
            append(Tk::comment,b);
        } else if (c == '{' || prefix("(*")) {
            // Non-nested brace and parenthesized comments. A mismatched closer
            // is simply a character of the comment, as in classic Pascal.
            const bool brace = c == '{';
            if ((brace && i+1 < source.size() && source[i+1] == '$') ||
                (!brace && i+2 < source.size() && source[i+2] == '$'))
                throw Fault("pascal.unsupported", "Pascal compiler directives are not supported", b, b+(brace?2:3));
            i += brace ? 1 : 2;
            const size_t end = source.find(brace ? "}" : "*)", i);
            if (end == View::npos) throw Fault("pascal.lexical","Unterminated Pascal comment",b,source.size());
            i = end + (brace ? 1 : 2);
            append(Tk::comment,b);
        } else if (alpha(c)) {
            do { ++i; } while (i < source.size() && (alpha(source[i]) || digit(source[i])));
            if (i-b > 128) throw Fault("pascal.limit","Pascal identifier exceeds 128 bytes",b,i);
            append(keyword(lower(source.substr(b,i-b))) ? Tk::key : Tk::id,b);
        } else if (digit(c)) {
            while (i < source.size() && digit(source[i])) ++i;
            Tk number = Tk::integer;
            if (i+1 < source.size() && source[i] == '.' && digit(source[i+1])) {
                number = Tk::real;
                ++i;
                while (i < source.size() && digit(source[i])) ++i;
            }
            if (i < source.size() && (source[i] == 'e' || source[i] == 'E')) {
                number = Tk::real;
                ++i;
                if (i < source.size() && (source[i] == '+' || source[i] == '-')) ++i;
                if (i == source.size() || !digit(source[i]))
                    throw Fault("pascal.lexical","Missing exponent digits",b,i);
                while (i < source.size() && digit(source[i])) ++i;
            }
            if (i < source.size() && alpha(source[i]))
                throw Fault("pascal.lexical","Identifier cannot immediately follow numeric literal",b,i+1);
            if (i-b > 256) throw Fault("pascal.limit","Pascal numeric literal exceeds limit",b,i);
            append(number,b);
        } else if (c == '\'') {
            ++i;
            bool closed = false;
            while (i < source.size()) {
                char next = source[i++];
                if (next == '\n' || next == '\r')
                    throw Fault("pascal.lexical","Newline in Pascal string",b,i);
                if (next == '\'') {
                    if (i < source.size() && source[i] == '\'') { ++i; continue; }
                    closed = true;
                    break;
                }
            }
            if (!closed) throw Fault("pascal.lexical","Unterminated Pascal string",b,source.size());
            append(Tk::string,b);
        } else if (prefix(":=") || prefix("<=") || prefix(">=") || prefix("<>") || prefix("..")) {
            i += 2;
            append(Tk::symbol,b);
        } else if (View("+-*/=<>;:,.()[]^@").find(c) != View::npos) {
            ++i;
            append(Tk::symbol,b);
        } else {
            throw Fault("pascal.lexical","Unrecognized byte in Pascal source",b,b+1);
        }
    }
    result.tokens.push_back({Tk::eof,source.size(),source.size(),{}});
    return result;
}

inline sh_id add(sh_context *ctx, sh_tree tree, const char *kind, View text,
                 size_t b, size_t e, const Ids &children = {}) {
    Text s(text);
    sh_node node{kind,s.c_str(),b,e,children.data(),children.size()};
    sh_id id = sh_add(ctx,tree,&node);
    if (id == SH_NONE) throw std::runtime_error(sh_error(ctx));
    return id;
}
inline sh_node get(const sh_context *ctx, sh_id id) {
    sh_node n{};
    if (!sh_get(ctx,SH_AST,id,&n)) throw std::runtime_error("Invalid Pascal AST node ID");
    return n;
}
inline View kind(const sh_node &n) { return n.kind; }

class Parser {
    sh_context *ctx;
    View source;
    Lexed lexical;
    size_t p{}, depth{};
    const Token &peek() const { return lexical.tokens.at(p); }
    bool is(View word) const { return peek().folded == word; }
    size_t begin() const { return peek().begin; }
    size_t finish() const { return p ? lexical.tokens[p-1].end : peek().begin; }
    View raw(const Token &t) const { return source.substr(t.begin,t.end-t.begin); }
    Token take() {
        Token t = peek();
        if (t.kind == Tk::eof) throw syntax("Unexpected end of Pascal source");
        ++p;
        return t;
    }
    bool eat(View word) { if (!is(word)) return false; take(); return true; }
    Fault syntax(Text message, Text fix = {}) const {
        return Fault("pascal.parser.expected",std::move(message),peek().begin,peek().end,
                     std::move(fix),true);
    }
    Token need(View word) {
        if (!is(word))
            throw syntax("Expected '" + Text(word) + "'",
                         word == ";" || word == ")" || word == "." ? Text(word) : Text());
        return take();
    }
    sh_id make(const char *k, size_t b, const Ids &ch = {}, View text = {}) {
        return add(ctx,SH_AST,k,text,b,std::max(b,finish()),ch);
    }
    sh_id identifier(const char *k = "pascal.identifier") {
        if (peek().kind != Tk::id) throw syntax("Expected a Pascal identifier");
        const auto token = take();
        return add(ctx,SH_AST,k,raw(token),token.begin,token.end);
    }
    Ids identifier_list() {
        Ids ids{identifier()};
        while (eat(",")) ids.push_back(identifier());
        return ids;
    }
    sh_id type_name() { return identifier("pascal.type_name"); }
    sh_id parse_call(sh_id callee, size_t b, bool parentheses) {
        Ids children{callee};
        if (parentheses) {
            need("(");
            if (!is(")")) {
                children.push_back(expression());
                while (eat(",")) children.push_back(expression());
            }
            need(")");
        }
        return make("pascal.call",b,children);
    }
    sh_id factor() {
        Depth guard(depth,begin());
        const size_t b = begin();
        if (is("+") || is("-") || is("not")) {
            Text op = take().folded;
            auto arg = factor();
            return make("pascal.unary",b,{arg},op);
        }
        if (eat("(")) {
            auto arg = expression();
            need(")");
            return make("pascal.group",b,{arg});
        }
        const auto token = peek();
        if (token.kind == Tk::integer || token.kind == Tk::real || token.kind == Tk::string ||
            is("true") || is("false")) {
            take();
            const char *k = token.kind == Tk::integer ? "pascal.integer" :
                            token.kind == Tk::real ? "pascal.real" :
                            token.kind == Tk::string ? "pascal.string" : "pascal.boolean";
            return add(ctx,SH_AST,k,raw(token),token.begin,token.end);
        }
        if (token.kind == Tk::id) {
            const auto id = identifier();
            if (is("(")) return parse_call(id,b,true);
            return id;
        }
        throw syntax("Expected a Pascal expression");
    }
    sh_id product() {
        const size_t b = begin();
        auto left = factor();
        while (is("*") || is("/") || is("div") || is("mod") || is("and")) {
            Text op = take().folded;
            auto right = factor();
            left = make("pascal.binary",b,{left,right},op);
        }
        return left;
    }
    sh_id simple() {
        const size_t b = begin();
        auto left = product();
        while (is("+") || is("-") || is("or") || is("xor")) {
            Text op = take().folded;
            auto right = product();
            left = make("pascal.binary",b,{left,right},op);
        }
        return left;
    }
    sh_id expression() {
        Depth guard(depth,begin());
        const size_t b = begin();
        auto left = simple();
        if (is("=") || is("<>") || is("<") || is(">") || is("<=") || is(">=")) {
            Text op = take().folded;
            auto right = simple();
            return make("pascal.binary",b,{left,right},op);
        }
        return left;
    }
    Ids statements_until(View closer) {
        Ids children;
        while (!is(closer)) {
            if (peek().kind == Tk::eof) throw syntax("Expected '" + Text(closer) + "'");
            if (eat(";")) {
                children.push_back(add(ctx,SH_AST,"pascal.empty","",finish()-1,finish()));
                continue;
            }
            children.push_back(statement());
            if (!is(closer)) need(";");
        }
        return children;
    }
    sh_id compound() {
        const size_t b = begin();
        need("begin");
        auto seq = statements_until("end");
        need("end");
        return make("pascal.compound",b,seq);
    }
    sh_id statement() {
        Depth guard(depth,begin());
        size_t b = begin();
        // Empty statements consume no delimiter: the enclosing production
        // owns the semicolon, else, end, or until that follows.
        if (is(";") || is("else") || is("end") || is("until"))
            return add(ctx,SH_AST,"pascal.empty","",b,b);
        if (is("begin")) return compound();
        if (eat("if")) {
            Ids ch{expression()};
            need("then");
            ch.push_back(statement());
            if (eat("else")) ch.push_back(statement());
            return make("pascal.if",b,ch);
        }
        if (eat("while")) {
            const auto test = expression();
            need("do");
            auto body = statement();
            return make("pascal.while",b,{test,body});
        }
        if (eat("repeat")) {
            const size_t body_begin = begin();
            auto seq = statements_until("until");
            auto body = make("pascal.compound",body_begin,seq);
            need("until");
            auto test = expression();
            return make("pascal.repeat",b,{body,test});
        }
        if (eat("for")) {
            auto control = identifier();
            need(":=");
            auto initial = expression();
            if (!is("to") && !is("downto")) throw syntax("Expected 'to' or 'downto'");
            Text direction = take().folded;
            auto bound = expression();
            need("do");
            auto body = statement();
            return make("pascal.for",b,{control,initial,bound,body},direction);
        }
        if (peek().kind == Tk::id) {
            auto name = identifier();
            if (eat(":=")) {
                auto value = expression();
                return make("pascal.assignment",b,{name,value});
            }
            return parse_call(name,b,is("("));
        }
        throw syntax("Expected a supported Pascal statement");
    }
    sh_id parameters() {
        const size_t b = begin();
        Ids parts;
        if (eat("(")) {
            if (!is(")")) {
                do {
                    const size_t start = begin();
                    const bool ref = eat("var");
                    auto fields = identifier_list();
                    need(":");
                    fields.push_back(type_name());
                    parts.push_back(make("pascal.parameter",start,fields,ref ? "var" : "value"));
                } while (eat(";"));
            }
            need(")");
        }
        return make("pascal.parameters",b,parts);
    }
    sh_id routine() {
        size_t b = begin();
        const bool function = is("function");
        take();
        Ids ch{identifier(),parameters()};
        if (function) { need(":"); ch.push_back(type_name()); }
        need(";");
        ch.push_back(block());
        need(";");
        return make(function ? "pascal.function" : "pascal.procedure",b,ch);
    }
    sh_id block() {
        Depth guard(depth,begin());
        size_t b = begin();
        Ids decls;
        if (eat("const")) {
            if (peek().kind != Tk::id) throw syntax("Expected constant declaration");
            while (peek().kind == Tk::id) {
                size_t d = begin();
                auto name = identifier();
                need("=");
                auto value = expression();
                need(";");
                decls.push_back(make("pascal.const",d,{name,value}));
            }
        }
        if (eat("type")) {
            if (peek().kind != Tk::id) throw syntax("Expected type declaration");
            while (peek().kind == Tk::id) {
                size_t d = begin();
                auto name = identifier();
                need("=");
                auto type = type_name();
                need(";");
                decls.push_back(make("pascal.type",d,{name,type}));
            }
        }
        if (eat("var")) {
            if (peek().kind != Tk::id) throw syntax("Expected variable declaration");
            while (peek().kind == Tk::id) {
                size_t d = begin();
                auto names = identifier_list();
                need(":");
                names.push_back(type_name());
                need(";");
                decls.push_back(make("pascal.var",d,names));
            }
        }
        while (is("procedure") || is("function")) decls.push_back(routine());
        decls.push_back(compound());
        return make("pascal.block",b,decls);
    }
public:
    Parser(sh_context *c, View s) : ctx(c), source(s), lexical(lex(s)) {}
    void run() {
        const size_t b = begin();
        need("program");
        const auto program = identifier();
        need(";");
        const auto body = block();
        need(".");
        if (peek().kind != Tk::eof) throw syntax("Unexpected input after Pascal program");
        auto root = make("pascal.program",b,{program,body});
        if (!sh_set_root(ctx,SH_AST,root)) throw std::runtime_error(sh_error(ctx));
        Ids concrete;
        concrete.reserve(lexical.concrete.size());
        for (const auto &t : lexical.concrete)
            concrete.push_back(add(ctx,SH_CST,kind_name(t.kind),raw(t),t.begin,t.end));
        sh_id cst = add(ctx,SH_CST,"pascal.cst","",0,source.size(),concrete);
        if (!sh_set_root(ctx,SH_CST,cst)) throw std::runtime_error(sh_error(ctx));
    }
};
inline int parse(sh_context *ctx, const sh_request *request, void *) {
    try {
        Parser(ctx,View(static_cast<const char*>(request->data),request->size)).run();
        return 1;
    } catch (const Fault &f) {
        report(ctx,f);
        return sh_fail(ctx,f.what());
    } catch (const std::exception &e) { return sh_fail(ctx,e.what()); }
    catch (...) { return sh_fail(ctx,"Unknown Pascal parser failure"); }
}

enum class Type { integer, real, boolean, string, void_ };
inline const char *type_text(Type t) {
    switch (t) {
        case Type::integer: return "integer";
        case Type::real: return "real";
        case Type::boolean: return "boolean";
        case Type::string: return "string";
        case Type::void_: return "void";
    }
    return "invalid";
}
inline bool numeric(Type t) { return t == Type::integer || t == Type::real; }
inline bool assignable(Type to, Type from) {
    return to == from || (to == Type::real && from == Type::integer);
}
using Constant = std::variant<int64_t,double,bool,Text>;
struct Value { Type type; std::optional<Constant> constant; };
enum class SymbolKind { variable, constant, alias, procedure, function, function_result, builtin };
struct Param { sh_id id; Type type; bool reference; };
struct Symbol {
    Text spelling;
    Type type;
    SymbolKind kind;
    sh_id declaration = SH_NONE;
    std::vector<Param> parameters{};
    std::optional<Constant> constant{};
};
inline size_t edit_distance(View a, View b) {
    if (a.size() > b.size()+2 || b.size() > a.size()+2) return 3;
    std::vector<size_t> row(b.size()+1), next(row.size());
    for (size_t j=0;j<row.size();++j) row[j]=j;
    for (size_t i=1;i<=a.size();++i) {
        next[0]=i;
        for (size_t j=1;j<=b.size();++j)
            next[j]=std::min({row[j]+1,next[j-1]+1,row[j-1]+size_t(a[i-1]!=b[j-1])});
        row.swap(next);
    }
    return row.back();
}
inline std::optional<int64_t> integer_add(int64_t a,int64_t b) {
    using L = std::numeric_limits<int64_t>;
    if ((b>0 && a>L::max()-b) || (b<0 && a<L::min()-b)) return {};
    return a+b;
}
inline std::optional<int64_t> integer_sub(int64_t a,int64_t b) {
    using L = std::numeric_limits<int64_t>;
    if ((b<0 && a>L::max()+b) || (b>0 && a<L::min()+b)) return {};
    return a-b;
}
inline std::optional<int64_t> integer_mul(int64_t a,int64_t b) {
    using L = std::numeric_limits<int64_t>;
    if (a == 0 || b == 0) return 0;
    if (a > 0) {
        if (b > 0 ? a > L::max()/b : b < L::min()/a) return {};
    } else {
        if (b > 0 ? a < L::min()/b : a < L::max()/b) return {};
    }
    return a*b;
}

class Semantics {
    sh_context *ctx;
    std::vector<std::map<Text,Symbol,std::less<>>> scopes;
    size_t depth{}, names{}, visible{};
    std::set<sh_id> for_controls;
    [[noreturn]] void reject(sh_id id, Text message, View code = "pascal.semantic.type",
                             Text fix = {}) const {
        const auto n = get(ctx,id);
        throw Fault(code,std::move(message),n.begin,n.end,std::move(fix));
    }
    sh_node expect(sh_id id, View k, size_t low, size_t high) const {
        const auto n = get(ctx,id);
        if (kind(n) != k || n.count < low || n.count > high)
            reject(id,"Malformed Pascal AST: expected "+Text(k),"pascal.semantic.structure");
        return n;
    }
    sh_node ident(sh_id id, View k = "pascal.identifier") const {
        auto n = expect(id,k,0,0);
        const View name(n.text);
        if (name.empty() || !alpha(name.front()) || name.size()>128 ||
            !std::all_of(name.begin(),name.end(),[](char c){ return alpha(c)||digit(c); }) ||
            keyword(lower(name)))
            reject(id,"Invalid Pascal identifier","pascal.semantic.structure");
        return n;
    }
    void publish(sh_id id,Type type,bool read_only=false) const {
        sh_semantic_type fact{type_text(type),0,0,read_only?1:0,0,0};
        if (!sh_semantic_publish_type(ctx,id,&fact)) throw std::runtime_error(sh_error(ctx));
    }
    void visibility(sh_id id) {
        std::set<Text> seen;
        for (auto scope=scopes.rbegin();scope!=scopes.rend();++scope)
            for (const auto &[name,sym]:*scope) if (seen.insert(name).second) {
                if (seen.size()>visible_scope_limit || ++visible>visible_limit)
                    reject(id,"Pascal visibility fact limit exceeded","pascal.limit");
                if (!sh_semantic_publish_visible(ctx,id,sym.spelling.c_str()))
                    throw std::runtime_error(sh_error(ctx));
            }
    }
    const Symbol *find(View name, bool skip_result = false) const {
        const Text key=lower(name);
        for (auto scope=scopes.rbegin();scope!=scopes.rend();++scope) {
            auto it=scope->find(key);
            if (it!=scope->end() && !(skip_result && it->second.kind==SymbolKind::function_result))
                return &it->second;
        }
        return nullptr;
    }
    template<class P> Text typo(View name,P predicate) const {
        if (name.size()<2) return {};
        const Text key=lower(name);
        std::set<Text> seen;
        size_t best=3;
        Text candidate;
        bool tie=false;
        for (auto s=scopes.rbegin();s!=scopes.rend();++s) {
            for (const auto &[folded,sym]:*s) {
                if (!seen.insert(folded).second || !predicate(sym)) continue;
                auto dist=edit_distance(key,folded);
                if (dist==0 || dist>2) continue;
                if (dist<best) { best=dist; candidate=sym.spelling; tie=false; }
                else if (dist==best) tie=true;
            }
        }
        return tie ? Text() : candidate;
    }
    void bind(sh_id reference,const Symbol &sym) {
        visibility(reference);
        if (sym.declaration!=SH_NONE &&
            !sh_semantic_publish_declaration(ctx,reference,sym.declaration))
            throw std::runtime_error(sh_error(ctx));
        publish(reference,sym.type,sym.kind==SymbolKind::constant||sym.kind==SymbolKind::alias);
    }
    void define(Symbol symbol) {
        auto key=lower(symbol.spelling);
        if (names>=names_limit)
            reject(symbol.declaration,"Pascal declaration limit exceeded","pascal.limit");
        if (!scopes.back().emplace(key,symbol).second)
            reject(symbol.declaration,"Duplicate Pascal declaration '"+symbol.spelling+"'",
                   "pascal.semantic.duplicate");
        ++names;
        if (symbol.declaration!=SH_NONE)
            publish(symbol.declaration,symbol.type,
                    symbol.kind==SymbolKind::constant||symbol.kind==SymbolKind::alias);
    }
    Type resolve_type(sh_id id) {
        const auto n=ident(id,"pascal.type_name");
        auto sym=find(n.text);
        if (!sym) reject(id,"Unknown Pascal type '"+Text(n.text)+"'","pascal.semantic.unresolved",
                          typo(n.text,[](const Symbol &s){return s.kind==SymbolKind::alias;}));
        if (sym->kind!=SymbolKind::alias || sym->type==Type::void_)
            reject(id,"'"+Text(n.text)+"' is not a Pascal type");
        bind(id,*sym);
        return sym->type;
    }
    Type lvalue(sh_id id) {
        if (kind(get(ctx,id))!="pascal.identifier")
            reject(id,"Pascal variable reference required");
        const auto n=ident(id);
        const auto *sym=find(n.text);
        auto writable=[](const Symbol &s){return s.kind==SymbolKind::variable||s.kind==SymbolKind::function_result;};
        if (!sym) reject(id,"Undeclared Pascal variable '"+Text(n.text)+"'","pascal.semantic.unresolved",typo(n.text,writable));
        if (!writable(*sym)) reject(id,"'"+Text(n.text)+"' is not assignable");
        if (for_controls.contains(sym->declaration))
            reject(id,"Cannot modify active Pascal for-loop control variable","pascal.semantic.control");
        bind(id,*sym);
        return sym->type;
    }
    void require_type(sh_id id,Type expected,Type actual) const {
        if (expected!=actual)
            reject(id,"Expected "+Text(type_text(expected))+", got "+type_text(actual));
    }
    void require_assignment(sh_id id,Type expected,Type actual) const {
        if (!assignable(expected,actual))
            reject(id,"Cannot assign "+Text(type_text(actual))+" to "+type_text(expected));
    }
    static double number(const Constant &c) {
        if (const auto *v=std::get_if<int64_t>(&c)) return double(*v);
        return std::get<double>(c);
    }
    Value binary(sh_id id,View op,Value a,Value b) {
        const bool nums=numeric(a.type)&&numeric(b.type);
        const bool ints=a.type==Type::integer&&b.type==Type::integer;
        const bool bools=a.type==Type::boolean&&b.type==Type::boolean;
        const bool equality=op=="="||op=="<>";
        const bool comparison=equality||op=="<"||op==">"||op=="<="||op==">=";
        const bool logical=op=="and"||op=="or"||op=="xor";
        if (comparison) {
            if (!nums && !(a.type==b.type && (a.type==Type::string || (equality && bools))))
                reject(id,"Incompatible Pascal comparison");
        } else if (logical) {
            if (!bools) reject(id,"Logical Pascal operator requires Boolean operands");
        } else if (op=="div"||op=="mod") {
            if (!ints) reject(id,"Pascal div/mod require integer operands");
        } else if (op=="+"||op=="-"||op=="*"||op=="/") {
            if (!nums) reject(id,"Arithmetic Pascal operator requires numeric operands");
        } else reject(id,"Unsupported Pascal binary operator","pascal.semantic.structure");
        Type result=comparison||logical ? Type::boolean :
                    (op=="/"||a.type==Type::real||b.type==Type::real ? Type::real : Type::integer);
        if (b.constant && (op=="/"||op=="div"||op=="mod") && number(*b.constant)==0.0)
            reject(id,"Division by zero in Pascal expression","pascal.semantic.constant");
        if (!a.constant || !b.constant) return {result,{}};
        const auto &x=*a.constant,&y=*b.constant;
        if (comparison) {
            auto compare=[&](auto v,auto w) {
                if (op=="=") return v==w;
                if (op=="<>") return v!=w;
                if (op=="<") return v<w;
                if (op==">") return v>w;
                if (op=="<=") return v<=w;
                return v>=w;
            };
            bool r=ints ? compare(std::get<int64_t>(x),std::get<int64_t>(y)) :
                   nums ? compare(number(x),number(y)) :
                   bools ? compare(std::get<bool>(x),std::get<bool>(y)) :
                   compare(std::get<Text>(x),std::get<Text>(y));
            return {result,Constant(r)};
        }
        if (logical) {
            bool v=std::get<bool>(x),w=std::get<bool>(y);
            return {result,Constant(op=="and"?(v&&w):op=="or"?(v||w):(v!=w))};
        }
        if (result==Type::integer) {
            int64_t v=std::get<int64_t>(x),w=std::get<int64_t>(y);
            std::optional<int64_t> r;
            if (op=="+") r=integer_add(v,w);
            else if (op=="-") r=integer_sub(v,w);
            else if (op=="*") r=integer_mul(v,w);
            else if (!(v==std::numeric_limits<int64_t>::min() && w==-1))
                r=op=="div" ? v/w : v%w;
            if (!r) reject(id,"Pascal integer constant overflow","pascal.semantic.constant");
            return {result,Constant(*r)};
        }
        double v=number(x),w=number(y);
        double r=op=="+"?v+w:op=="-"?v-w:op=="*"?v*w:v/w;
        if (!std::isfinite(r)) reject(id,"Pascal nonfinite real constant","pascal.semantic.constant");
        return {result,Constant(r)};
    }
    Value literal(sh_id id,const sh_node &n) {
        const View spelling=n.text;
        if (n.count) reject(id,"Malformed Pascal literal","pascal.semantic.structure");
        if (kind(n)=="pascal.integer") {
            int64_t value=0;
            auto [end,error]=std::from_chars(spelling.data(),spelling.data()+spelling.size(),value);
            if (error!=std::errc{}||end!=spelling.data()+spelling.size()||value<0)
                reject(id,"Pascal integer literal out of range","pascal.semantic.constant");
            return {Type::integer,Constant(value)};
        }
        if (kind(n)=="pascal.real") {
            double value=0;
            auto [end,error]=std::from_chars(spelling.data(),spelling.data()+spelling.size(),value);
            if (error!=std::errc{}||end!=spelling.data()+spelling.size()||!std::isfinite(value))
                reject(id,"Pascal real literal out of range","pascal.semantic.constant");
            return {Type::real,Constant(value)};
        }
        if (kind(n)=="pascal.boolean") {
            auto b=lower(spelling);
            if (b!="true"&&b!="false") reject(id,"Malformed Boolean literal","pascal.semantic.structure");
            return {Type::boolean,Constant(b=="true")};
        }
        if (spelling.size()<2||spelling.front()!='\''||spelling.back()!='\'')
            reject(id,"Malformed Pascal string literal","pascal.semantic.structure");
        Text decoded;
        for (size_t i=1;i+1<spelling.size();++i) {
            if (spelling[i]=='\'') {
                if (i+2>=spelling.size()||spelling[i+1]!='\'')
                    reject(id,"Malformed Pascal string escape","pascal.semantic.structure");
                ++i;
            }
            decoded+=spelling[i];
        }
        return {Type::string,Constant(std::move(decoded))};
    }
    Value call(sh_id id,const sh_node &n,bool expression_context) {
        if (!n.count) reject(id,"Malformed Pascal call","pascal.semantic.structure");
        const auto callee=ident(n.children[0]);
        const auto *found=find(callee.text,true);
        auto callable=[](const Symbol&s){return s.kind==SymbolKind::procedure||s.kind==SymbolKind::function||s.kind==SymbolKind::builtin;};
        if (!found) reject(n.children[0],"Unknown Pascal routine '"+Text(callee.text)+"'",
                           "pascal.semantic.unresolved",typo(callee.text,callable));
        Symbol sym=*found;
        if (!callable(sym)) reject(n.children[0],"Pascal object is not callable");
        bind(n.children[0],sym);
        if (expression_context && sym.type==Type::void_) reject(id,"Procedure cannot be used as expression");
        if (!expression_context && sym.kind==SymbolKind::function) reject(id,"Function result cannot be discarded in this Pascal profile");
        if (sym.kind==SymbolKind::builtin) {
            bool reading=lower(sym.spelling)=="read"||lower(sym.spelling)=="readln";
            if (reading && lower(sym.spelling)=="read"&&n.count==1) reject(id,"read requires an argument");
            for (size_t i=1;i<n.count;++i) {
                if (reading) (void)lvalue(n.children[i]);
                else (void)expr(n.children[i]);
            }
        } else {
            if (n.count-1!=sym.parameters.size()) reject(id,"Incorrect Pascal routine argument count");
            for (size_t i=1;i<n.count;++i) {
                const auto param=sym.parameters[i-1];
                if (param.reference)
                    require_type(n.children[i],param.type,lvalue(n.children[i]));
                else
                    require_assignment(n.children[i],param.type,expr(n.children[i]).type);
            }
        }
        publish(id,sym.type);
        if (sym.declaration!=SH_NONE &&
            !sh_semantic_publish_declaration(ctx,id,sym.declaration))
            throw std::runtime_error(sh_error(ctx));
        return {sym.type,{}};
    }
    Value expr(sh_id id) {
        const auto n=get(ctx,id);
        Depth guard(depth,n.begin);
        Value result{Type::void_,{}};
        if (kind(n)=="pascal.identifier") {
            ident(id);
            const auto *sym=find(n.text);
            if (!sym) reject(id,"Undeclared Pascal identifier '"+Text(n.text)+"'",
                             "pascal.semantic.unresolved",typo(n.text,[](const Symbol&s){return s.kind==SymbolKind::variable||s.kind==SymbolKind::constant||s.kind==SymbolKind::function_result||s.kind==SymbolKind::function;}));
            if (sym->kind==SymbolKind::alias||sym->type==Type::void_)
                reject(id,"Expected a Pascal value");
            if (sym->kind==SymbolKind::function && !sym->parameters.empty())
                reject(id,"Pascal routine arguments required");
            bind(id,*sym);
            return {sym->type,sym->constant};
        } else if (kind(n)=="pascal.integer"||kind(n)=="pascal.real"||kind(n)=="pascal.boolean"||kind(n)=="pascal.string") {
            result=literal(id,n);
        } else if (kind(n)=="pascal.group") {
            expect(id,"pascal.group",1,1);
            result=expr(n.children[0]);
        } else if (kind(n)=="pascal.unary") {
            expect(id,"pascal.unary",1,1);
            const View op=n.text;
            // Accept the signed minimum literal as a single unary minus.
            auto child=get(ctx,n.children[0]);
            if (op=="-"&&kind(child)=="pascal.integer"&&!child.count&&View(child.text)=="9223372036854775808") {
                publish(n.children[0],Type::integer);
                result={Type::integer,Constant(std::numeric_limits<int64_t>::min())};
            } else {
                result=expr(n.children[0]);
                if (op=="not") {
                    require_type(id,Type::boolean,result.type);
                    if (result.constant) result.constant=Constant(!std::get<bool>(*result.constant));
                } else if ((op=="+"||op=="-")&&numeric(result.type)) {
                    if (op=="-"&&result.constant) {
                        if (result.type==Type::integer) {
                            auto v=integer_sub(0,std::get<int64_t>(*result.constant));
                            if (!v) reject(id,"Pascal integer constant overflow","pascal.semantic.constant");
                            result.constant=Constant(*v);
                        } else result.constant=Constant(-std::get<double>(*result.constant));
                    }
                } else reject(id,"Invalid Pascal unary operator or operand");
            }
        } else if (kind(n)=="pascal.binary") {
            expect(id,"pascal.binary",2,2);
            auto left=expr(n.children[0]);
            auto right=expr(n.children[1]);
            result=binary(id,n.text,std::move(left),std::move(right));
        } else if (kind(n)=="pascal.call") return call(id,n,true);
        else reject(id,"Unrecognized Pascal expression node","pascal.semantic.structure");
        publish(id,result.type,result.constant.has_value());
        return result;
    }
    void statement(sh_id id) {
        const auto n=get(ctx,id);
        Depth guard(depth,n.begin);
        if (kind(n)=="pascal.compound") {
            for (size_t i=0;i<n.count;++i) statement(n.children[i]);
        } else if (kind(n)=="pascal.empty") {
            expect(id,"pascal.empty",0,0);
        } else if (kind(n)=="pascal.assignment") {
            expect(id,"pascal.assignment",2,2);
            auto to=lvalue(n.children[0]),from=expr(n.children[1]).type;
            require_assignment(id,to,from);
        } else if (kind(n)=="pascal.call") {
            (void)call(id,n,false);
        } else if (kind(n)=="pascal.if") {
            expect(id,"pascal.if",2,3);
            require_type(n.children[0],Type::boolean,expr(n.children[0]).type);
            statement(n.children[1]);
            if (n.count==3) statement(n.children[2]);
        } else if (kind(n)=="pascal.while") {
            expect(id,"pascal.while",2,2);
            require_type(n.children[0],Type::boolean,expr(n.children[0]).type);
            statement(n.children[1]);
        } else if (kind(n)=="pascal.repeat") {
            expect(id,"pascal.repeat",2,2);
            expect(n.children[0],"pascal.compound",0,token_limit);
            statement(n.children[0]);
            require_type(n.children[1],Type::boolean,expr(n.children[1]).type);
        } else if (kind(n)=="pascal.for") {
            expect(id,"pascal.for",4,4);
            if (View(n.text)!="to"&&View(n.text)!="downto")
                reject(id,"Invalid Pascal for direction","pascal.semantic.structure");
            require_type(n.children[0],Type::integer,lvalue(n.children[0]));
            require_type(n.children[1],Type::integer,expr(n.children[1]).type);
            require_type(n.children[2],Type::integer,expr(n.children[2]).type);
            auto sym=find(get(ctx,n.children[0]).text);
            if (sym->kind!=SymbolKind::variable) reject(n.children[0],"For loop requires a variable","pascal.semantic.control");
            auto decl=sym->declaration;
            for_controls.insert(decl);
            statement(n.children[3]);
            for_controls.erase(decl);
        } else reject(id,"Unrecognized Pascal statement node","pascal.semantic.structure");
    }
    std::vector<Param> parameters(sh_id id) {
        const auto n=expect(id,"pascal.parameters",0,token_limit);
        std::vector<Param> result;
        for (size_t i=0;i<n.count;++i) {
            const auto parameter=expect(n.children[i],"pascal.parameter",2,token_limit);
            bool ref=View(parameter.text)=="var";
            if (!ref&&View(parameter.text)!="value")
                reject(n.children[i],"Malformed Pascal parameter mode","pascal.semantic.structure");
            Type type=resolve_type(parameter.children[parameter.count-1]);
            for (size_t j=0;j+1<parameter.count;++j) {
                ident(parameter.children[j]);
                result.push_back({parameter.children[j],type,ref});
            }
        }
        return result;
    }
    void routine(sh_id id,const sh_node &n) {
        bool function=kind(n)=="pascal.function";
        expect(id,function?"pascal.function":"pascal.procedure",function?4:3,function?4:3);
        auto name=ident(n.children[0]);
        auto params=parameters(n.children[1]);
        Type result=function?resolve_type(n.children[2]):Type::void_;
        define({name.text,result,function?SymbolKind::function:SymbolKind::procedure,n.children[0],params});
        publish(id,result);
        scopes.emplace_back();
        // Function result is a writable binding; explicitly parenthesized
        // calls skip this binding and reach the visible routine for recursion.
        if (function) define({name.text,result,SymbolKind::function_result,n.children[0]});
        for (const auto &param:params) {
            auto p=ident(param.id);
            define({p.text,param.type,SymbolKind::variable,param.id});
        }
        block(n.children[n.count-1]);
        scopes.pop_back();
    }
    void block(sh_id id) {
        const auto n=expect(id,"pascal.block",1,token_limit);
        Depth guard(depth,n.begin);
        int last_phase=0;
        for (size_t i=0;i+1<n.count;++i) {
            auto child=n.children[i];
            auto decl=get(ctx,child);
            int phase=kind(decl)=="pascal.const"?0:kind(decl)=="pascal.type"?1:
                      kind(decl)=="pascal.var"?2:3;
            if (phase<last_phase) reject(child,"Pascal declarations out of order","pascal.semantic.structure");
            last_phase=phase;
            if (kind(decl)=="pascal.const") {
                expect(child,"pascal.const",2,2);
                auto name=ident(decl.children[0]);
                Value v=expr(decl.children[1]);
                if (!v.constant) reject(decl.children[1],"Pascal constant declaration needs a constant expression","pascal.semantic.constant");
                define({name.text,v.type,SymbolKind::constant,decl.children[0],{},v.constant});
                publish(child,v.type,true);
            } else if (kind(decl)=="pascal.type") {
                expect(child,"pascal.type",2,2);
                auto name=ident(decl.children[0]);
                Type t=resolve_type(decl.children[1]);
                define({name.text,t,SymbolKind::alias,decl.children[0]});
                publish(child,t,true);
            } else if (kind(decl)=="pascal.var") {
                expect(child,"pascal.var",2,token_limit);
                Type t=resolve_type(decl.children[decl.count-1]);
                for (size_t j=0;j+1<decl.count;++j) {
                    auto name=ident(decl.children[j]);
                    define({name.text,t,SymbolKind::variable,decl.children[j]});
                }
                publish(child,t);
            } else if (kind(decl)=="pascal.function"||kind(decl)=="pascal.procedure") routine(child,decl);
            else reject(child,"Unsupported Pascal declaration","pascal.semantic.structure");
        }
        expect(n.children[n.count-1],"pascal.compound",0,token_limit);
        statement(n.children[n.count-1]);
    }
public:
    explicit Semantics(sh_context *c):ctx(c) {}
    void run() {
        scopes.emplace_back();
        for (auto t:{Type::integer,Type::real,Type::boolean,Type::string})
            define({type_text(t),t,SymbolKind::alias,SH_NONE});
        for (auto name:{"write","writeln","read","readln"})
            define({name,Type::void_,SymbolKind::builtin,SH_NONE});
        scopes.emplace_back();
        const auto root=sh_root(ctx,SH_AST);
        auto program=expect(root,"pascal.program",2,2);
        ident(program.children[0]);
        block(program.children[1]);
    }
};
inline sh_semantic_state analyze(sh_context *ctx,void*) {
    try { Semantics(ctx).run(); return SH_SEMANTIC_CHECKED; }
    catch (const Fault &f) { report(ctx,f); return SH_SEMANTIC_INVALID; }
    catch (const std::exception &e) { sh_fail(ctx,e.what()); return SH_SEMANTIC_INVALID; }
    catch (...) { sh_fail(ctx,"Unknown Pascal semantic failure"); return SH_SEMANTIC_INVALID; }
}

inline int adapt(sh_context *ctx,void*) {
    try {
        if (sh_semantic_status(ctx)!=SH_SEMANTIC_CHECKED)
            return sh_fail(ctx,"Pascal IR requires checked semantic facts");
        if (!sh_clear_ir(ctx)) return sh_fail(ctx,"Cannot clear frontend IR");
        Ids nodes;
        auto visit=+[](void *user,sh_id id,const sh_node*,size_t)->int {
            try { static_cast<Ids*>(user)->push_back(id); return 1; }
            catch (...) { return 0; }
        };
        if (!sh_walk(ctx,SH_AST,visit,&nodes)) return sh_fail(ctx,"Cannot walk Pascal AST");
        // Preorder IDs are only internal handles. Emit every reachable node
        // before linking, including name-resolution edges back to declarations.
        std::map<sh_id,sh_id> ir;
        for (auto id:nodes) {
            const auto n=get(ctx,id);
            sh_semantic_type fact{};
            Text data=n.text;
            if (sh_semantic_type_at(ctx,id,&fact)) {
                if (!data.empty()) data+=" : ";
                data+=fact.spelling;
            }
            sh_instruction instruction{n.kind,data.c_str(),id};
            auto instruction_id=sh_emit(ctx,&instruction);
            if (instruction_id==SH_NONE) return sh_fail(ctx,sh_error(ctx));
            ir[id]=instruction_id;
        }
        for (auto id:nodes) {
            auto n=get(ctx,id);
            for (size_t j=0;j<n.count;++j) {
                sh_edge edge{ir.at(id),ir.at(n.children[j]),"operand"};
                if (!sh_connect(ctx,&edge)) return sh_fail(ctx,sh_error(ctx));
            }
            auto symbol=sh_semantic_declaration(ctx,id);
            if (symbol!=SH_NONE && ir.contains(symbol)) {
                sh_edge edge{ir.at(id),ir.at(symbol),"binding"};
                if (!sh_connect(ctx,&edge)) return sh_fail(ctx,sh_error(ctx));
            }
        }
        return 1;
    } catch (const std::exception &e) { return sh_fail(ctx,e.what()); }
    catch (...) { return sh_fail(ctx,"Unknown Pascal adapter failure"); }
}
inline sh_repair_verdict validate_repair(void*,const sh_repair_request *request,const char *preview,size_t size) {
    // Reproduce the original profile using a fresh context. This validates
    // this shipped profile, never arbitrary user pipeline callbacks.
    try {
        if (!request||!preview||size>input_limit||request->size>input_limit) return SH_REPAIR_UNKNOWN;
        std::unique_ptr<sh_context,decltype(&sh_free)> fresh(sh_new(),sh_free);
        if (!fresh||!install_pascal(fresh.get())) return SH_REPAIR_UNKNOWN;
        sh_options opt{};opt.no_preprocess=1;opt.no_scripts=1;
        opt.target="ast";opt.format="json";opt.sink="memory";
        if (sh_compile(fresh.get(),request->source,request->size,request->file,&opt))
            return SH_REPAIR_UNKNOWN;
        bool reproduced=false;
        for (size_t i=0;i<sh_diag_count(fresh.get());++i) {
            sh_diag_record d{};
            if (sh_diag_at(fresh.get(),i,&d)&&d.code&&d.message&&request->code&&request->message&&
                Text(d.code)==request->code&&Text(d.message)==request->message&&
                d.has_span==request->has_span&&(!d.has_span||(d.begin==request->begin&&d.end==request->end)))
                reproduced=true;
        }
        if (!reproduced) return SH_REPAIR_UNKNOWN;
        if (!sh_compile(fresh.get(),preview,size,request->file,&opt)) return SH_REPAIR_FAIL;
        return sh_semantic_status(fresh.get())==SH_SEMANTIC_CHECKED?SH_REPAIR_PASS:SH_REPAIR_UNKNOWN;
    } catch (...) { return SH_REPAIR_UNKNOWN; }
}
} // namespace pascal_detail

// Configure a fresh Shiba30 context for the independent Pascal profile.
// Call compile_pascal(), or pass sh_options.no_preprocess=1 with sh_compile.
// No callback userdata is borrowed and the profile is safe across independent
// contexts. A failed installation leaves the caller responsible for discarding
// that context, just as with a failed custom service installer.
inline bool install_pascal(sh_context *ctx) {
    if (!ctx) return false;
    using namespace pascal_detail;
    const sh_diag_descriptor descriptors[] = {
        {"pascal.lexical","Invalid Pascal token","Pascal lexer","",SH_DIAG_ERROR},
        {"pascal.parser.expected","Invalid Pascal syntax","Pascal parser","",SH_DIAG_ERROR},
        {"pascal.unsupported","Unsupported Pascal construct","Pascal parser","",SH_DIAG_ERROR},
        {"pascal.limit","Pascal profile limit exceeded","Pascal profile","",SH_DIAG_ERROR},
        {"pascal.semantic.structure","Invalid Pascal AST","Pascal semantics","",SH_DIAG_ERROR},
        {"pascal.semantic.unresolved","Unresolved Pascal name","Pascal semantics","",SH_DIAG_ERROR},
        {"pascal.semantic.duplicate","Duplicate Pascal declaration","Pascal semantics","",SH_DIAG_ERROR},
        {"pascal.semantic.type","Pascal type error","Pascal semantics","",SH_DIAG_ERROR},
        {"pascal.semantic.constant","Invalid Pascal constant","Pascal semantics","",SH_DIAG_ERROR},
        {"pascal.semantic.control","Invalid Pascal control variable","Pascal semantics","",SH_DIAG_ERROR}
    };
    for (const auto &descriptor:descriptors) if (!sh_diag_register(ctx,&descriptor)) return false;
    struct Contract { const char *kind; size_t low,high; };
    const Contract contracts[] = {
        {"pascal.program",2,2},{"pascal.block",1,token_limit},{"pascal.identifier",0,0},
        {"pascal.type_name",0,0},{"pascal.var",2,token_limit},{"pascal.const",2,2},
        {"pascal.type",2,2},{"pascal.procedure",3,3},{"pascal.function",4,4},
        {"pascal.parameters",0,token_limit},{"pascal.parameter",2,token_limit},
        {"pascal.assignment",2,2},{"pascal.call",1,token_limit},{"pascal.if",2,3},
        {"pascal.while",2,2},{"pascal.repeat",2,2},{"pascal.for",4,4},
        {"pascal.compound",0,token_limit},{"pascal.empty",0,0},{"pascal.group",1,1},
        {"pascal.unary",1,1},{"pascal.binary",2,2},{"pascal.integer",0,0},
        {"pascal.real",0,0},{"pascal.boolean",0,0},{"pascal.string",0,0}
    };
    for (const auto &contract:contracts)
        if (!sh_contract(ctx,contract.kind,contract.low,contract.high)) return false;
    return sh_register(ctx,SH_LANGUAGE,"pascal",parse,nullptr) &&
           sh_set_language(ctx,"pascal") &&
           sh_semantic_register(ctx,"pascal",analyze,nullptr) &&
           sh_semantic_select(ctx,"pascal") &&
           sh_add_pass(ctx,SH_ADAPT,adapt,nullptr) &&
           sh_repair_add_validator(ctx,"pascal-profile",validate_repair,nullptr);
}
inline bool compile_pascal(sh_context *ctx, std::string_view source, const char *filename,
                           sh_options options = {}) {
    options.no_preprocess=1;
    return sh_compile(ctx,source.data(),source.size(),filename,&options)!=0;
}
} // namespace shiba30::frontend
