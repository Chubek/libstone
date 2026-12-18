#include "internal.hpp"
namespace pask {
namespace {
struct Writer {
    string data = "PBC1";
    void number(size_t x) {
        require(x <= 0xffffffffu, "oversized field");
        for (int i = 0; i < 4; i++)
            data += char((x >> (8 * i)) & 255);
    }
    void str(const string &s) {
        number(s.size());
        data += s;
    }
    void ports(const Ports &p) {
        number(p.size());
        for (auto &x : p)
            str(x);
    }
    void attrs(const Attr &a) {
        number(a.size());
        for (auto &[k, v] : a) {
            str(k);
            str(v);
        }
    }
};
struct Reader {
    const string &data;
    size_t pos = 4;
    [[noreturn]] void reject(const string &message) const {
        fail("PBC byte " + to_string(pos) + ": " + message);
    }
    void check(bool valid, const string &message) const {
        if (!valid)
            reject(message);
    }
    size_t number() {
        check(data.size() - pos >= 4, "truncated 32-bit field");
        size_t n = 0;
        for (int i = 0; i < 4; i++)
            n |= size_t((unsigned char)data[pos++]) << (8 * i);
        return n;
    }
    size_t count() {
        size_t n = number();
        check(n <= (data.size() - pos) / 4, "table count exceeds remaining data");
        return n;
    }
    string str() {
        auto n = number();
        check(n <= data.size() - pos, "string length exceeds remaining data");
        auto r = data.substr(pos, n);
        pos += n;
        return r;
    }
    Ports ports() {
        Ports p;
        for (auto n = count(); n; n--)
            p.push_back(str());
        return p;
    }
    Attr attrs() {
        Attr a;
        for (auto n = count(); n; n--) {
            auto k = str();
            if (a.count(k))
                reject("duplicate attribute " + k);
            a[k] = str();
        }
        return a;
    }
};
string producer(string w) {
    return w.substr(0, w.find('\x1f'));
}
map<string, string> dumpNames(const Graph &g) {
    set<string> used{"graph", "node", "edge"};
    map<string, string> names;
    for (auto &[k, type] : g.types) {
        names[k] = k;
        used.insert(k);
    }
    // Keep existing flat names before assigning names to scoped nodes.
    for (auto &[k, n] : g.nodes)
        if (k.find('.') == string::npos && used.insert(k).second)
            names[k] = k;
    for (auto &[k, n] : g.nodes) {
        if (names.count(k))
            continue;
        string name = k;
        replace(name.begin(), name.end(), '.', '$');
        while (!used.insert(name).second)
            name += '$';
        names[k] = move(name);
    }
    return names;
}
string attrs(const Attr &a) {
    Ports p;
    for (auto &[k, v] : a)
        p.push_back(k + "=" + (oneof(k, "value initial identity shape") ? v : quote(v)));
    return "[" + join(p, ", ") + "]";
}
} // namespace
string Program::encode() const {
    Writer w;
    w.str(entry);
    w.number(rules.size());
    for (auto &r : rules) {
        w.str(r.name);
        w.str(r.root);
        w.str(r.replacement);
        w.attrs(r.predicates);
        w.number(r.pattern.size());
        for (auto &[k, n] : r.pattern) {
            w.str(k);
            w.str(n.op);
            w.str(n.type);
            w.attrs(n.attrs);
            w.ports(r.operands.count(k) ? r.operands.at(k) : Ports{});
        }
    }
    w.ports(Ports(variants.begin(), variants.end()));
    w.number(records.size());
    for (auto &[k, v] : records) {
        w.str(k);
        w.ports(v);
        w.attrs(fields.at(k));
    }
    w.number(graphs.size());
    for (auto &[k, g] : graphs) {
        w.str(k);
        w.ports(g.inputs);
        w.ports(g.outputs);
        w.attrs(g.types);
        w.attrs(g.attrs);
        w.number(g.nodes.size());
        for (auto &[s, n] : g.nodes) {
            w.str(s);
            w.str(n.op);
            w.str(n.type);
            w.attrs(n.attrs);
            w.number(n.line);
        }
        w.number(g.edges.size());
        for (auto &e : g.edges) {
            w.str(e.src);
            w.str(e.dst);
            w.attrs(e.attrs);
        }
    }
    return w.data;
}
Program Program::load(const string &s) {
    if (!s.starts_with("PBC1")) {
        if (s == "PBC")
            fail("PBC byte 3: missing version");
        if (s.starts_with("PBC") && s[3] >= '0' && s[3] <= '9')
            fail("PBC byte 3: unsupported version " + quote(s.substr(3, 1)));
        return parse(s);
    }
    Reader r{s};
    Program p;
    p.entry = r.str();
    for (auto i = r.count(); i; i--) {
        Rewrite rule;
        rule.name = r.str();
        rule.root = r.str();
        rule.replacement = r.str();
        rule.predicates = r.attrs();
        for (auto j = r.count(); j; j--) {
            string k = r.str();
            if (rule.pattern.count(k))
                r.reject("duplicate pattern node " + k + " in rule " + rule.name);
            rule.pattern[k] = {k, r.str(), r.str(), r.attrs(), 0};
            auto args = r.ports();
            if (!args.empty())
                rule.operands[k] = args;
        }
        p.rules.push_back(move(rule));
    }
    for (auto &v : r.ports())
        if (!p.variants.insert(v).second)
            r.reject("duplicate variant " + v);
    for (auto i = r.count(); i; i--) {
        auto k = r.str();
        if (p.records.count(k))
            r.reject("duplicate type " + k);
        p.records[k] = r.ports();
        p.fields[k] = r.attrs();
        r.check(p.records[k].size() == p.fields[k].size(), "bad field count for " + k);
    }
    for (auto i = r.count(); i; i--) {
        auto k = r.str();
        if (p.graphs.count(k))
            r.reject("duplicate graph " + k);
        auto &g = p.graphs[k];
        g.name = k;
        g.inputs = r.ports();
        g.outputs = r.ports();
        g.types = r.attrs();
        g.attrs = r.attrs();
        for (auto j = r.count(); j; j--) {
            auto key = r.str();
            if (g.nodes.count(key))
                r.reject("duplicate node " + key + " in graph " + k);
            Node node{key, r.str(), r.str(), r.attrs(), 0};
            auto line = r.number();
            r.check(line <= size_t(numeric_limits<int>::max()), "invalid node line number");
            node.line = int(line);
            g.nodes[key] = move(node);
        }
        for (auto j = r.count(); j; j--)
            g.edges.push_back({r.str(), r.str(), r.attrs()});
    }
    r.check(r.pos == s.size(), "trailing data");
    return p;
}
string Program::dump() const {
    ostringstream o;
    for (auto &r : rules) {
        o << "rewrite " << r.name << " { match {\n";
        for (auto &[k, n] : r.pattern)
            o << "  " << k << " : " << n.op << (n.type.empty() ? "" : "<" + n.type + ">") << " "
              << attrs(n.attrs) << ";\n";
        for (auto &[k, args] : r.operands)
            o << "  { " << join(args) << " } -> " << k << ";\n";
        o << "} where { ";
        for (auto &[k, pred] : r.predicates)
            o << pred << "(" << k << "); ";
        o << "} replace { " << r.root << " => " << r.replacement << "; } }\n";
    }
    for (auto &[k, ps] : records) {
        o << (variants.count(k) ? "variant " : "record ") << k << " {\n";
        for (auto &s : ps)
            o << "  " << s << " : " << fields.at(k).at(s) << ";\n";
        o << "}\n";
    }
    auto emit = [&](const Graph &g) {
        auto names = dumpNames(g);
        o << "graph " << g.name << " {\n";
        if (!g.attrs.empty())
            o << "  graph " << attrs(g.attrs) << ";\n";
        for (auto &k : g.inputs)
            o << "  input " << k << " : " << g.types.at(k) << ";\n";
        for (auto &k : g.outputs)
            o << "  output " << k << " : " << g.types.at(k) << ";\n";
        for (auto &[k, n] : g.nodes) {
            auto a = n.attrs;
            a["op"] = n.op;
            if (!n.type.empty())
                a["type"] = n.type;
            o << "  " << names.at(k) << " " << attrs(a) << ";\n";
        }
        for (auto &[k, wires] : g.sources) {
            Ports ps = g.nodes.count(k) ? inputs(g.nodes.at(k)) : Ports{};
            for (size_t j = 0; j < wires.size(); j++) {
                auto &w = wires[j];
                string s = producer(w), path = w.substr(s.size() + 1);
                o << "  " << names.at(s) << (path.empty() ? "" : "." + path) << " -> "
                  << names.at(k) << (ps.empty() ? "" : "." + ps[j]) << ";\n";
            }
        }
        o << "}\n";
    };
    for (auto &[k, g] : graphs)
        if (k != entry)
            emit(g);
    emit(graphs.at(entry));
    return o.str();
}
string Program::dot(string name) const {
    auto &g = graphs.at(name.empty() ? entry : name);
    ostringstream o;
    o << "digraph " << quote(g.name) << " {\n  rankdir=LR;\n";
    for (auto &[k, n] : g.nodes)
        o << "  " << quote(k)
          << " [shape=box,label=" << quote(k + " : " + (n.op == "const" ? n.attr("value") : n.op))
          << "];\n";
    for (auto &[k, w] : g.sources) {
        auto ps = g.nodes.count(k) ? inputs(g.nodes.at(k)) : Ports{"value"};
        for (size_t i = 0; i < w.size(); i++) {
            auto s = producer(w[i]);
            o << "  " << quote(s) << " -> " << quote(k)
              << " [label=" << quote(w[i].substr(s.size() + 1) + " → " + ps[i]) << "];\n";
        }
    }
    return o.str() + "}\n";
}
void Program::optimize() {
    verify();
    for (auto &[name, g] : graphs) {
        // Only eliminate a matched root in favour of a captured subexpression.
        // Substitution preserves port paths and never splices a new cycle into the DAG.
        map<string, string> aliases, seen;
        for (auto &level : g.levels)
            for (auto &k : level) {
                auto &node = g.nodes.at(k);
                for (auto &w : g.sources.at(k))
                    if (aliases.count(w))
                        w = aliases.at(w);
                string root = k + "\x1fvalue";
                if (!oneof(node.op,
                           "add sub mul div rem mod abs neg min max eq ne lt le gt ge identity") ||
                    extensions.count(node.op))
                    continue;
                for (auto &r : rules) {
                    Attr bindings;
                    function<bool(string, string)> match = [&](string key, string w) {
                        if (bindings.count(key))
                            return bindings.at(key) == w;
                        bindings[key] = w;
                        auto &pat = r.pattern.at(key);
                        if (pat.op == "any")
                            return true;
                        auto s = producer(w);
                        if (!g.nodes.count(s) || w.substr(s.size() + 1) != "value")
                            return false;
                        auto &actual = g.nodes.at(s);
                        if (actual.op != pat.op || (!pat.type.empty() && pat.type != actual.type))
                            return false;
                        for (auto &[attr, v] : pat.attrs)
                            if (actual.attr(attr) != v)
                                return false;
                        auto &args = g.sources.at(s);
                        if (!r.operands.count(key))
                            return args.empty();
                        auto &expected = r.operands.at(key);
                        if (expected.size() != args.size())
                            return false;
                        for (size_t j = 0; j < args.size(); j++)
                            if (!match(expected[j], args[j]))
                                return false;
                        return true;
                    };
                    if (!match(r.root, root) || !bindings.count(r.replacement))
                        continue;
                    bool ok = true;
                    for (auto &[id, pred] : r.predicates) {
                        auto w = bindings.at(id), s = producer(w), path = w.substr(s.size() + 1);
                        auto ty = g.inferred.at(s + (path.empty() ? "" : "." + path));
                        ok &= pred == "floating"  ? floating(ty)
                              : pred == "numeric" ? numeric(ty)
                                                  : fixedInt(ty) || oneof(ty, "integer nat");
                    }
                    if (ok) {
                        aliases[root] = bindings.at(r.replacement);
                        break;
                    }
                }
                if (!aliases.count(root) && node.attrs.empty()) {
                    auto sig = node.op + "|" + node.type + "|" + join(g.sources.at(k), "|");
                    if (seen.count(sig))
                        aliases[root] = seen.at(sig);
                    else
                        seen[sig] = root;
                }
            }
        for (auto &[key, wires] : g.sources)
            for (auto &w : wires)
                if (aliases.count(w))
                    w = aliases.at(w);
        map<string, Value> values;
        for (auto &level : g.levels)
            for (auto &k : level) {
                auto &n = g.nodes.at(k);
                if (n.op == "const") {
                    values[k] = convert(Value::parse(n.attr("value")), n.type);
                    continue;
                }
                if (!oneof(n.op, "add sub mul div rem mod abs neg min max eq ne lt le gt ge") ||
                    extensions.count(n.op))
                    continue;
                Args a;
                for (auto &w : g.sources.at(k)) {
                    auto s = producer(w);
                    if (!values.count(s) || w.substr(s.size() + 1) != "value")
                        break;
                    a.push_back(values.at(s));
                }
                if (a.size() != g.sources.at(k).size())
                    continue;
                try {
                    auto tmp = n;
                    auto t = g.inferred.at(k + ".value");
                    if (tmp.type.empty() && fixedInt(t))
                        tmp.type = t;
                    auto v = primitive(tmp, a).at("value");
                    if (v.array() || v.data.index() == 3 || v.data.index() == 2)
                        continue;
                    values[k] = v;
                    n.op = "const";
                    n.attrs = {{"value", v.show()}};
                    g.sources[k].clear();
                } catch (
                    const exception &) { /* Preserve runtime errors and unreachable expressions. */
                }
            }
        set<string> live;
        Ports q = g.outputs;
        while (!q.empty()) {
            auto k = q.back();
            q.pop_back();
            if (live.insert(k).second && g.sources.count(k))
                for (auto &w : g.sources[k])
                    q.push_back(producer(w));
        }
        erase_if(g.nodes, [&](auto &x) { return !live.count(x.first); });
        g.edges.clear();
        for (auto &[k, w] : g.sources)
            if (live.count(k)) {
                auto ps = g.nodes.count(k) ? inputs(g.nodes.at(k)) : Ports{};
                for (size_t j = 0; j < w.size(); j++) {
                    auto s = producer(w[j]), path = w[j].substr(s.size() + 1);
                    g.edges.push_back({s + (path.empty() ? "" : "." + path),
                                       k + (ps.empty() ? "" : "." + ps[j]),
                                       {}});
                }
            }
    }
    verify();
}
} // namespace pask
