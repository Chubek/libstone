#include "internal.hpp"
#include <charconv>
#include <string_view>
#include <thread>
namespace pask {
namespace {
string producer(const string &w) {
    return w.substr(0, w.find('\x1f'));
}
Value follow(const Results &env, const string &w) {
    auto k = producer(w);
    auto path = w.substr(k.size() + 1);
    auto *v = &env.at(k);
    while (!path.empty() && !v->absent()) {
        v = &v->fields().at(head(path));
        path = tail(path);
    }
    return *v;
}
struct Machine {
    const Program &p;
    Options opt;
    atomic<size_t> fired{0};
    mutex lock;
    map<long, Args> heap;
    long ptr = 0;
    Machine(const Program &program, Options o) : p(program), opt(move(o)) {}
    using Dimensions = map<string, size_t>;
    Value validate(Value v, const string &t, Dimensions &dims) {
        require(!v.absent(), "absent value for " + t);
        if (p.records.count(t)) {
            require(holds_alternative<Results>(v.data), "expected record value for " + t);
            auto &obj = get<Results>(v.data);
            require(obj.size() == (p.variants.count(t) ? 1 : p.records.at(t).size()),
                    "wrong field count for " + t);
            for (auto &[k, x] : obj) {
                require(p.fields.at(t).count(k), "invalid field " + k);
                x = validate(move(x), p.fields.at(t).at(k), dims);
            }
            return v;
        }
        if (sequence(t)) {
            const auto itemType = element(t);
            auto open = t.find('<');
            auto shapeStart = open == string::npos ? t.size() : open + 1 + itemType.size();
            bool shaped = shapeStart < t.size() && t[shapeStart] == ',';
            auto shape = shaped ? t.substr(shapeStart + 1, t.size() - shapeStart - 2) : "";
            if (shape.starts_with("[")) {
                require(shape.ends_with("]"), "invalid shape for " + t);
                shape = shape.substr(1, shape.size() - 2);
            }
            return validateSequence(move(v), t, itemType, shape, shaped, dims);
        }
        return convert(move(v), t);
    }
    Value validateSequence(Value v, const string &t, const string &itemType, string_view shape,
                           bool shaped, Dimensions &dims) {
        require(v.array(), "expected collection for " + t);
        auto &items = get<Args>(v.data);
        auto comma = shape.find(',');
        if (shaped) {
            auto extent = shape.substr(0, comma);
            require(!extent.empty(), "empty dimension in " + t);
            if (isdigit(static_cast<unsigned char>(extent.front()))) {
                size_t size = 0;
                auto end = extent.data() + extent.size();
                auto [ptr, error] = from_chars(extent.data(), end, size);
                require(error == errc{} && ptr == end, "invalid dimension in " + t);
                require(size == items.size(), "wrong extent for " + t);
            } else {
                auto [it, fresh] = dims.emplace(string(extent), items.size());
                require(fresh || it->second == items.size(),
                        "inconsistent dimension " + string(extent));
            }
        }
        for (auto &item : items) {
            if (comma != string_view::npos) {
                item = validateSequence(move(item), t, itemType, shape.substr(comma + 1), shaped,
                                        dims);
            } else if (item.array() && !sequence(itemType)) {
                require(!shaped, "wrong rank for " + t);
                item = validateSequence(move(item), t, itemType, {}, false, dims);
            } else {
                item = validate(move(item), itemType, dims);
            }
        }
        return v;
    }
    Results invoke(string name, const Args &a, size_t depth) {
        require(p.graphs.count(name), "unknown callable " + name);
        auto &g = p.graphs.at(name);
        require(a.size() == g.inputs.size(), "arity mismatch calling " + name);
        Results bindings;
        for (size_t i = 0; i < a.size(); i++)
            bindings[g.inputs[i]] = a[i];
        return frame(g, move(bindings), depth, "");
    }
    Value single(string name, const Args &a, size_t depth) {
        auto r = invoke(name, a, depth);
        require(r.size() == 1, "single result expected for " + name);
        return r.begin()->second;
    }
    Value grad(const Node &n, Args a, size_t depth) {
        auto &g = p.graphs.at(target(n));
        size_t i = find(g.inputs.begin(), g.inputs.end(), n.attr("wrt")) - g.inputs.begin();
        function<Value(Value &)> derive = [&](Value &x) -> Value {
            if (x.array()) {
                Args r;
                for (auto &e : get<Args>(x.data))
                    r.push_back(derive(e));
                return r;
            }
            require(x.data.index() == 3, "gradient input must be floating");
            x.tangent = 1;
            auto y = single(g.name, a, depth);
            x.tangent = 0;
            require(y.data.index() == 3, "gradient requires scalar floating output");
            return y.tangent;
        };
        return derive(a.at(i));
    }
    // Graph closures are immutable tagged values carried on ordinary wires.
    Value apply(const Value &fn, const Value &x, size_t depth) {
        require(depth <= opt.depth, "closure depth exceeded");
        if (fn.data.index() == 5) {
            auto name = fn.str();
            require(name.starts_with("@"), "invalid graph reference");
            return single(name.substr(1), {x}, depth + 1);
        }
        auto &c = fn.fields();
        auto op = c.at("$op").str();
        auto &f = c.at("f");
        auto &g = c.at("g");
        if (op == "compose")
            return apply(g, apply(f, x, depth + 1), depth + 1);
        if (op == "parallel")
            return Args{apply(f, x, depth + 1), apply(g, x, depth + 1)};
        return single(f.str().substr(1), {g, x}, depth + 1);
    }
    Results effect(const Node &n, const Args &a) {
        lock_guard guard(lock);
        auto op = n.op;
        Results r{{"state", binary("add", a[0], 1L)}};
        if (op == "write") {
            cout << (a[1].data.index() == 5 ? a[1].str() : a[1].show()) << flush;
        } else if (op == "read") {
            string s;
            require(bool(getline(cin, s)), "end of input");
            r["value"] = s;
        } else if (op == "alloc") {
            long count = a[1].index();
            require(count > 0 && count <= 1000000, "invalid allocation");
            heap[++ptr] = Args(count);
            r["ptr"] = ptr;
        } else if (op == "copy" || op == "fill") {
            auto &dst = heap.at(a[1].index());
            size_t count = a[3].index();
            require(count <= dst.size(), "destination too small");
            if (op == "copy") {
                auto src = heap.at(a[2].index());
                require(count <= src.size(), "source too small");
                copy_n(src.begin(), count, dst.begin());
            } else
                fill_n(dst.begin(), count, a[2]);
        } else {
            auto address = a[1].index();
            require(heap.count(address), "invalid or freed pointer");
            if (op == "free")
                heap.erase(address);
            else {
                auto &v = heap.at(address).at(Value::parse(n.attr("offset", "0")).index());
                if (op == "load") {
                    require(!v.absent(), "uninitialized load");
                    r["value"] = convert(v, n.type);
                } else
                    v = convert(a[2], n.type);
            }
        }
        return r;
    }
    Results execute(Node n, const Args &a, size_t depth) {
        auto op = n.op;
        auto out = [](Value x) -> Results { return {{"value", move(x)}}; };
        if (op == "merge") {
            require(a[0].absent() || a[1].absent(), "two active merge paths");
            return out(a[0].absent() ? a[1] : a[0]);
        }
        if (any_of(a.begin(), a.end(), [](auto &v) { return v.absent(); })) {
            Results r;
            for (auto &k : p.outputs(n))
                r[k] = {};
            return r;
        }
        if (p.extensions.count(op))
            return p.extensions.at(op).execute(n, a);
        if (op == "call")
            return invoke(target(n), a, depth + 1);
        if (op == "grad")
            return out(grad(n, a, depth + 1));
        if (op == "apply")
            return out(apply(a[0], a[1], depth + 1));
        if (oneof(op, "compose parallel bind"))
            return out(Results{{"$op", op}, {"f", a[0]}, {"g", a[1]}});
        if (op == "borrow")
            return out(a[0]);
        if (op == "fix") {
            Value prev = a[0];
            for (;;) {
                tick();
                auto next = single(target(n), {prev}, depth + 1);
                if (next.show() == prev.show())
                    return out(next);
                prev = move(next);
            }
        }
        if (op == "iterate" || op == "while") {
            Value state = a[0];
            long count = op == "iterate" ? Value::parse(n.attr("count")).index() : 0;
            while (op == "iterate" ? count-- > 0
                                   : single(n.attr("test"), {state}, depth + 1).boolean()) {
                tick();
                state = single(op == "iterate" ? target(n) : n.attr("body"), {state}, depth + 1);
            }
            return out(state);
        }
        if (oneof(op, "map filter zipwith fold reduce scan")) {
            auto &v = a[0].list();
            Args r;
            auto fn = target(n);
            Value acc;
            if (op == "zipwith")
                require(a[1].list().size() == v.size(), "zip size mismatch");
            if (n.attrs.count("initial") || n.attrs.count("identity"))
                acc = Value::parse(n.attr("initial", n.attr("identity")));
            for (size_t i = 0; i < v.size(); i++) {
                tick();
                auto &x = v[i];
                if (op == "map")
                    r.push_back(single(fn, {x}, depth + 1));
                else if (op == "filter") {
                    if (single(fn, {x}, depth + 1).boolean())
                        r.push_back(x);
                } else if (op == "zipwith")
                    r.push_back(single(fn, {x, a[1].list()[i]}, depth + 1));
                else {
                    bool exclusive = n.attr("mode") == "exclusive";
                    if (op == "scan" && exclusive) {
                        require(!acc.absent(), "exclusive scan needs initial");
                        r.push_back(acc);
                    }
                    acc = acc.absent() ? x : single(fn, {acc, x}, depth + 1);
                    if (op == "scan" && !exclusive)
                        r.push_back(acc);
                }
            }
            if (op == "reduce" || op == "fold") {
                require(!acc.absent(), "empty fold needs initial");
                return out(acc);
            }
            return out(r);
        }
        if (op == "pack") {
            Results r;
            auto &keys = p.records.at(n.type);
            for (size_t i = 0; i < keys.size(); i++)
                r[keys[i]] = convert(a[i], p.fields.at(n.type).at(keys[i]));
            return out(r);
        }
        if (op == "unpack")
            return a[0].fields();
        if (op == "tag") {
            auto k = n.attr("tag");
            return out(Results{{k, convert(a[0], p.fields.at(n.type).at(k))}});
        }
        if (op == "match") {
            Results r;
            for (auto &k : p.outputs(n))
                r[k] = {};
            require(a[0].fields().size() == 1, "expected one tag");
            auto &[k, v] = *a[0].fields().begin();
            r.at(k) = v;
            return r;
        }
        if (op == "extract" || op == "insert") {
            auto x = a[0];
            if (x.array()) {
                auto &v = get<Args>(x.data).at(Value::parse(n.attr("index")).index());
                if (op == "extract")
                    return out(v);
                v = a[1];
            } else {
                auto &v = get<Results>(x.data).at(n.attr("field"));
                if (op == "extract")
                    return out(v);
                v = a[1];
            }
            return out(x);
        }
        if (oneof(op, "alloc load store free write read copy fill"))
            return effect(n, a);
        return primitive(n, a);
    }
    void tick() { require(++fired <= opt.steps, "step budget exhausted"); }
    Results frame(const Graph &g, Results env, size_t depth, string output) {
        require(depth <= opt.depth, "call depth exceeded");
        tick();
        Dimensions dims;
        Attr generic;
        auto checkParam = [&](string t, const Value &v) {
            if (g.attrs.count("param_" + t)) {
                auto c = g.attrs.at("param_" + t);
                auto actual = kind(v);
                if (c == "Numeric")
                    require(numeric(actual), "non-numeric parameter " + t);
                if (c == "Integer")
                    require(actual == "integer", "non-integer parameter " + t);
                if (generic.count(t))
                    require(generic.at(t) == actual, "inconsistent parameter " + t);
                generic[t] = actual;
            }
        };
        for (auto &[k, v] : env)
            require(find(g.inputs.begin(), g.inputs.end(), k) != g.inputs.end(),
                    "unknown input " + k);
        for (auto &k : g.inputs) {
            auto t = g.types.at(k);
            if (t.starts_with("state<") && !env.count(k))
                env[k] = 0L;
            require(env.count(k), "missing input " + k);
            checkParam(t, env[k]);
            env[k] = validate(env[k], t, dims);
        }
        set<string> live;
        Ports work;
        for (auto &k : g.outputs)
            if (output.empty() || output == k || g.types.at(k).starts_with("state<"))
                work.push_back(k);
        if (!output.empty())
            require(find(g.outputs.begin(), g.outputs.end(), output) != g.outputs.end(),
                    "unknown output " + output);
        while (!work.empty()) {
            string k = work.back();
            work.pop_back();
            if (live.insert(k).second && g.sources.count(k))
                for (auto &w : g.sources.at(k))
                    work.push_back(producer(w));
        }
        for (auto &level : g.levels) {
            Ports keys;
            for (auto &k : level)
                if (live.count(k))
                    keys.push_back(k);
            vector<Results> batch(keys.size());
            vector<exception_ptr> errors(keys.size());
            atomic<size_t> cursor{0};
            auto worker = [&] {
                for (size_t i; (i = cursor.fetch_add(1)) < keys.size();) {
                    auto &k = keys[i];
                    auto n = g.nodes.at(k);
                    try {
                        tick();
                        Args a;
                        for (auto &w : g.sources.at(k))
                            a.push_back(follow(env, w));
                        if (n.type.empty() &&
                            oneof(n.op,
                                  "add sub mul div mod rem neg abs pow and or xor not rotl rotr "
                                  "shl lshr ashr bswap bitrev clz ctz popcnt min max fma")) {
                            auto t = g.inferred.at(k + ".value");
                            if (fixedInt(t) || floating(t))
                                n.type = t;
                        }
                        batch[i] = execute(n, a, depth);
                        for (auto &port : p.outputs(n))
                            require(batch[i].count(port), "missing result " + port);
                        if (opt.trace || opt.observe || n.attr("trace") == "true") {
                            lock_guard guard(lock);
                            if (opt.trace || n.attr("trace") == "true")
                                cerr << g.name << "." << k << " [" << n.op << "] "
                                     << Value(batch[i]).show() << "\n";
                            if (opt.observe)
                                opt.observe(g.name, n, a, batch[i]);
                        }
                    } catch (const exception &e) {
                        errors[i] = make_exception_ptr(runtime_error(
                            g.name + "." + k + " line " + to_string(n.line) + ": " + e.what()));
                    } catch (...) {
                        errors[i] = current_exception();
                    }
                }
            };
            // Workers read a frozen environment. Publish the entire level after joining.
            {
                vector<jthread> pool;
                if (!depth)
                    for (size_t i = 1; i < min({keys.size(), opt.workers, size_t(128)}); i++)
                        pool.emplace_back(worker);
                worker();
            }
            for (size_t i = 0; i < keys.size(); i++) {
                if (errors[i])
                    rethrow_exception(errors[i]);
                env[keys[i]] = move(batch[i]);
            }
        }
        Results r;
        for (auto &k : g.outputs)
            if (live.count(k)) {
                r[k] = validate(follow(env, g.sources.at(k)[0]), g.types.at(k), dims);
                checkParam(g.types.at(k), r[k]);
            }
        return r;
    }
};
} // namespace
Results Program::run(string name, Results args, Options o) const {
    if (name.empty())
        name = entry;
    require(graphs.count(name), "unknown graph " + name);
    auto &g = graphs.at(name);
    require(!g.sources.empty(), "verify the program first");
    Machine m(*this, o);
    return m.frame(g, move(args), 0, o.output);
}
} // namespace pask
