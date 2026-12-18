#include "libfront/Front.hpp"
#include <iostream>

using namespace firestone::front;
using B = ASTBuilder;
#define CHECK(expr)                                                                                          \
    do {                                                                                                     \
        if (!(expr))                                                                                         \
            throw std::runtime_error(#expr);                                                                 \
    } while (false)

template <class F> void rejects(F run) {
    try {
        run();
    } catch (const std::invalid_argument &) {
        return;
    } catch (const std::length_error &) {
        return;
    }
    throw std::runtime_error("expected rejection");
}
Node one = B::make("int", "1"), yes = B::make("bool", "true"), x = B::name("x");
Node op(std::string k, std::vector<Node> args) { return B::make(k, "", args); }
Node let(Node n) { return B::make("let", "x", {n}); }
Node fn(std::string name, Node body) { return B::make("fn", name, {B::block({body})}); }

void trees() {
    Node s = B::make("string", std::string("a:\0b", 4), {}, {"a b", 1, 9}, {{"a", "b"}});
    auto root = op("eq", {s, s});
    auto bytes = serialize(root);
    CHECK(deserialize(bytes) == root);
    for (Id i = 0; i < bytes.size(); ++i)
        rejects([&] { deserialize(bytes.substr(0, i)); });
    rejects([&] { deserialize(bytes + "!"); });
    rejects([&] { deserialize(bytes, {0, 20}); });
    rejects([&] { deserialize("LF1:9999999999999999999999999:"); });
    auto dag = to_dag(root);
    CHECK(dag.nodes.size() == 2 && dag.nodes.at(dag.root).children == std::vector<Id>({0, 0}));
    auto copy = adapt(
        root, [](const Node &n) { return Node{n.kind, n.text, {}, n.span, n.tags}; },
        [](const Node &n) -> const auto & { return n.children; });
    CHECK(copy == root);
    struct Trace {
        std::string path;
        void enter(const Node &n) { path += n.kind; }
        void leave(const Node &) { path += "/"; }
    } trace;
    listen(root, trace);
    CHECK(trace.path == "eqstring/string//");
    CHECK(tag(root, [](const Node &) { return Tags{{"test", "yes"}}; }).children[1].tags.count("test"));
    CHECK(desugar(op("neg", {one})).kind == "sub");
    CHECK(desugar(op("unless", {yes, one})).children[0].kind == "not");
    CHECK(normalize(op("seq", {op("seq", {one, one})})).children.size() == 2);
    CHECK(canonicalize(one, {{"int", "number"}}).kind == "number");
    rejects([&] { canonicalize(one, {{"int", "int"}}); });
    ASTExtender ext;
    ext.define("int", [](Node n) { return n; });
    rejects([&] { ext.expand(one, 4); });
    auto rank = [](const Node &n) { return n.kind == "int" ? 1 : 0; };
    CHECK(disambiguate(op("choice", {one, yes}), rank) == one);
    rejects([&] { disambiguate(op("choice", {one, one}), rank); });
    CHECK(!verify(op("if", {})).ok());
    CHECK(!verify(B::make("int", "1x")).ok());
    CHECK(!verify(B::make("fn", "f")).ok());
}

void programs() {
    auto branch = B::block({op("return", {one})});
    CHECK(verify(fn("branch", op("if", {yes, branch, branch}))).ok());
    CHECK(!verify(op("if", {yes, let(one), x})).ok());
    auto f = B::make("fn", "f",
                     {B::make("param", "x"), B::block({fn("g", op("add", {x, one})), B::call("g", {})})});
    auto tree = B::block({f, B::call("f", {one})});
    auto r = verify(tree);
    CHECK(r.ok());
    CHECK(r.types.at(0).str() == "Int");
    CHECK(elaborate(tree, r.types).tags.at("inferred") == "Int");
    CHECK(captures(r.program).at(4).count(2));
    CHECK(callgraph(r.program).at(1).count(4));
    CHECK(references(r.program).at(2).front() == 7);
    CHECK(!verify(B::block({f, B::call("f", {})})).ok());
    CHECK(!verify(B::block({f, B::call("f", {yes})})).ok());
    CHECK(!verify(B::block({let(one), let(yes)})).ok());
    auto shadow = verify(B::block({let(one), B::block({let(x), x}), x}));
    CHECK(shadow.ok() && shadow.program[5].target == 1 && shadow.program[6].target == 4 &&
          shadow.program[7].target == 1);
    auto missing = x;
    missing.span = {"test", 7, 8};
    CHECK(verify(missing).errors.at(0).span == missing.span);
    auto recursive =
        verify(B::block({fn("a", B::call("b", {})), fn("b", B::block({op("print", {one}), B::call("a", {})})),
                         B::call("a", {})}));
    CHECK(recursive.ok() && effects(recursive.program).at(none).count("io"));
    auto deps = imports({B::make("module", "A", {B::make("import", "B")}), B::make("module", "B")});
    CHECK(import_order(deps).front() == "B");
    deps["B"].insert("A");
    rejects([&] { import_order(deps); });
    rejects([] { import_order({{"a", {"b"}}}); });
}

void types() {
    Type a{"?a"}, i{"Int"}, b{"Bool"}, box{"Box", {i}};
    CHECK(kind_check(box) && !kind_check({"Box"}));
    CHECK(annotation("Ref<Box<Int>>")->str() == "Ref<Box<Int>>");
    CHECK(!solve({{a, {"Box", {a}}}}).errors.empty());
    auto rollback = solve({{{"pair", {a, b}}, {"pair", {i, i}}}, {a, b}});
    CHECK(rollback.errors.size() == 1 && rollback.bindings.at("?a") == b);
    std::vector<Signature> choices{{"id", {a}, a}, {"id", {i}, i}};
    CHECK(resolve_overload(choices, "id", {i}).index == 1);
    CHECK(dispatch_targets(choices, "id", {{i}, {b}}).size() == 2);
    choices.push_back(choices[1]);
    rejects([&] { resolve_overload(choices, "id", {i}); });
    CHECK(specialize({"Box", {a}}, {{"?a", i}}) == box);
    auto templ = fn("make", op("box", {one}));
    templ.tags["type"] = "?a";
    auto instance = instantiate(templ, {"?a"}, {box});
    CHECK(instance.text == "make<Box<Int>>" && verify(instance).ok());
    rejects([&] { specialize(a, {}); });
}

void storage() {
    auto inner = B::block({let(one), op("borrow", {x})});
    CHECK(!verify(fn("inner", B::block({B::make("let", "z", {inner}), one}))).ok());
    auto move = op("move", {x});
    CHECK(!verify(B::block({let(one), op("if", {yes, move, x}), x})).ok());
    CHECK(verify(B::block({let(one), op("if", {yes, move, x}), B::make("assign", "x", {one}), x})).ok());
    CHECK(!verify(fn("leak", B::block({let(one), op("borrow", {x})}))).ok());
    auto r = verify(fn("boxer", B::block({let(op("box", {one})), x})));
    CHECK(r.ok() && lifetimes(r.program).at(4).escapes);
    CHECK(lifetimes(r.program).at(3).last == 6);
    CHECK(verify(op("load", {op("box", {one})})).types[0].str() == "Int");
}
int main() {
    trees();
    programs();
    types();
    storage();
    std::cout << "libfront tests passed\n";
}
