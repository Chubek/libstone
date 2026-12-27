#include "tokens.hpp"
#include <liblr/LALR.hpp>
#include <liblr/RecursiveDescent.hpp>
#include <numeric>
#include <limits>

namespace lr = firestone::lr;
namespace {
constexpr std::array<string_view, 4> compositional_symbols{
    "@expression", "@statement", "@declaration", "@type"};
bool compositional_symbol(string_view s) {
    return std::find(compositional_symbols.begin(), compositional_symbols.end(), s) !=
           compositional_symbols.end();
}
struct CompositionLimit : std::runtime_error {
    CompositionLimit() : std::runtime_error("compositional ATX work limit exceeded") {}
};
}
struct Atx {
    sh_slot slot;
    string name, ebnf, keyword;
    int priority;
    size_t maxTokens;
    bool composed;
    lr::LRParser parser;
};
void register_atx(sh_context &c, const sh_atx_spec &spec) {
    require(spec.label && *spec.label && spec.ebnf && *spec.ebnf &&
                (!spec.keyword || *spec.keyword) && spec.max_tokens <= 512,
            "invalid ATX contract");
    try {
        auto grammar = lr::readEBNF(spec.ebnf);
        lr::LRParser parser(grammar);
        if (spec.keyword) {
            auto tokens = tokenize(spec.keyword);
            auto terminal = grammar.findTerminal(spec.keyword);
            require(tokens.size() == 1 && tokens[0].s == spec.keyword &&
                        terminal && !parser.table().actions(0, *terminal).empty(),
                    "reserved keyword must be a literal first terminal");
        }
        require(!parser.accepts({}), "nullable ATX grammar cannot consume a construct");
        bool composed = false;
        for (auto spelling : compositional_symbols)
            if (auto symbol = grammar.findTerminal(spelling)) {
                composed = true;
                // Embedded parsers may themselves encounter ATX extensions.
                // Requiring positive lexical progress before a call prevents
                // left recursion through the same insertion point.
                require(parser.table().actions(0, *symbol).empty(),
                        "compositional ATX requires lexical prefix before " + string(spelling));
            }
        c.atx.push_back(std::make_shared<Atx>(Atx{
            spec.slot, spec.label, spec.ebnf, spec.keyword ? spec.keyword : "",
            spec.priority, spec.max_tokens ? spec.max_tokens : 512, composed, std::move(parser)}));
    } catch (const std::exception &e) {
        throw std::runtime_error(string("ATX ") + spec.label + ": " + e.what());
    }
}
int sh_atx_at(const sh_context *c, size_t index, sh_atx_spec *out) {
    if (!c || !out || index >= c->atx.size()) return 0;
    const auto &x = *c->atx[index];
    *out = {x.slot, x.name.c_str(), x.ebnf.c_str(),
            x.keyword.empty() ? nullptr : x.keyword.c_str(), x.priority, x.maxTokens};
    return 1;
}
namespace {
bool specifier(string_view s) {
    return one(s, {"void",          "char",       "short",       "int",
                   "long",          "float",      "double",      "signed",
                   "unsigned",      "_Bool",      "bool",        "_Complex",
                   "_Decimal32",    "_Decimal64", "_Decimal128", "_BitInt",
                   "struct",        "union",      "enum",        "typeof",
                   "typeof_unqual", "__typeof__", "__int128",    "__builtin_va_list",
                   "_Float16",      "_Float32",   "_Float64",    "_Float128",
                   "_Float32x",     "_Float64x",  "_Float128x"});
}
bool qualifier(string_view s) {
    return one(s, {"const", "restrict", "volatile", "_Atomic", "__restrict", "__restrict__",
                   "__const", "__volatile__"});
}
bool storage(string_view s) {
    return one(s, {"auto", "constexpr", "extern", "register", "static", "thread_local",
                   "_Thread_local", "typedef"});
}
bool modifier(string_view s) {
    return one(s, {"inline", "_Noreturn", "_Alignas", "alignas", "__inline", "__inline__",
                   "__extension__"});
}
bool keyword(string_view s) {
    return specifier(s) || qualifier(s) || storage(s) || modifier(s) ||
           one(s, {"if",       "else",          "switch",        "case",     "default", "break",
                   "continue", "return",        "goto",          "do",       "while",   "for",
                   "sizeof",   "alignof",       "_Alignof",      "_Generic", "true",    "false",
                   "nullptr",  "static_assert", "_Static_assert"});
}
string category(Kind k) {
    static const char *names[] = {"punctuator", "identifier", "number",
                                  "string",     "character",  "other"};
    return names[k];
}
bool validLiteral(const Token &t) {
    auto &s = t.s;
    auto first = s.find_first_of("\"'");
    if (t.kind == character && first + 2 == s.size()) return false;
    for (size_t i = first + 1; i + 1 < s.size(); ++i) {
        if (s[i] != '\\') continue;
        char escape = s[++i];
        if (string_view("abfnrtv\\'\"?01234567").find(escape) != string_view::npos) continue;
        if (escape != 'x' && escape != 'u' && escape != 'U') return false;
        size_t count = escape == 'u' ? 4 : escape == 'U' ? 8 : 1;
        while (count--) {
            if (++i + 1 >= s.size() || !isxdigit((unsigned char)s[i])) return false;
        }
    }
    return true;
}
bool validNumber(string_view s) {
    size_t i = 0;
    auto read = [&](unsigned base) {
        size_t start = i;
        auto digit = [&] {
            if (i >= s.size()) return false;
            unsigned char c = s[i];
            return base == 16 ? isxdigit(c) != 0 : c >= '0' && c < '0' + base;
        };
        while (digit()) {
            ++i;
            if (i < s.size() && s[i] == '\'') {
                ++i;
                if (!digit()) return false;
            }
        }
        return i > start;
    };
    bool hex = s.starts_with("0x") || s.starts_with("0X");
    bool bin = s.starts_with("0b") || s.starts_with("0B");
    if (hex || bin) i = 2;
    unsigned base = hex ? 16 : bin ? 2 : 10;
    bool digits = read(base);
    bool point = !bin && i < s.size() && s[i] == '.';
    if (point) {
        ++i;
        digits = read(base) || digits;
    }
    if (!digits) return false;
    bool exponent = !bin && i < s.size() && tolower((unsigned char)s[i]) == (hex ? 'p' : 'e');
    if (exponent) {
        if (++i < s.size() && (s[i] == '+' || s[i] == '-')) ++i;
        if (!read(10)) return false;
    }
    auto suffix = s.substr(i);
    if (point || exponent) {
        if (hex && !exponent) return false;
        return one(suffix, {"", "f", "F", "l", "L"}) ||
               (!hex && one(suffix, {"df", "dd", "dl", "DF", "DD", "DL"}));
    }
    if (!hex && !bin && s[0] == '0' && s.substr(0, i).find_first_of("89") != string_view::npos)
        return false;
    if (suffix.starts_with("u") || suffix.starts_with("U"))
        suffix.remove_prefix(1);
    else if (suffix.ends_with("u") || suffix.ends_with("U"))
        suffix.remove_suffix(1);
    return one(suffix, {"", "l", "L", "ll", "LL", "wb", "WB"});
}
struct Guard {
    int &depth;
    explicit Guard(int &d) : depth(d) { require(++depth < 256, "syntax nesting limit exceeded"); }
    ~Guard() { --depth; }
};
class Parser {
    enum class SpecContext { Declaration, Type, CompoundLiteral };

    sh_context &c;
    Tree &ast;
    Tokens raw, ts;
    vector<lr::Symbol> symbols;
    lr::RecursiveDescent cursor;
    vector<std::map<string, bool>> scopes{{}};
    std::map<sh_id, std::map<string, bool>> parameterScopes;
    int depth = 0;
    int speculative = 0;
    size_t compositionEnd = std::numeric_limits<size_t>::max();
    size_t compositionWork = 0;

    size_t pos() const { return cursor.position(); }
    const Token &peek(size_t offset = 0) const {
        static const Token eof{"", other, 0, 0, 1, false, {}};
        if (offset >= remaining()) return eof;
        auto id = cursor.peek(offset);
        return id ? ts[*id] : eof;
    }
    size_t remaining() const {
        return std::min(cursor.remaining(), compositionEnd > pos() ? compositionEnd - pos() : 0);
    }
    bool atEnd() const { return remaining() == 0; }
    const string &word(size_t n = 0) const { return peek(n).s; }
    bool is(string_view s) const { return word() == s; }
    bool eat(string_view s) {
        if (!is(s)) return false;
        cursor.take();
        return true;
    }
    [[noreturn]] void error(string message) const {
        size_t line = atEnd() ? (ts.empty() ? 1 : ts.back().line) : peek().line;
        const char *where = c.file.c_str();
        if (c.customPrepared || !c.origins.empty())
            sh_location(&c, atEnd() ? c.source.size() : peek().begin, &where, &line);
        auto text = message + (atEnd() ? " at end of input" : " near '" + word() + "'");
        auto begin = atEnd() ? c.source.size() : peek().begin;
        auto end = atEnd() ? begin : peek().end;
        auto span = c.originalSpan(begin,end);
        if (!speculative) c.diagnostics.report("shiba.parser", SH_DIAG_ERROR, text, span, where, line);
        throw std::runtime_error(string(where) + ":" + std::to_string(line) + ": " + text);
    }
    void need(string_view s) {
        if (!eat(s)) error("expected '" + string(s) + "'");
    }
    string take() {
        if (atEnd()) error("unexpected end");
        return ts[*cursor.take()].s;
    }
    bool id() const { return peek().kind == ident && !keyword(word()); }
    string name() {
        if (!id()) error("expected identifier");
        return take();
    }
    sh_id node(size_t start, string kind, Ids children = {}, string text = {}) {
        require(pos() > start, "empty syntax node");
        return ast.add({std::move(kind), std::move(text), ts[start].begin, ts[pos() - 1].end,
                        std::move(children)});
    }
    sh_id leaf(string kind) {
        size_t start = pos();
        string text = take();
        return node(start, std::move(kind), {}, text);
    }
    bool typeName(const string &x) const {
        auto key = identifier_key(x);
        for (auto it = scopes.rbegin(); it != scopes.rend(); ++it)
            if (it->contains(key)) return it->at(key);
        return false;
    }
    bool typeStart(size_t n = 0) const {
        return specifier(word(n)) || qualifier(word(n)) ||
               (peek(n).kind == ident && typeName(word(n))) ||
               one(word(n), {"alignas", "_Alignas"});
    }
    bool declarationStart() const {
        return typeStart() || storage(word()) || modifier(word()) ||
               one(word(), {"static_assert", "_Static_assert"});
    }
    // A speculative composed rule may parse ordinary C declarations, nested
    // extensions and parameter scopes. Restore *all* mutable parser state,
    // not only the token cursor. Only the winning terminal path is replayed.
    struct Checkpoint {
        Parser &p;
        size_t position = p.pos(), count = p.ast.nodes.size(), end = p.compositionEnd;
        int depth = p.depth, speculative = p.speculative;
        decltype(scopes) savedScopes = p.scopes;
        decltype(parameterScopes) savedParameters = p.parameterScopes;
        decltype(sh_context::extensionNodes) savedExtensions = p.c.extensionNodes;
        bool commit = false;
        ~Checkpoint() {
            if (commit) return;
            p.cursor.restore(position);
            p.ast.nodes.resize(count);
            p.scopes.swap(savedScopes);
            p.parameterScopes.swap(savedParameters);
            p.c.extensionNodes.swap(savedExtensions);
            p.depth = depth;
            p.speculative = speculative;
            p.compositionEnd = end;
        }
    };
    void compositionTick() {
        if (++compositionWork > 100000) throw CompositionLimit();
    }
    // Advance one LR lookahead through deterministic reductions and a shift,
    // or check EOF acceptance. State is published only on success.
    bool lrAdvance(const lr::LRTable &table, vector<lr::LRState> &stack,
                   lr::Symbol token, bool eof = false) {
        auto next = stack;
        for (;;) {
            compositionTick();
            const auto &actions = table.actions(next.back(), token);
            if (actions.empty()) return false;
            const auto action = actions.front();
            if (action.kind == lr::LRActionKind::accept) return eof;
            if (action.kind == lr::LRActionKind::shift) {
                if (eof) return false;
                next.push_back(action.target);
                stack.swap(next);
                return true;
            }
            const auto &prod = table.grammar().productions().at(action.target);
            require(prod.rhs.size() < next.size(), "invalid compositional LR state");
            next.resize(next.size() - prod.rhs.size());
            next.push_back(table.goTo(next.back(), prod.lhs).value());
        }
    }
    sh_id embedded(string_view symbol) {
        if (symbol == "@expression") return expr(2); // comma-free, like a C call argument
        if (symbol == "@statement") return scopedStatement();
        if (symbol == "@declaration") return declaration();
        if (symbol == "@type") return typeExpr();
        throw std::logic_error("unknown compositional ATX symbol");
    }
    std::optional<lr::Symbol> tokenSymbol(const lr::Grammar &g) const {
        auto s = g.findTerminal(word());
        if (!s) s = g.findTerminal("@" + category(peek().kind));
        if (!s && peek().kind == ident) s = g.findTerminal("@id");
        return s;
    }
    struct Match {
        size_t tokens = 0;
        vector<lr::Symbol> path;
    };
    Match composedMatch(const Atx &rule) {
        Checkpoint whole{*this};
        ++speculative;
        const auto start = pos();
        compositionEnd = std::min(compositionEnd, start + rule.maxTokens);
        const auto &table = rule.parser.table();
        const auto &grammar = table.grammar();
        vector<lr::LRState> states{0};
        vector<lr::Symbol> path;
        Match best;
        while (!atEnd()) {
            compositionTick();
            bool consumed = false;
            // Literal/token categories first, then embedded parser slots.
            if (auto symbol = tokenSymbol(grammar); symbol &&
                lrAdvance(table, states, *symbol)) {
                leaf(category(peek().kind));
                path.push_back(*symbol);
                consumed = true;
            } else {
                for (auto spelling : compositional_symbols) {
                    auto symbol = grammar.findTerminal(spelling);
                    if (!symbol) continue;
                    auto candidate = states;
                    if (!lrAdvance(table, candidate, *symbol)) continue;
                    Checkpoint component{*this};
                    const auto before = pos();
                    try {
                        embedded(spelling);
                        if (pos() <= before || pos() > compositionEnd) continue;
                    } catch (const CompositionLimit &) {
                        throw;
                    } catch (const std::runtime_error &) {
                        continue;
                    }
                    component.commit = true;
                    states.swap(candidate);
                    path.push_back(*symbol);
                    consumed = true;
                    break;
                }
            }
            if (!consumed) break;
            auto check = states;
            if (lrAdvance(table, check, grammar.eof(), true))
                best = {pos() - start, path};
        }
        return best;
    }
    Ids replayComposed(const Atx &rule, const Match &match) {
        const auto start = pos();
        const auto previous = compositionEnd;
        compositionEnd = std::min(compositionEnd, start + rule.maxTokens);
        struct Restore { size_t &target, original; ~Restore() { target = original; } }
            restore{compositionEnd, previous};
        Ids children;
        const auto &grammar = rule.parser.table().grammar();
        for (auto symbol : match.path) {
            compositionTick();
            const auto &name = grammar.symbols().at(symbol).name;
            if (compositional_symbol(name))
                children.push_back(embedded(name));
            else {
                require(!atEnd() && tokenSymbol(grammar) == symbol,
                        "compositional ATX replay mismatch");
                children.push_back(leaf(category(peek().kind)));
            }
        }
        require(pos() - start == match.tokens, "compositional ATX replay span mismatch");
        return children;
    }
    sh_id extension(sh_slot slot) {
        size_t n = 0;
        if (atEnd() || c.atx.empty()) return SH_NONE;
        const Atx *winner = nullptr;
        Match winnerMatch;
        bool reserved = std::any_of(c.atx.begin(), c.atx.end(), [&](const auto &x) {
            return x->slot == slot && x->keyword == word();
        });
        string expected;
        for (const auto &x : c.atx) {
            if (x->slot != slot) continue;
            if (reserved ? x->keyword != word() : !x->keyword.empty()) continue;
            if (reserved) {
                if (!expected.empty()) expected += " or ";
                expected += x->name;
            }
            const auto &g = x->parser.table().grammar();
            // Cheap initial-terminal filter avoids copying parser state for
            // unrelated composed rules at every ordinary C expression.
            if (x->composed) {
                auto first = tokenSymbol(g);
                if (!first || x->parser.table().actions(0, *first).empty()) continue;
                auto match = composedMatch(*x);
                if (match.tokens && (match.tokens > n ||
                    (match.tokens == n && winner && x->priority > winner->priority))) {
                    n = match.tokens;
                    winner = x.get();
                    winnerMatch = std::move(match);
                }
                continue;
            }
            vector<lr::Symbol> input;
            while (input.size() < x->maxTokens && input.size() < remaining()) {
                auto &t = peek(input.size());
                auto s = g.findTerminal(t.s);
                if (!s) s = g.findTerminal("@" + category(t.kind));
                if (!s && t.kind == ident) s = g.findTerminal("@id");
                if (!s || (input.empty() && x->parser.table().actions(0, *s).empty())) break;
                input.push_back(*s);
            }
            // Try the longest viable span first. Do not reparse shorter spans
            // once this rule has won, or test a tie that cannot beat the winner.
            while (!input.empty() && (input.size() > n ||
                   (input.size() == n && winner && x->priority > winner->priority))) {
                if (x->parser.accepts(input)) {
                    n = input.size();
                    winner = x.get();
                    winnerMatch = {};
                    break;
                }
                input.pop_back();
            }
        }
        if (!winner && reserved) error("expected ATX " + expected);
        if (!winner) return SH_NONE;
        auto start = pos();
        Ids ch;
        if (winner->composed) ch = replayComposed(*winner, winnerMatch);
        else for (size_t j = 0; j < n; ++j)
            ch.push_back(leaf(category(peek().kind)));
        auto id = node(start, winner->name, std::move(ch));
        c.extensionNodes.emplace(id, std::make_pair(slot, winner->name));
        return id;
    }
    void balanced() {
        Guard guard(depth);
        string close = is("(") ? ")" : is("[") ? "]" : "}";
        take();
        while (!eat(close)) {
            if (one(word(), {"(", "[", "{"}))
                balanced();
            else if (one(word(), {")", "]", "}"}))
                error("unbalanced delimiter");
            else
                take();
        }
    }
    bool attr() const {
        return (is("[") && word(1) == "[") ||
               one(word(), {"__attribute__", "__attribute", "__declspec"});
    }
    Ids attributes() {
        Ids ch;
        while (attr()) {
            size_t start = pos();
            if (eat("[")) {
                need("[");
                while (!is("]")) {
                    if (eat(",")) continue;
                    if (peek().kind != ident) error("expected attribute name");
                    take();
                    if (eat("::")) {
                        if (peek().kind != ident) error("expected attribute name");
                        take();
                    }
                    if (is("(")) balanced();
                    if (!is("]")) need(",");
                }
                need("]");
                need("]");
            } else {
                take();
                if (!is("(")) error("expected attribute arguments");
                balanced();
            }
            ch.push_back(
                node(start, "attribute", {},
                     c.source.substr(ts[start].begin, ts[pos() - 1].end - ts[start].begin)));
        }
        return ch;
    }
    void attrs(Ids &ch) {
        auto vec = attributes();
        ch.insert(ch.end(), vec.begin(), vec.end());
    }
    sh_id aggregate() {
        Guard guard(depth);
        auto start = pos();
        auto kind = take();
        auto ch = attributes();
        string tag;
        if (id()) tag = take();
        // In a member declaration the colon can also introduce an unnamed bit-field.
        bool fixed = kind == "enum" && is(":") && typeStart(1);
        if (fixed) {
            take();
            ch.push_back(specs(SpecContext::Type));
        }
        if (eat("{")) {
            if (kind == "enum") {
                do {
                    size_t p = pos();
                    string key = name();
                    auto values = attributes();
                    if (eat("=")) values.push_back(expr(3));
                    scopes.back()[identifier_key(key)] = false;
                    ch.push_back(node(p, "enumerator", std::move(values), key));
                } while (eat(",") && !is("}"));
            } else {
                while (!is("}"))
                    ch.push_back(declaration(false, true));
            }
            need("}");
        } else if (tag.empty())
            error("anonymous type needs a definition");
        else if (fixed && !is(";"))
            error("a fixed enum underlying type requires a definition or a standalone declaration");
        return node(start, kind, std::move(ch), tag);
    }
    sh_id specs(SpecContext context = SpecContext::Declaration, bool *isTypedef = nullptr) {
        Guard guard(depth);
        size_t start = pos();
        Ids ch;
        bool type = false, infer = false;
        if (context == SpecContext::CompoundLiteral)
            while (storage(word())) ch.push_back(leaf("specifier"));
        for (;;) {
            auto key = word();
            auto p = pos();
            if (attr()) {
                attrs(ch);
                continue;
            }
            if (one(key, {"struct", "union", "enum"})) {
                ch.push_back(aggregate());
                type = true;
                continue;
            }
            if (one(key,
                    {"_BitInt", "typeof", "typeof_unqual", "__typeof__", "alignas", "_Alignas"}) ||
                (key == "_Atomic" && word(1) == "(")) {
                take();
                need("(");
                bool typeofSpecifier = one(key, {"typeof", "typeof_unqual", "__typeof__"});
                bool asType = key == "_Atomic" || (key != "_BitInt" && typeStart());
                sh_id arg = asType ? typeExpr() : expr(typeofSpecifier ? 1 : 3);
                need(")");
                ch.push_back(node(p, "specifier", {arg}, key));
                if (!one(key, {"alignas", "_Alignas"})) type = true;
                continue;
            }
            if (specifier(key))
                type = true;
            else if (context == SpecContext::Declaration && (storage(key) || modifier(key))) {
                if (key == "typedef" && isTypedef) *isTypedef = true;
                if (key == "auto") infer = true;
            } else if (!qualifier(key) && key != "__extension__") {
                if (type || peek().kind != ident || !typeName(key)) break;
                type = true;
            }
            ch.push_back(leaf("specifier"));
        }
        if (!type && !infer) error("expected type specifier");
        return node(start, "specifiers", std::move(ch));
    }
    sh_id typeExpr(SpecContext context = SpecContext::Type) {
        size_t start = pos();
        Ids ch{specs(context)};
        if (is("*") || is("(") || is("[")) {
            auto decl = declarator(nullptr, true);
            checkArrayQualifiers(decl, false);
            ch.push_back(decl);
        }
        return node(start, "type", std::move(ch));
    }
    sh_id declarator(string *out, bool optional = false) {
        Guard guard(depth);
        size_t start = pos();
        Ids ch;
        while (is("*")) {
            auto p = pos();
            take();
            auto q = attributes();
            while (qualifier(word()))
                q.push_back(leaf("qualifier"));
            ch.push_back(node(p, "pointer", std::move(q)));
        }
        if (out && id()) {
            *out = word();
            ch.push_back(leaf("name"));
            attrs(ch);
        } else if (is("(") &&
                   (!optional || (!typeStart(1) && word(1) != ")" && word(1) != "..."))) {
            take();
            ch.push_back(declarator(out, optional));
            need(")");
        } else if (!optional)
            error("expected declarator");
        for (;;) {
            auto p = pos();
            if (is("[") && word(1) != "[") {
                take();
                Ids dim;
                bool hasStatic = is("static");
                if (hasStatic) dim.push_back(leaf("qualifier"));
                while (qualifier(word()))
                    dim.push_back(leaf("qualifier"));
                if (is("static")) {
                    if (hasStatic) error("duplicate static in array declarator");
                    hasStatic = true;
                    dim.push_back(leaf("qualifier"));
                }
                if (hasStatic && (is("]") || (is("*") && word(1) == "]")))
                    error("static array declarator requires a size");
                if (is("*") && word(1) == "]")
                    dim.push_back(leaf("vla"));
                else if (!is("]"))
                    dim.push_back(expr(2));
                need("]");
                attrs(dim);
                ch.push_back(node(p, "array", std::move(dim)));
            } else if (eat("(")) {
                Ids params;
                scopes.emplace_back();
                if (!is(")")) {
                    do {
                        auto b = pos();
                        if (is("...")) {
                            params.push_back(leaf("variadic"));
                            break;
                        }
                        auto sub = attributes();
                        sub.push_back(specs());
                        string arg;
                        if (!is(",") && !is(")")) {
                            auto decl = declarator(&arg, true);
                            checkArrayQualifiers(decl, true);
                            sub.push_back(decl);
                        }
                        if (!arg.empty()) scopes.back()[identifier_key(arg)] = false;
                        params.push_back(node(b, "parameter", std::move(sub), arg));
                    } while (eat(","));
                }
                need(")");
                auto parameterScope = std::move(scopes.back());
                scopes.pop_back();
                attrs(params);
                auto parameterList = node(p, "parameters", std::move(params));
                parameterScopes.emplace(parameterList, std::move(parameterScope));
                ch.push_back(parameterList);
            } else
                break;
        }
        attrs(ch);
        if (start == pos()) error("expected declarator");
        return node(start, "declarator", std::move(ch), out ? *out : "");
    }
    sh_id firstDerived(sh_id declarator) const {
        // Follow the declarator out from its name: a suffix binds before a prefix pointer.
        sh_id pointer = SH_NONE;
        for (auto child : ast.nodes[declarator].children) {
            const auto &kind = ast.nodes[child].kind;
            if (kind == "declarator") {
                if (auto inner = firstDerived(child); inner != SH_NONE) return inner;
            } else if (kind == "array" || kind == "parameters")
                return child;
            else if (kind == "pointer")
                pointer = child;
        }
        return pointer;
    }
    void checkArrayQualifiers(sh_id decl, bool parameter) {
        auto outer = parameter ? firstDerived(decl) : SH_NONE;
        auto check = [&](auto &&self, sh_id id) -> void {
            const auto &n = ast.nodes[id];
            if (n.kind == "parameters") return;
            if (n.kind == "array" && id != outer)
                for (auto child : n.children)
                    if (ast.nodes[child].kind == "qualifier")
                        error("array qualifiers and static require an outermost parameter array");
            if (n.kind == "declarator")
                for (auto child : n.children) self(self, child);
        };
        check(check, decl);
    }
    sh_id init() {
        Guard guard(depth);
        auto start = pos();
        if (!eat("{")) return expr(2);
        Ids ch;
        while (!is("}")) {
            auto p = pos();
            Ids val;
            while (is(".") || is("[")) {
                auto d = pos();
                if (eat(".")) {
                    auto key = name();
                    val.push_back(node(d, "field", {}, key));
                } else {
                    take();
                    auto index = expr(3);
                    need("]");
                    val.push_back(node(d, "index", {index}));
                }
            }
            if (!val.empty()) need("=");
            val.push_back(init());
            ch.push_back(node(p, "item", std::move(val)));
            if (!eat(",")) break;
        }
        need("}");
        return node(start, "initializer", std::move(ch));
    }
    sh_id declaration(bool global = false, bool member = false) {
        Guard guard(depth);
        auto start = pos();
        if (auto ext = extension(SH_DECLARATION); ext != SH_NONE) return ext;
        auto ch = attributes();
        if ((!ch.empty() || global) && eat(";"))
            return node(start, "empty-declaration", std::move(ch));
        if (eat("static_assert") || eat("_Static_assert")) {
            need("(");
            ch.push_back(expr(3));
            if (eat(",")) {
                if (peek().kind != literal) error("expected static assertion message");
                do {
                    ch.push_back(leaf("string"));
                } while (peek().kind == literal);
            }
            need(")");
            need(";");
            return node(start, "static-assert", std::move(ch));
        }
        bool alias = false;
        ch.push_back(specs(member ? SpecContext::Type : SpecContext::Declaration, &alias));
        bool first = true;
        if (!is(";")) do {
                size_t p = pos();
                string key;
                Ids sub;
                if (!member || !is(":")) {
                    auto decl = declarator(&key);
                    checkArrayQualifiers(decl, false);
                    sub.push_back(decl);
                }
                if (!member && one(word(), {"__asm", "__asm__"})) {
                    auto p = pos();
                    take();
                    need("(");
                    if (peek().kind != literal) error("expected assembler symbol");
                    while (peek().kind == literal)
                        take();
                    need(")");
                    sub.push_back(
                        node(p, "asm-name", {},
                             c.source.substr(ts[p].begin, ts[pos() - 1].end - ts[p].begin)));
                    attrs(sub);
                }
                if (!member) scopes.back()[identifier_key(key)] = alias;
                if (global && first && !alias && is("{")) {
                    auto params = firstDerived(sub[0]);
                    if (params == SH_NONE || ast.nodes[params].kind != "parameters")
                        error("function definition requires a function declarator");
                    ch.insert(ch.end(), sub.begin(), sub.end());
                    ch.push_back(compound(params));
                    return node(start, "function", std::move(ch), key);
                }
                if (member && eat(":")) sub.push_back(expr(3));
                if (!member && !alias && eat("=")) sub.push_back(init());
                ch.push_back(node(p, member ? "member" : "binding", std::move(sub), key));
                first = false;
            } while (eat(","));
        need(";");
        return node(start, alias ? "typedef" : "declaration", std::move(ch));
    }
    sh_id parenthesizedType() {
        bool hasStorage = storage(word());
        auto type = typeExpr(hasStorage ? SpecContext::CompoundLiteral : SpecContext::Type);
        need(")");
        if (hasStorage && !is("{"))
            error("storage class in a type operand requires a compound literal");
        return type;
    }
    sh_id prefix() {
        auto start = pos();
        if (auto ext = extension(SH_PRIMARY); ext != SH_NONE) return postfix(start, ext);
        if (one(word(), {"++", "--", "&", "*", "+", "-", "~", "!", "sizeof", "alignof", "_Alignof",
                         "__extension__"})) {
            auto op = take();
            sh_id operand;
            if (one(op, {"alignof", "_Alignof"})) {
                need("(");
                operand = typeExpr();
                need(")");
            } else if (op == "sizeof" && is("(") &&
                (typeStart(1) || storage(word(1)))) {
                take();
                operand = parenthesizedType();
                if (is("{")) {
                    auto value = init();
                    operand =
                        postfix(start + 1, node(start + 1, "compound-literal", {operand, value}));
                }
            } else
                operand = expr(14);
            return node(start, "unary", {operand}, op);
        }
        sh_id result;
        if (eat("(")) {
            if (typeStart() || storage(word())) {
                auto type = parenthesizedType();
                if (!is("{")) return node(start, "cast", {type, expr(14)});
                result = node(start, "compound-literal", {type, init()});
            } else {
                auto inner = expr();
                need(")");
                result = node(start, "group", {inner});
            }
        } else if (eat("_Generic")) {
            need("(");
            Ids ch{expr(2)};
            need(",");
            do {
                auto p = pos();
                Ids pair;
                if (is("default"))
                    pair.push_back(leaf("default"));
                else
                    pair.push_back(typeExpr());
                need(":");
                pair.push_back(expr(2));
                ch.push_back(node(p, "association", std::move(pair)));
            } while (eat(","));
            need(")");
            result = node(start, "generic", std::move(ch));
        } else if (peek().kind == literal) {
            Ids strings;
            do {
                strings.push_back(leaf("string"));
            } while (peek().kind == literal);
            result = node(start, "string-literal", std::move(strings));
        } else if (peek().kind == number) {
            if (!validNumber(word())) error("invalid number");
            result = leaf("number");
        } else if (peek().kind == character) {
            result = leaf("character");
        } else if (one(word(), {"true", "false", "nullptr"}))
            result = leaf("constant");
        else if (id() && !typeName(word()))
            result = leaf("identifier");
        else
            error("expected expression");
        return postfix(start, result);
    }
    sh_id postfix(size_t start, sh_id left) {
        while (true) {
            if (eat("(")) {
                Ids args{left};
                if (!is(")")) do {
                        args.push_back(expr(2));
                    } while (eat(","));
                need(")");
                left = node(start, "call", std::move(args));
            } else if (eat("[")) {
                auto index = expr();
                need("]");
                left = node(start, "subscript", {left, index});
            } else if (is(".") || is("->")) {
                auto op = take();
                if (!id()) error("expected member name");
                left = node(start, "access", {left, leaf("name")}, op);
            } else if (is("++") || is("--")) {
                auto op = take();
                left = node(start, "postfix", {left}, op);
            } else
                break;
        }
        return left;
    }
    sh_id expr(int min = 1) {
        Guard guard(depth);
        size_t start = pos();
        auto left = prefix();
        while (precedence(word()) >= min) {
            auto op = take();
            int p = precedence(op);
            if (op == "?") {
                auto yes = expr();
                need(":");
                left = node(start, "conditional", {left, yes, expr(3)});
            } else {
                auto right = expr(p == 2 ? p : p + 1);
                left = node(start, p == 2 ? "assignment" : "binary", {left, right}, op);
            }
        }
        return left;
    }
    sh_id compound(sh_id params = SH_NONE) {
        auto start = pos();
        need("{");
        scopes.emplace_back();
        if (params != SH_NONE) scopes.back() = parameterScopes.at(params);
        Ids ch;
        while (!eat("}")) {
            if (atEnd()) error("missing '}'");
            auto checkpoint = pos();
            size_t mark = ast.nodes.size();
            if (attr()) attributes();
            bool decl = declarationStart() && word(1) != ":";
            cursor.restore(checkpoint);
            ast.nodes.resize(mark);
            if (decl)
                ch.push_back(declaration());
            else if (auto ext = extension(SH_DECLARATION); ext != SH_NONE)
                ch.push_back(ext);
            else
                ch.push_back(statement(true));
        }
        scopes.pop_back();
        return node(start, "compound", std::move(ch));
    }
    sh_id paren() {
        need("(");
        auto value = expr();
        need(")");
        return value;
    }
    sh_id scopedStatement() {
        scopes.emplace_back();
        auto result = statement();
        scopes.pop_back();
        return result;
    }
    sh_id statement(bool blockItem = false) {
        Guard guard(depth);
        auto start = pos();
        if (auto ext = extension(SH_STATEMENT); ext != SH_NONE) return ext;
        if (attr()) {
            auto ch = attributes();
            ch.push_back(statement(blockItem));
            return node(start, "attributed", std::move(ch));
        }
        if (is("{")) return compound();
        string key = word();
        Ids ch;
        if ((id() && word(1) == ":") || is("case") || is("default")) {
            take();
            if (key == "case") ch.push_back(expr(3));
            need(":");
            if (!blockItem) ch.push_back(statement());
            return node(start, "label", std::move(ch), key);
        }
        if (eat("if") || eat("switch") || eat("while")) {
            scopes.emplace_back();
            ch.push_back(paren());
            ch.push_back(scopedStatement());
            if (key == "if" && eat("else")) ch.push_back(scopedStatement());
            scopes.pop_back();
        } else if (eat("do")) {
            scopes.emplace_back();
            ch.push_back(scopedStatement());
            need("while");
            ch.push_back(paren());
            need(";");
            scopes.pop_back();
        } else if (eat("for")) {
            need("(");
            scopes.emplace_back();
            if (declarationStart() || attr())
                ch.push_back(declaration());
            else {
                size_t p = pos();
                Ids v;
                if (!is(";")) v.push_back(expr());
                need(";");
                ch.push_back(node(p, "for-init", std::move(v)));
            }
            size_t p = pos();
            Ids v;
            if (!is(";")) v.push_back(expr());
            need(";");
            ch.push_back(node(p, "for-test", std::move(v)));
            if (!is(")")) ch.push_back(expr());
            need(")");
            ch.push_back(scopedStatement());
            scopes.pop_back();
        } else if (eat("return")) {
            if (!is(";")) ch.push_back(expr());
            need(";");
        } else if (eat("break") || eat("continue"))
            need(";");
        else if (eat("goto")) {
            if (!id()) error("expected label");
            ch.push_back(leaf("name"));
            need(";");
        } else {
            key = "expression-statement";
            if (!is(";")) ch.push_back(expr());
            need(";");
        }
        return node(start, key, std::move(ch));
    }
    // Merge syntax spans with the original token stream. Every byte belongs
    // to precisely one concrete leaf, including skipped pragmas and comments.
    sh_id concrete(sh_id id, size_t &index) {
        Guard guard(depth);
        auto &tree = c.trees[SH_CST];
        auto &n = ast.nodes[id];
        Ids children;
        size_t off = n.begin;
        auto fill = [&](size_t end) {
            while (off < end) {
                size_t next = end;
                string kind = "trivia";
                if (index < raw.size() && raw[index].begin < end) {
                    if (raw[index].begin > off)
                        next = raw[index].begin;
                    else {
                        kind = category(raw[index].kind);
                        next = raw[index++].end;
                    }
                }
                require(off < next && next <= end, "overlapping concrete spans");
                children.push_back(
                    tree.add({kind, c.source.substr(off, next - off), off, next, {}}));
                off = next;
            }
        };
        for (auto child : n.children) {
            const auto &span = ast.nodes[child];
            require(span.begin >= off && span.end <= n.end, "invalid syntax child span");
            fill(span.begin);
            children.push_back(concrete(child, index));
            off = span.end;
        }
        fill(n.end);
        return tree.add({n.kind, "", n.begin, n.end, std::move(children)});
    }

  public:
    explicit Parser(sh_context &ctx)
        : c(ctx), ast(ctx.trees[SH_AST]), raw(tokenize(ctx.source)), cursor(symbols) {
        static const std::map<string, string> digraphs = {
            {"<:", "["}, {":>", "]"}, {"<%", "{"}, {"%>", "}"}};
        for (size_t i = 0; i < raw.size(); ++i) {
            auto x = raw[i];
            if (one(x.s, {"#", "%:"}) && (!i || raw[i - 1].line != x.line) && i + 1 < raw.size() &&
                raw[i + 1].is("pragma") && raw[i + 1].line == x.line) {
                while (i + 1 < raw.size() && raw[i + 1].line == x.line)
                    ++i;
                continue;
            }
            if ((x.kind == literal || x.kind == character) && !validLiteral(x))
                throw std::runtime_error(c.file + ":" + std::to_string(x.line) +
                                         ": invalid quoted literal");
            if (digraphs.contains(x.s)) x.s = digraphs.at(x.s);
            symbols.push_back(ts.size());
            ts.push_back(std::move(x));
        }
    }
    void parse() {
        Ids units;
        while (!atEnd())
            units.push_back(declaration(true));
        ast.root = ast.add({"translation-unit", "", 0, c.source.size(), std::move(units)});
        size_t index = 0;
        c.trees[SH_CST].root = concrete(ast.root, index);
    }
};
} // namespace
void parse_c(sh_context &c) {
    Parser(c).parse();
}
