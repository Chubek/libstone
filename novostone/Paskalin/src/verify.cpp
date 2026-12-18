#include "internal.hpp"
namespace pask {
Ports signature(string op) {
    if (op == "gemm")
        return {"A", "B", "C"};
    if (op == "scatter")
        return {"value", "indices", "items"};
    if (oneof(op, "conv gemv einsum contract add sub mul div mod rem min max pow and or xor shl "
                  "lshr ashr rotl rotr eq ne lt le gt ge cmp dot outer matmul broadcast_add concat "
                  "zipwith gather"))
        return {"lhs", "rhs"};
    if (oneof(op, "pool neg abs sqrt exp log sin cos tanh sigmoid relu softmax not clz ctz popcnt "
                  "bswap bitrev isnan isinf identity cast bitcast unpack extract tag match discard "
                  "assert transpose reshape flatten length sum norm map filter reduce fold scan "
                  "grad freeze thaw"))
        return {"value"};
    if (op == "divmod")
        return {"numerator", "denominator"};
    if (op == "fma")
        return {"a", "b", "c"};
    if (op == "select")
        return {"cond", "then", "else"};
    if (op == "switch" || op == "guard")
        return {"cond", "value"};
    if (op == "merge")
        return {"a", "b"};
    if (op == "apply")
        return {"fn", "arg"};
    if (oneof(op, "compose parallel"))
        return {"first", "second"};
    if (op == "bind")
        return {"fn", "arg"};
    if (op == "fix")
        return {"init"};
    if (op == "copy")
        return {"state", "dst", "src", "count"};
    if (op == "fill")
        return {"state", "ptr", "value", "count"};
    if (op == "borrow")
        return {"ptr"};
    if (op == "iterate" || op == "while")
        return {"init"};
    if (op == "insert")
        return {"value", "item"};
    if (op == "slice")
        return {"value", "start", "count"};
    if (op == "alloc")
        return {"state", "count"};
    if (op == "store")
        return {"state", "ptr", "value"};
    if (op == "load" || op == "free")
        return {"state", "ptr"};
    if (op == "write")
        return {"state", "data"};
    if (op == "read")
        return {"state"};
    if (oneof(op, "const trap"))
        return {};
    fail("unknown operation '" + op + "'");
}
Ports Program::inputs(const Node &n) const {
    if (extensions.count(n.op))
        return extensions.at(n.op).inputs;
    if (n.op == "call" || n.op == "grad") {
        auto t = target(n);
        require(graphs.count(t), "undefined graph " + t);
        return graphs.at(t).inputs;
    }
    if (n.op == "pack") {
        require(records.count(n.type), "undefined record " + n.type);
        return records.at(n.type);
    }
    return signature(n.op);
}
Ports Program::outputs(const Node &n) const {
    if (extensions.count(n.op))
        return extensions.at(n.op).outputs;
    if (n.op == "call")
        return graphs.at(target(n)).outputs;
    if (n.op == "switch")
        return {"true", "false"};
    if (n.op == "divmod")
        return {"quotient", "remainder"};
    if (n.op == "unpack" || n.op == "match")
        return records.at(n.type);
    if (n.op == "alloc")
        return {"state", "ptr"};
    if (n.op == "load" || n.op == "read")
        return {"state", "value"};
    if (oneof(n.op, "write store free copy fill"))
        return {"state"};
    return {"value"};
}
// Resolve qualified names using the longest declared lexical prefix.
static string resolve(Graph &g, string x, bool dest) {
    string key = x;
    while (true) {
        if (g.nodes.count(key) || g.types.count(key))
            return key;
        auto k = key.rfind('.');
        if (k == string::npos)
            break;
        key.resize(k);
    }
    for (auto p = x.find('.'); p != string::npos; p = x.find('.', p + 1)) {
        auto shortname = x.substr(p + 1);
        if (g.types.count(head(shortname)) || g.nodes.count(head(shortname)))
            return resolve(g, shortname, dest);
    }
    fail("unknown " + string(dest ? "destination " : "source ") + x);
}
static bool has(const Ports &p, string k) {
    return find(p.begin(), p.end(), k) != p.end();
}
void Program::verify() {
    for (auto &[type, ps] : records) {
        require(!ps.empty(), "empty record " + type);
        for (auto &k : ps)
            require(fields.at(type).count(k), "missing field " + k);
    }
    for (auto &r : rules) {
        require(r.pattern.count(r.root) && r.pattern.count(r.replacement),
                "unbound rule " + r.name);
        set<string> visiting, visited;
        function<void(string)> walk = [&](string key) {
            require(r.pattern.count(key), "unbound pattern " + key);
            if (visited.count(key))
                return;
            require(visiting.insert(key).second, "cyclic pattern");
            if (r.operands.count(key))
                for (auto &arg : r.operands.at(key))
                    walk(arg);
            visiting.erase(key);
            visited.insert(key);
        };
        walk(r.root);
        require(visited.size() == r.pattern.size(), "disconnected pattern");
        for (auto &[key, pred] : r.predicates)
            require(visited.count(key), "unbound predicate " + key);
    }
    require(!graphs.empty(), "no graph");
    require(graphs.count(entry), "unknown entry");
    for (auto &[gn, g] : graphs) {
        try {
            require(!g.outputs.empty(), "missing output");
            set<string> names;
            for (auto &list : {g.inputs, g.outputs})
                for (auto &k : list)
                    require(names.insert(k).second && g.types.count(k) && !g.nodes.count(k),
                            "bad port " + k);
            for (auto &[k, t] : g.types) {
                require(numeric(t) || sequence(t) || records.count(t) || t.starts_with("graph(") ||
                            t.starts_with("state<") || t.starts_with("ptr") ||
                            oneof(t, "bool string bytes char any unit graph") ||
                            g.attrs.count("param_" + t),
                        "unknown type " + t);
            }
            g.sources.clear();
            g.levels.clear();
            g.inferred = g.types;
            map<string, Ports> ports, users;
            map<string, int> pending;
            for (auto &k : g.outputs)
                ports[k] = {"value"};
            for (auto &[k, n] : g.nodes) {
                auto op = n.op;
                ports[k] = inputs(n);
                pending[k] = 0;
                if (!n.type.empty())
                    require(numeric(n.type) || sequence(n.type) || records.count(n.type) ||
                                g.attrs.count("param_" + n.type) ||
                                oneof(n.type, "string char bytes bool any unit") ||
                                extensions.count(op),
                            "unknown node type " + n.type);
                if (op == "cast" || op == "bitcast")
                    require(!n.type.empty(), "missing cast type");
                if (oneof(op, "tag match"))
                    require(variants.count(n.type), "expected a variant: " + n.type);
                if (oneof(op, "pack unpack"))
                    require(!variants.count(n.type), "expected a record: " + n.type);
                if (op == "tag")
                    require(fields.count(n.type) && fields.at(n.type).count(n.attr("tag")),
                            "unknown variant tag");
                if (op == "const") {
                    require(n.attrs.count("value"), "constant missing value");
                    auto v = Value::parse(n.attr("value"));
                    if (n.attr("value").starts_with("@"))
                        require(graphs.count(n.attr("value").substr(1)), "unknown graph reference");
                    convert(v, n.type);
                }
                if (oneof(op, "unpack match tag"))
                    require(records.count(n.type), "unknown record or variant " + n.type);
                auto check = [&](string t, size_t arity) -> const Graph & {
                    require(graphs.count(t), "unknown graph " + t);
                    auto &h = graphs.at(t);
                    require(h.inputs.size() == arity && h.outputs.size() == 1,
                            "bad signature for " + t);
                    return h;
                };
                if (oneof(op, "map iterate fix"))
                    check(target(n), 1);
                if (op == "filter") {
                    auto &h = check(target(n), 1);
                    auto &result = h.types.at(h.outputs.front());
                    auto param = h.attrs.find("param_" + result);
                    require(result == "bool" || result == "any" ||
                                (param != h.attrs.end() && param->second == "any"),
                            "filter target must return bool at " + k);
                }
                if (oneof(op, "reduce fold scan zipwith"))
                    check(target(n), 2);
                if (oneof(op, "reduce fold scan")) {
                    bool seeded = n.attrs.count("initial") || n.attrs.count("identity");
                    if (op == "scan") {
                        auto mode = n.attr("mode", "inclusive");
                        require(oneof(mode, "inclusive exclusive"), "unknown scan mode at " + k);
                        require(mode != "exclusive" || seeded,
                                "exclusive scan needs initial at " + k);
                    }
                    if (seeded)
                        Value::parse(n.attr("initial", n.attr("identity")));
                }
                if (op == "while") {
                    check(n.attr("body"), 1);
                    auto &h = check(n.attr("test"), 1);
                    require(h.types.at(h.outputs[0]) == "bool", "while test must return bool");
                }
                if (op == "iterate")
                    Value::parse(n.attr("count")).index();
                if (op == "grad") {
                    auto &h = graphs.at(target(n));
                    require(h.outputs.size() == 1, "grad target must have one output at " + k);
                    auto wrt = n.attr("wrt");
                    require(has(ports[k], wrt), "grad requires wrt input at " + k);
                    auto floatOrDynamic = [&](const string &type) {
                        auto param = h.attrs.find("param_" + type);
                        return floating(type) || type == "any" ||
                               (param != h.attrs.end() && oneof(param->second, "any Numeric"));
                    };
                    require(floatOrDynamic(h.types.at(h.outputs.front())),
                            "grad requires scalar floating output at " + k);
                    auto input = h.types.at(wrt);
                    while (sequence(input)) {
                        input = element(input);
                        if (input.empty())
                            input = "any";
                    }
                    require(floatOrDynamic(input), "grad input must be floating at " + k);
                }
            }
            for (auto &[k, p] : ports)
                g.sources[k].resize(p.size());
            map<string, int> uses;
            for (auto &e : g.edges) {
                string s = resolve(g, e.src, false), d = resolve(g, e.dst, true);
                require(!has(g.outputs, s) && ports.count(d), "edge has wrong direction");
                auto suffix = [](string x, string k) {
                    while (!x.starts_with(k + ".") && x != k)
                        x = tail(x);
                    return x == k ? "" : x.substr(k.size() + 1);
                };
                string sp = suffix(e.src, s), dp = suffix(e.dst, d);
                if (g.nodes.count(s)) {
                    auto out = outputs(g.nodes.at(s));
                    if (sp.empty()) {
                        require(out.size() == 1, "explicit output required on " + s);
                        sp = out[0];
                    } else if (!has(out, head(sp))) {
                        require(out.size() == 1, "unknown output " + e.src);
                        sp = out[0] + "." + sp;
                    }
                }
                if (e.attrs.count("trace") && e.attrs.at("trace") == "true" && g.nodes.count(s))
                    g.nodes.at(s).attrs["trace"] = "true";
                auto &args = g.sources[d];
                auto &p = ports.at(d);
                size_t j = dp.empty() ? find(args.begin(), args.end(), "") - args.begin()
                                      : find(p.begin(), p.end(), dp) - p.begin();
                require(j < args.size(), "invalid or excess input " + e.dst);
                require(args[j].empty(), "multiple producers for " + d + "." + p[j]);
                // Unit separator distinguishes a scoped node name from its field path.
                args[j] = s + "\x1f" + sp;
                uses[args[j]]++;
                if (g.nodes.count(s) && g.nodes.count(d)) {
                    users[s].push_back(d);
                    pending[d]++;
                }
            }
            for (auto &[k, p] : g.sources)
                for (size_t i = 0; i < p.size(); i++)
                    require(!p[i].empty(), "missing " + k + "." + ports[k][i]);
            Ports ready;
            for (auto &[k, v] : pending)
                if (!v)
                    ready.push_back(k);
            size_t count = 0;
            while (!ready.empty()) {
                g.levels.push_back(ready);
                Ports next;
                for (auto &k : ready) {
                    count++;
                    for (auto &u : users[k])
                        if (!--pending[u])
                            next.push_back(u);
                }
                ready = move(next);
            }
            require(count == g.nodes.size(), "cycle within graph activation");
            for (auto &level : g.levels)
                stable_sort(level.begin(), level.end(), [&](const string &a, const string &b) {
                    return stoi(g.nodes.at(a).attr("priority", "0")) >
                           stoi(g.nodes.at(b).attr("priority", "0"));
                });
            auto typeOf = [&](string wire) {
                string k = wire.substr(0, wire.find('\x1f')), path = wire.substr(k.size() + 1);
                if (g.nodes.count(k)) {
                    k += "." + head(path);
                    path = tail(path);
                }
                string t = g.inferred[k];
                while (!path.empty()) {
                    if (fields.count(t)) {
                        require(fields.at(t).count(head(path)), "no field " + path + " in " + t);
                        t = fields.at(t).at(head(path));
                    } else {
                        require(t.empty() || t == "any" || t.size() == 1,
                                "invalid output field " + path + " of " + k);
                        return string();
                    }
                    path = tail(path);
                }
                return t;
            };
            auto compatible = [](string a, string b) {
                return a.empty() || b.empty() || a == "any" || b == "any" || a.size() == 1 ||
                       b.size() == 1 || a == b || (numeric(a) && numeric(b)) ||
                       (sequence(a) && sequence(b)) ||
                       (a.starts_with("graph") && b.starts_with("graph"));
            };
            for (auto &level : g.levels)
                for (auto &k : level) {
                    auto &n = g.nodes.at(k);
                    auto op = n.op;
                    Ports a;
                    for (auto &w : g.sources.at(k))
                        a.push_back(typeOf(w));
                    string t = n.type.empty() ? (a.empty() ? "" : a[0]) : n.type;
                    if (op == "const" && t.empty())
                        t = n.attr("value").starts_with("@") ? "graph"
                                                             : kind(Value::parse(n.attr("value")));
                    if (oneof(
                            op,
                            "add sub mul div mod rem pow min max neg abs sqrt exp log fma divmod"))
                        for (auto &z : a)
                            require(z.empty() || z.size() == 1 || numeric(z) || sequence(z) ||
                                        z == "any",
                                    "expected number at " + k);
                    if (oneof(op, "switch select guard assert")) {
                        require(compatible(a[0], "bool"), "expected bool at " + k);
                        if (a.size() > 1)
                            t = a[1];
                    }
                    if (oneof(op, "compose parallel bind"))
                        t = "graph";
                    if (op == "select")
                        require(compatible(a[1], a[2]), "incompatible alternatives");
                    if (op == "merge")
                        require(compatible(a[0], a[1]), "incompatible merge");
                    if (oneof(op, "eq ne lt le gt ge isnan isinf"))
                        t = "bool";
                    if (oneof(op, "map zipwith scan filter reshape transpose flatten concat outer "
                                  "matmul gather softmax broadcast_add"))
                        t = "vector<any>";
                    if (oneof(op, "apply extract grad dot reduce fold norm sum length cmp einsum "
                                  "contract borrow"))
                        t = "";
                    if (op == "call") {
                        auto &h = graphs.at(target(n));
                        for (size_t i = 0; i < a.size(); i++)
                            require(compatible(a[i], h.types.at(h.inputs[i])),
                                    "call type mismatch " + k);
                    }
                    for (auto &port : outputs(n)) {
                        string r = t;
                        if (op == "call")
                            r = graphs.at(target(n)).types.at(port);
                        if (oneof(op, "unpack match"))
                            r = fields.at(n.type).at(port);
                        if (port == "state" &&
                            oneof(op, "write read alloc store load free copy fill"))
                            r = a.at(0);
                        if (port == "ptr" && op == "alloc")
                            r = "ptr";
                        if (op == "read" && port == "value")
                            r = "string";
                        if (op == "load" && port == "value")
                            r = n.type;
                        if (op == "discard")
                            r = "bool";
                        if (oneof(op, "sqrt exp log tanh sigmoid sin cos") && n.type.empty() &&
                            !sequence(r))
                            r = "f64";
                        if (oneof(op, "add sub mul div mod rem pow min max fma") &&
                            n.type.empty() && !sequence(r)) {
                            if (find(a.begin(), a.end(), "f64") != a.end())
                                r = "f64";
                            else if (find(a.begin(), a.end(), "f32") != a.end())
                                r = "f32";
                            else if (find(a.begin(), a.end(), "rational") != a.end())
                                r = "rational";
                        }
                        if (extensions.count(op))
                            r = "";
                        g.inferred[k + "." + port] = r;
                    }
                }
            for (auto &k : g.outputs) {
                string t = typeOf(g.sources[k][0]);
                require(compatible(t, g.types[k]),
                        "output " + k + " expects " + g.types[k] + ", got " + t);
            }
            for (auto &[w, num] : uses)
                if (typeOf(w).starts_with("state<"))
                    require(num == 1, "state token fan-out");
            for (auto &k : g.inputs)
                if (g.types.at(k).starts_with("state<"))
                    require(uses[k + "\x1f"] == 1, "unused state " + k);
            for (auto &[k, n] : g.nodes)
                if (oneof(n.op, "alloc store load free read write copy fill")) {
                    require(typeOf(g.sources.at(k)[0]).starts_with("state<"),
                            "expected state at " + k);
                    require(uses[k + "\x1fstate"] == 1, "unconsumed state at " + k);
                }
        } catch (const exception &e) {
            fail(gn + ": " + e.what());
        }
    }
}
} // namespace pask
