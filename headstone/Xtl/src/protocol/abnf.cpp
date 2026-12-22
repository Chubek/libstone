#include "abnf.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <map>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace xtl::protocol {
namespace {
constexpr std::size_t max_grammar = 65536, max_productions = 8192;
constexpr std::size_t max_repeat = 4096, max_chart = 65536;
constexpr std::size_t max_items = 250000, max_steps = 3000000;
constexpr std::size_t none = std::numeric_limits<std::size_t>::max();

[[noreturn]] void error(const std::string& message) {
    throw std::runtime_error("ABNF: " + message);
}
bool alpha(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
bool digit(char c) { return c >= '0' && c <= '9'; }
char lower(char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; }
std::string fold(std::string_view s) {
    std::string r(s);
    for (auto& c : r) c = lower(c);
    return r;
}
bool ws(char c) { return c == ' ' || c == '\t'; }

struct Symbol {
    int rule = -1; // negative: one-byte terminal
    std::array<bool, 256> bytes{};
};
using Sequence = std::vector<Symbol>;
struct Production { int lhs; Sequence rhs; };
struct Rules {
    std::map<std::string, int> names;
    std::vector<std::string> labels;
    std::vector<std::vector<std::size_t>> productions;
    std::vector<Production> all;
    std::vector<bool> defined;
    int start = -1, root = -1;
    std::size_t symbol_count = 0;
    int fresh(std::string label = {}) {
        if (labels.size() >= max_productions) error("too many rules");
        int id = int(labels.size());
        labels.push_back(std::move(label)); productions.emplace_back(); defined.push_back(false);
        return id;
    }
    int named(std::string name) {
        auto it = names.find(name);
        if (it != names.end()) return it->second;
        int id = fresh(name);
        names.emplace(std::move(name), id);
        return id;
    }
    static Symbol ref(int id) { Symbol s; s.rule = id; return s; }
    static Symbol range(unsigned lo, unsigned hi) {
        Symbol s;
        for (auto i = lo; i <= hi; ++i) s.bytes[i] = true;
        return s;
    }
    void add(int lhs, Sequence rhs) {
        if (all.size() >= max_productions || rhs.size() > max_repeat ||
            symbol_count + rhs.size() > 131072)
            error("grammar exceeds production limit");
        symbol_count += rhs.size();
        productions[lhs].push_back(all.size());
        all.push_back({lhs, std::move(rhs)});
        defined[lhs] = true;
    }
    int alternatives(std::vector<Sequence> alternatives) {
        int id = fresh();
        for (auto& seq : alternatives) add(id, std::move(seq));
        return id;
    }
    void core() {
        auto put = [&](const char* name, Sequence seq) { add(named(name), std::move(seq)); };
        put("alpha", {range('A','Z')}); put("alpha", {range('a','z')});
        put("bit", {range('0','1')}); put("char", {range(1,127)});
        put("cr", {range(13,13)}); put("lf", {range(10,10)});
        put("crlf", {ref(named("cr")), ref(named("lf"))});
        put("ctl", {range(0,31)}); put("ctl", {range(127,127)});
        put("digit", {range('0','9')}); put("dquote", {range(34,34)});
        put("hexdig", {ref(named("digit"))});
        put("hexdig", {range('A','F')}); put("hexdig", {range('a','f')});
        put("htab", {range(9,9)}); put("octet", {range(0,255)});
        put("sp", {range(32,32)}); put("vchar", {range(33,126)});
        put("wsp", {ref(named("sp"))}); put("wsp", {ref(named("htab"))});
        int lwsp = named("lwsp");
        add(lwsp, {});
        add(lwsp, {ref(lwsp), ref(named("wsp"))});
        add(lwsp, {ref(lwsp), ref(named("crlf")), ref(named("wsp"))});
    }
};

// Strip comments outside quoted strings, and join folded continuation lines.
std::vector<std::pair<std::size_t, std::string>> lines(std::string_view grammar) {
    std::vector<std::pair<std::size_t, std::string>> result;
    std::size_t line = 1;
    while (!grammar.empty()) {
        auto end = grammar.find('\n');
        auto part = grammar.substr(0, end);
        if (!part.empty() && part.back() == '\r') part.remove_suffix(1);
        bool quoted = false;
        for (std::size_t i = 0; i < part.size(); ++i) {
            if (part[i] == '"') quoted = !quoted;
            if (part[i] == ';' && !quoted) { part = part.substr(0, i); break; }
            if (part[i] == '\r' || part[i] == '\0') error("invalid grammar character at line " + std::to_string(line));
        }
        if (quoted) error("unterminated quoted string at line " + std::to_string(line));
        // Permit indentation of Xtl braced ABNF blocks: a line beginning with
        // a rule name and '=' starts a definition; other indented lines fold.
        while (!part.empty() && ws(part.back())) part.remove_suffix(1);
        if (!part.empty()) {
            bool indented = ws(part.front());
            while (!part.empty() && ws(part.front())) part.remove_prefix(1);
            std::size_t n = 0;
            while (n < part.size() && (alpha(part[n]) || digit(part[n]) || part[n]=='-')) ++n;
            while (n < part.size() && ws(part[n])) ++n;
            bool definition = !part.empty() && alpha(part.front()) && n < part.size() && part[n] == '=';
            if (!definition && indented && !result.empty()) {
                result.back().second += " ";
                result.back().second += part;
            } else if (!part.empty()) result.emplace_back(line, part);
        }
        if (end == std::string_view::npos) break;
        grammar.remove_prefix(end+1); ++line;
    }
    return result;
}

class Reader {
    Rules& g;
    std::string_view s;
    std::size_t p = 0, depth = 0;
    std::size_t line;
    [[noreturn]] void fail(const std::string& msg) const {
        error("line " + std::to_string(line) + ", column " + std::to_string(p+1) + ": " + msg);
    }
    char peek() const { return p < s.size() ? s[p] : '\0'; }
    bool take(char c) { if (p < s.size() && s[p] == c) { ++p; return true; } return false; }
    bool space() { auto before=p; while (ws(peek())) ++p; return p!=before; }
    std::string name() {
        if (!alpha(peek())) fail("expected rule name");
        auto begin = p++;
        while (alpha(peek()) || digit(peek()) || peek() == '-') ++p;
        return fold(s.substr(begin,p-begin));
    }
    unsigned number(unsigned base, unsigned limit) {
        unsigned n=0, count=0;
        for (;;) {
            char c=lower(peek());
            unsigned d = digit(c) ? unsigned(c-'0') : c>='a'&&c<='f' ? unsigned(c-'a'+10) : 99;
            if (d>=base) break;
            if (n > (limit-d)/base) fail("numeric value exceeds limit");
            n=n*base+d; ++p; ++count;
        }
        if (!count) fail("expected numeric value");
        return n;
    }
    Sequence literal(bool sensitive) {
        if (!take('"')) fail("expected quoted string");
        Sequence seq;
        while (!take('"')) {
            unsigned char c = static_cast<unsigned char>(peek());
            if (c < 32 || c > 126) fail("invalid quoted character");
            ++p;
            auto sym=Rules::range(c,c);
            if (!sensitive && alpha(char(c))) {
                auto l=static_cast<unsigned char>(lower(char(c)));
                sym.bytes[l]=true; sym.bytes[l-32]=true;
            }
            seq.push_back(sym);
        }
        return seq;
    }
    Sequence element() {
        if (alpha(peek())) return {Rules::ref(g.named(name()))};
        if (peek()=='"') return literal(false);
        if (take('%')) {
            char kind=lower(peek()); if (kind) ++p;
            if (kind=='s' || kind=='i') return literal(kind=='s');
            unsigned base=kind=='x'?16:kind=='d'?10:kind=='b'?2:0;
            if (!base) fail("unknown percent value");
            unsigned lo=number(base,255);
            if (take('-')) {
                unsigned hi=number(base,255);
                if (lo>hi) fail("reversed numeric range");
                return {Rules::range(lo,hi)};
            }
            Sequence seq{Rules::range(lo,lo)};
            while (take('.')) { auto v=number(base,255); seq.push_back(Rules::range(v,v)); }
            return seq;
        }
        bool optional=take('[');
        if (optional || take('(')) {
            if (++depth > 128) fail("group nesting limit exceeded");
            space(); auto alts=alternation(); space();
            if (!take(optional?']':')')) fail("unclosed group");
            --depth;
            if (optional) alts.emplace_back();
            return {Rules::ref(g.alternatives(std::move(alts)))};
        }
        if (peek()=='<') fail("prose values require an external recognizer and are not executable");
        fail("expected element");
    }
    Sequence repetition() {
        std::size_t min=0, max=0;
        bool explicit_count=digit(peek());
        if (explicit_count) min=number(10,max_repeat);
        if (take('*')) max=digit(peek())?number(10,max_repeat):none;
        else if (explicit_count) max=min;
        else return element();
        if (max!=none && min>max) fail("repetition minimum exceeds maximum");
        auto seq=element();
        int item=g.fresh();
        g.add(item,std::move(seq));
        // Each bounded optional suffix is a shared nonterminal. Unbounded
        // repetition is left recursive, avoiding quadratic right recursion.
        int tail=g.fresh();
        g.add(tail,{});
        if (max==none) g.add(tail,{Rules::ref(tail),Rules::ref(item)});
        else for (std::size_t i=min;i<max;++i) {
            int next=g.fresh();
            g.add(next,{}); g.add(next,{Rules::ref(item),Rules::ref(tail)});
            tail=next;
        }
        Sequence result(min,Rules::ref(item));
        if (max != min) result.push_back(Rules::ref(tail));
        return result;
    }
    Sequence concatenation() {
        auto seq=repetition();
        while (space()) {
            if (!peek() || peek()=='/' || peek()==')' || peek()==']') break;
            auto next=repetition();
            seq.insert(seq.end(),next.begin(),next.end());
            if (seq.size()>max_repeat) fail("concatenation too long");
        }
        return seq;
    }
    std::vector<Sequence> alternation() {
        std::vector<Sequence> alts;
        alts.push_back(concatenation());
        while (take('/')) { space(); alts.push_back(concatenation()); }
        return alts;
    }
public:
    Reader(Rules& rules, std::string_view input, std::size_t lineno):g(rules),s(input),line(lineno) {}
    void read() {
        auto rule=name(); space();
        if (!take('=')) fail("expected '=' or '=/'");
        bool incremental=take('/'); space();
        int lhs=g.named(rule);
        if (incremental != g.defined[lhs]) fail(incremental ? "incremental rule has no base definition" : "duplicate rule " + rule);
        auto alts=alternation(); space();
        if (p!=s.size()) fail("unexpected character (concatenation requires whitespace)");
        for (auto& seq:alts) g.add(lhs,std::move(seq));
    }
};

struct Key {
    std::size_t production, dot, origin;
    bool operator==(const Key&) const = default;
};
struct KeyHash {
    std::size_t operator()(const Key& k) const {
        return (k.production * 1000003u + k.dot) * 1000003u + k.origin;
    }
};
struct Item {
    Key key;
    std::size_t end, previous, child;
};
struct Column {
    std::vector<std::size_t> agenda;
    std::unordered_map<Key,std::size_t,KeyHash> seen;
    std::unordered_map<int,std::vector<std::size_t>> waiting;
    std::unordered_map<int,std::size_t> nullable;
};
}

struct Abnf::Grammar : Rules {};

Abnf::Abnf(std::string_view grammar, std::string_view start) {
    if (grammar.size()>max_grammar) error("grammar exceeds 64 KiB");
    auto g=std::make_shared<Grammar>();
    g->core();
    for (const auto& [line, text]:lines(grammar)) Reader(*g,text,line).read();
    for (std::size_t i=0;i<g->defined.size();++i)
        if (!g->defined[i]) error("undefined rule " + g->labels[i]);
    auto entry=g->names.find(fold(start));
    if (entry==g->names.end()) error("unknown start rule " + std::string(start));
    g->start=entry->second; g->root=g->fresh();
    g->add(g->root,{Rules::ref(g->start)});
    grammar_=std::move(g);
}

Match Abnf::parse(std::string_view bytes, bool prefix) const {
    const auto& g=*grammar_;
    std::vector<Column> columns;
    columns.reserve(std::min(bytes.size(),max_chart)+1);
    std::vector<Item> items;
    std::size_t steps=0, accepted=none;
    auto step=[&] { if (++steps>max_steps) error("parse work limit exceeded"); };
    auto insert=[&](std::size_t pos,Key key,std::size_t previous=none,std::size_t child=none) {
        step();
        if (pos>max_chart) error("envelope exceeds 64 KiB");
        if (pos>=columns.size()) columns.resize(pos+1);
        auto& col=columns[pos];
        if (col.seen.contains(key)) return;
        if (items.size()>=max_items) error("chart item limit exceeded");
        auto id=items.size(); items.push_back({key,pos,previous,child});
        col.seen.emplace(key,id); col.agenda.push_back(id);
        const auto& prod=g.all[key.production];
        if (key.dot<prod.rhs.size() && prod.rhs[key.dot].rule>=0)
            col.waiting[prod.rhs[key.dot].rule].push_back(id);
        else if (key.dot==prod.rhs.size() && key.origin==pos)
            col.nullable.emplace(prod.lhs,id);
    };
    insert(0,{g.productions[g.root][0],0,0});
    for (std::size_t pos=0;pos<columns.size();++pos) {
        for (std::size_t cursor=0;cursor<columns[pos].agenda.size();++cursor) {
            auto id=columns[pos].agenda[cursor];
            auto item=items[id]; auto k=item.key;
            const auto& prod=g.all[k.production];
            if (k.dot==prod.rhs.size()) {
                if (prod.lhs==g.root) accepted=id;
                auto it=columns[k.origin].waiting.find(prod.lhs);
                if (it!=columns[k.origin].waiting.end()) {
                    auto count=it->second.size();
                    for (std::size_t i=0;i<count;++i) {
                        auto parent=columns[k.origin].waiting.at(prod.lhs)[i];
                        auto pk=items[parent].key; ++pk.dot;
                        insert(pos,pk,parent,id);
                    }
                }
            } else {
                const auto& sym=prod.rhs[k.dot];
                if (sym.rule>=0) {
                    for (auto rule:g.productions[sym.rule]) insert(pos,{rule,0,pos});
                    auto it=columns[pos].nullable.find(sym.rule);
                    if (it!=columns[pos].nullable.end()) {
                        auto child=it->second; ++k.dot; insert(pos,k,id,child);
                    }
                } else if (pos<bytes.size() && sym.bytes[static_cast<unsigned char>(bytes[pos])]) {
                    ++k.dot; insert(pos+1,k,id);
                }
            }
        }
    }
    if (accepted==none || (!prefix && items[accepted].end!=bytes.size())) return {};
    Match result{true,items[accepted].end,{}};
    // Follow the first derivation for each chart state; all links point to
    // previously inserted items, even for nullable cycles.
    std::vector<std::size_t> stack{accepted};
    while (!stack.empty()) {
        step();
        auto id=stack.back(); stack.pop_back();
        const auto& item=items[id];
        const auto& prod=g.all[item.key.production];
        if (!g.labels[prod.lhs].empty())
            result.captures.push_back({g.labels[prod.lhs],item.key.origin,item.end-item.key.origin});
        if (result.captures.size()>max_items) error("capture limit exceeded");
        std::vector<std::size_t> children;
        for (auto i=id; i!=none; i=items[i].previous) {
            step();
            if (items[i].child!=none) children.push_back(items[i].child);
        }
        stack.insert(stack.end(),children.begin(),children.end());
    }
    return result;
}
}
