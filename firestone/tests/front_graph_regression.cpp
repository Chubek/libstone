#include "libfront/AST2DAG.hpp"
#include "libfront/CallgraphBuilder.hpp"
#include "libfront/HeapGraphBuilder.hpp"
#include "libfront/ImportGraphBuilder.hpp"
#include <cassert>

using namespace firestone::front;

int main() {
    Node leaf{"int", "1", {}};
    Node tree{"pair", "", {leaf, leaf}};
    auto dag = to_dag(tree);
    assert(dag.nodes.size() == 2);
    assert((dag.nodes[dag.root].children == std::vector<Id>{0, 0}));
    tree.children[1].span.begin = 1;
    assert(to_dag(tree).nodes.size() == 3);
    bool rejected = false;
    try { (void)to_dag(tree, {0, 10}); } catch (const std::length_error &) { rejected = true; }
    assert(rejected);

    Node deep{"leaf", "", {}};
    for (int i = 0; i < 3000; ++i) {
        std::vector<Node> children;
        children.push_back(std::move(deep));
        deep = Node{"wrap", "", std::move(children)};
    }
    assert(to_dag(deep, {3000, 3001}).nodes.size() == 3001);

    rejected = false;
    try { (void)imports({Node{"module", "M", {Node{"import", "", {}}}}}); }
    catch (const std::invalid_argument &) { rejected = true; }
    assert(rejected);
    assert((import_order({{"a", {"b"}}, {"b", {}}}) == std::vector<std::string>{"b", "a"}));

    Program p;
    p.nodes.resize(6);
    p.nodes[0].kind = "fn";
    p.nodes[0].children = {1, 2};
    p.nodes[1].kind = "param";
    p.nodes[2].kind = "block";
    p.nodes[3].kind = "call";
    p.nodes[3].target = 0;
    p.nodes[3].children = {4, 5};
    p.nodes[4].kind = "int";
    p.nodes[5].kind = "int";
    auto h = heap_graph(p);
    assert(h.at(1).count(4));
    assert(!h.count(2));
    assert(callgraph(p).at(none).count(0));
    p.nodes[3].owner = 4;
    assert(!callgraph(p).count(4));
    p.nodes[3].target = 4;
    h = heap_graph(p);
    assert(!h.count(3));
}
