#pragma once
#include <atomic>
#include <functional>
#include <gmpxx.h>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <variant>
#include <vector>

namespace pask {
using std::string, std::vector, std::map;
using Attr = map<string, string>;
struct Value {
    using List = vector<Value>;
    using Object = map<string, Value>;
    std::variant<std::monostate, mpz_class, mpq_class, double, bool, string, List, Object> data;
    double tangent = 0;
    Value() = default;
    Value(int n) : data(mpz_class(n)) {}
    Value(const char *s) : data(string(s)) {}
    Value(long n) : data(mpz_class(n)) {}
    Value(mpz_class n) : data(n) {}
    Value(mpq_class n) : data(n) {}
    Value(double n, double d = 0) : data(n), tangent(d) {}
    Value(bool b) : data(b) {}
    Value(string s) : data(s) {}
    Value(List v) : data(std::move(v)) {}
    Value(Object v) : data(std::move(v)) {}
    bool absent() const { return data.index() == 0; }
    bool array() const { return data.index() == 6; }
    const List &list() const { return std::get<List>(data); }
    const Object &fields() const { return std::get<Object>(data); }
    const string &str() const { return std::get<string>(data); }
    const mpz_class &integer() const { return std::get<mpz_class>(data); }
    bool boolean() const { return std::get<bool>(data); }
    double real() const;
    long index() const;
    string show() const;
    static Value parse(string);
};
using Args = Value::List;
using Results = Value::Object;
struct Node {
    string name, op, type;
    Attr attrs;
    int line = 0;
    string attr(string key, string fallback = "") const;
};
struct Edge {
    string src, dst;
    Attr attrs;
};
using Ports = vector<string>;
struct Graph {
    string name;
    Ports inputs, outputs;
    Attr types, attrs;
    map<string, Node> nodes;
    vector<Edge> edges;
    // Derived by verification. Each wire stores a producer and optional port path.
    map<string, Ports> sources;
    vector<Ports> levels;
    Attr inferred;
};
struct Operator {
    Ports inputs, outputs;
    std::function<Results(const Node &, const Args &)> execute;
};
struct Options {
    size_t workers = 1, steps = 1000000, depth = 128;
    bool trace = false;
    string output;
    std::function<void(const string &, const Node &, const Args &, const Results &)> observe;
};
struct Rewrite {
    string name, root, replacement;
    map<string, Node> pattern;
    map<string, Ports> operands;
    Attr predicates;
};
struct Program {
    vector<Rewrite> rules;
    map<string, Graph> graphs;
    std::set<string> variants;
    map<string, Ports> records;
    map<string, Attr> fields;
    map<string, Operator> extensions;
    string entry;
    static Program parse(const string &);
    static Program load(const string &bytes);
    string encode() const;
    void verify();
    void optimize();
    string dump() const;
    string dot(string graph = "") const;
    Results run(string graph, Results args, Options options = {}) const;
    Ports inputs(const Node &) const;
    Ports outputs(const Node &) const;
};
int cli(int, char **, string embedded = "");
} // namespace pask
