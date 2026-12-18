#include "internal.hpp"
namespace pask {
string Node::attr(string k, string d) const {
    auto i = attrs.find(k);
    return i == attrs.end() ? d : i->second;
}
void Lexer::advance() {
    t.clear();
    while (pos < s.size()) {
        char c = s[pos++];
        if (isspace((unsigned char)c)) {
            line += c == '\n';
            continue;
        }
        if (c == '#' || (c == '/' && s[pos] == '/')) {
            while (pos < s.size() && s[pos] != '\n')
                ++pos;
            continue;
        }
        if (c == '/' && s[pos] == '*') {
            ++pos;
            while (pos < s.size() && !(s[pos] == '*' && s[pos + 1] == '/'))
                line += s[pos++] == '\n';
            if (pos >= s.size())
                error("unfinished comment");
            pos += 2;
            continue;
        }
        size_t start = pos - 1;
        if (c == '"') {
            while (pos < s.size() && s[pos] != '"') {
                if (s[pos] == '\\' && pos + 1 < s.size())
                    pos++;
                line += s[pos++] == '\n';
            }
            if (pos >= s.size())
                error("unfinished string");
            pos++;
        } else if (c == '-' && s[pos] == '>')
            pos++;
        else if (isdigit((unsigned char)c) ||
                 ((c == '-' || c == '+') && isdigit((unsigned char)s[pos]))) {
            while (isdigit((unsigned char)s[pos]))
                pos++;
            if (s[pos] == '.') {
                pos++;
                while (isdigit((unsigned char)s[pos]))
                    pos++;
            }
            if (s[pos] == 'e' || s[pos] == 'E') {
                pos++;
                if (s[pos] == '+' || s[pos] == '-')
                    pos++;
                while (isdigit((unsigned char)s[pos]))
                    pos++;
            } else if (s[pos] == '/') {
                pos++;
                while (isdigit((unsigned char)s[pos]))
                    pos++;
            }
        } else if (isalpha((unsigned char)c) || c == '_' || c == '$') {
            while (isalnum((unsigned char)s[pos]) || s[pos] == '_' || s[pos] == '$')
                pos++;
        }
        t = s.substr(start, pos - start);
        return;
    }
}
string Lexer::id() {
    if (t.empty() || (!isalpha((unsigned char)t[0]) && t[0] != '_' && t[0] != '$'))
        error("expected identifier");
    return get();
}
string Lexer::group(string l, string r) {
    need(l);
    string a;
    int d = 1;
    while (d) {
        if (t == l)
            d++;
        if (t == r)
            d--;
        if (d)
            a += get();
        else
            get();
    }
    return a;
}
string Lexer::type() {
    string a = id();
    if (t == "<")
        a += "<" + group("<", ">") + ">";
    if (t == "(") {
        a += "(" + group("(", ")") + ")";
        need("->");
        a += "->" + type();
    }
    return a;
}
Value Lexer::literal() {
    if (eat("[")) {
        Args a;
        if (!eat("]")) {
            do {
                a.push_back(literal());
            } while (eat(","));
            need("]");
        }
        return a;
    }
    if (eat("{")) {
        Results a;
        if (!eat("}")) {
            do {
                string k = id();
                need(":");
                a[k] = literal();
            } while (eat(","));
            need("}");
        }
        return a;
    }
    if (eat("@"))
        return "@" + id();
    if (eat("true"))
        return true;
    if (eat("false"))
        return false;
    string v = get();
    if (v[0] == '"') {
        string r;
        for (size_t i = 1; i + 1 < v.size(); i++) {
            if (v[i] == '\\') {
                char c = v[++i];
                r += c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c;
            } else
                r += v[i];
        }
        return r;
    }
    if (v.find('/') != string::npos) {
        mpq_class q(v, 10);
        require(q.get_den() != 0, "zero denominator");
        q.canonicalize();
        return q;
    }
    if (v.find_first_of(".eE") != string::npos) {
        size_t i;
        double f = stod(v, &i);
        require(i == v.size(), "bad float");
        return f;
    }
    return mpz_class(v, 10);
}
Value Value::parse(string s) {
    Lexer l(s);
    Value v = l.literal();
    if (!l.t.empty())
        l.error("trailing input");
    return v;
}
struct Parser : Lexer {
    using Lexer::Lexer;
    Program p;
    Graph *g = nullptr;
    int serial = 0;
    void attrs(Attr &a) {
        while (eat("[")) {
            while (!eat("]")) {
                string k = id();
                need("=");
                bool literal = oneof(k, "value initial identity");
                string v;
                if (t == "[")
                    v = "[" + group("[", "]") + "]";
                else if (t == "{" && literal)
                    v = "{" + group("{", "}") + "}";
                else if (t == "@") {
                    get();
                    v = "@" + id();
                } else if (k == "type" && t[0] != '"')
                    v = type();
                else
                    v = get();
                if (v[0] == '"' && !literal)
                    v = Value::parse(v).str();
                a[k] = v;
                if (!eat(",") && t != "]")
                    error("expected comma");
            }
        }
    }
    Ports endpoints(string prefix) {
        if (eat("{")) {
            Ports p;
            do {
                auto v = endpoints(prefix);
                p.insert(p.end(), v.begin(), v.end());
            } while (eat(","));
            need("}");
            return p;
        }
        if (t == "true" || t == "false" || t == "@" || t == "[" ||
            (!t.empty() && (isdigit((unsigned char)t[0]) || t[0] == '-' || t[0] == '"'))) {
            string v;
            if (t == "@") {
                get();
                v = "@" + id();
            } else if (t == "[")
                v = "[" + group("[", "]") + "]";
            else
                v = get();
            string n = "$c" + to_string(serial++);
            require(!g->nodes.count(n), "reserved literal name");
            g->nodes[n] = {n, "const", "", {{"value", v}}, line};
            return {n};
        }
        string n = id();
        while (eat("."))
            n += "." + id();
        return {prefix + n};
    }
    void body(string prefix, Attr nd = {}, Attr ed = {}) {
        need("{");
        while (!eat("}")) {
            int ln = line;
            if (eat(";"))
                continue;
            if (eat("subgraph")) {
                string name = id();
                body(prefix + name + ".", nd, ed);
                eat(";");
                continue;
            }
            if (t == "input" || t == "output") {
                bool in = get() == "input";
                string k = id();
                need(":");
                if (g->types.count(k) || g->nodes.count(k))
                    error("duplicate " + k);
                g->types[k] = type();
                (in ? g->inputs : g->outputs).push_back(k);
                need(";");
                continue;
            }
            if ((t == "graph" || t == "node" || t == "edge") &&
                s.find_first_not_of(" \t\n\r", pos) != string::npos &&
                s[s.find_first_not_of(" \t\n\r", pos)] == '[') {
                auto k = get();
                attrs(k == "node" ? nd : k == "edge" ? ed : g->attrs);
                need(";");
                continue;
            }
            auto a = endpoints(prefix);
            if (t == "->") {
                while (eat("->")) {
                    auto b = endpoints(prefix);
                    Attr e = ed;
                    attrs(e);
                    if (a.size() > 1 && b.size() > 1 && a.size() != b.size())
                        error("unequal port groups");
                    for (size_t i = 0; i < max(a.size(), b.size()); i++)
                        g->edges.push_back({a[i % a.size()], b[i % b.size()], e});
                    a = b;
                }
            } else {
                if (a.size() != 1)
                    error("expected a node");
                string n = a.front();
                if (g->nodes.count(n) || g->types.count(n))
                    error("duplicate " + n);
                Attr h = nd;
                if (eat(":")) {
                    h["op"] = id();
                    if (t == "<")
                        h["type"] = group("<", ">");
                }
                attrs(h);
                string op = h["op"], ty = h.count("type") ? h["type"] : "";
                h.erase("op");
                h.erase("type");
                if (op.empty())
                    error("missing operation");
                g->nodes[n] = {n, op, ty, h, ln};
            }
            need(";");
        }
    }
    Program parse() {
        while (!t.empty()) {
            if (eat("rewrite")) {
                Rewrite r;
                r.name = id();
                need("{");
                need("match");
                Graph tmp;
                g = &tmp;
                body("");
                r.pattern = tmp.nodes;
                for (auto &e : tmp.edges) {
                    if (!tmp.nodes.count(e.src) || !tmp.nodes.count(e.dst))
                        error("use ordered pattern operands");
                    r.operands[e.dst].push_back(e.src);
                }
                if (eat("where")) {
                    need("{");
                    while (!eat("}")) {
                        string pred = id();
                        need("(");
                        string key = id();
                        need(")");
                        need(";");
                        if (!oneof(pred, "integral floating numeric"))
                            error("unknown predicate");
                        r.predicates[key] = pred;
                    }
                }
                need("replace");
                need("{");
                r.root = id();
                need("=");
                need(">");
                r.replacement = id();
                need(";");
                need("}");
                need("}");
                if (!r.pattern.count(r.root) || !r.pattern.count(r.replacement))
                    error("unbound rule name");
                p.rules.push_back(move(r));
                g = nullptr;
                continue;
            }
            if (t == "record" || t == "variant") {
                bool variant = get() == "variant";
                string name = id();
                need("{");
                if (p.records.count(name))
                    error("duplicate type");
                if (variant)
                    p.variants.insert(name);
                auto &ps = p.records[name];
                p.fields[name] = {};
                while (!eat("}")) {
                    string k = id();
                    if (p.fields[name].count(k))
                        error("duplicate field");
                    ps.push_back(k);
                    if (eat(":"))
                        p.fields[name][k] = type();
                    else
                        p.fields[name][k] = t == "(" ? group("(", ")") : "unit";
                    need(";");
                }
                eat(";");
                continue;
            }
            need("graph");
            string n = id();
            if (p.graphs.count(n))
                error("duplicate graph " + n);
            if (eat("<")) {
                do {
                    string key = id();
                    p.graphs[n].attrs["param_" + key] = eat(":") ? id() : "any";
                } while (eat(","));
                need(">");
            }
            g = &p.graphs[n];
            g->name = n;
            if (p.entry != "Main" || n == "Main")
                p.entry = n;
            body("");
            eat(";");
        }
        return move(p);
    }
};
Program Program::parse(const string &s) {
    return Parser(s).parse();
}
} // namespace pask
