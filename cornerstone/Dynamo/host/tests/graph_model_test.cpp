#include <dynamo/ldynamo.hpp>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {

namespace fs = std::filesystem;

dynamo::Source read(const fs::path &path) {
    std::ifstream input(path, std::ios::binary);
    if (!input)
        throw std::runtime_error("cannot open " + path.string());
    return {path.string(), {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()}};
}

void check(bool condition, const char *description) {
    if (!condition)
        throw std::runtime_error(description);
}

dynamo::Project graph_with(std::string_view fields) {
    return {"gssa", "graphical", {"graph.lua",
            "return {\n  name = 'gssa', kind = 'graphical',\n  " + std::string(fields) + "\n}\n"}, {}};
}

void reject(std::string_view fields, std::string_view location, std::string_view message) {
    try {
        dynamo::build(graph_with(fields));
    } catch (const std::runtime_error &error) {
        const std::string_view diagnostic(error.what());
        check(diagnostic.starts_with(location) && diagnostic.find(message) != std::string_view::npos,
              error.what());
        return;
    }
    throw std::runtime_error("expected rejection: " + std::string(fields));
}

void run(const fs::path &example) {
    const auto facets = example / "facets";
    const auto model = dynamo::build({"gssa", "graphical", read(facets / "ir.gssa.lua"),
                                     {{"rewrite", read(facets / "rewrite.gssa.lua")},
                                      {"proof", read(facets / "proof.gssa.lua")}}});
    const auto *graph = model.graphical_profile();
    check(graph != nullptr && model.operation_count() == 0, "expected graphical profile, not linear operations");
    check(graph->node_type == "GSSA.Node" && graph->edge_type == "GSSA.Edge", "missing CCAMR term names");
    check(graph->kinds == std::vector<std::string>{"value", "phi", "branch", "return"}, "incorrect kinds");
    check(graph->invariants == std::vector<std::string>{"single_assignment", "dominance", "type_consistency",
                                                        "valid_control_flow"}, "incorrect invariants");
    check(graph->effects == std::vector<std::string>{"pure", "reads_memory", "writes_memory", "may_trap"},
          "incorrect effects");
    check(model.find_facet("rewrite", "rewrite.gssa") && model.find_facet("proof", "proof.gssa"),
          "missing example facet declarations");

    const auto minimal = dynamo::build(graph_with(""));
    const auto *empty = minimal.graphical_profile();
    check(empty && !empty->node_type && !empty->edge_type && empty->kinds.empty() &&
              empty->invariants.empty() && empty->effects.empty(), "expected optional graphical fields");

    const auto literals = dynamo::build(graph_with("node = 'Node', edge = 'Edge', effects = {}"));
    const auto *literal_graph = literals.graphical_profile();
    check(literal_graph && literal_graph->node_type == "Node" && literal_graph->edge_type == "Edge" &&
              literal_graph->effects.empty(),
          "expected literal type names and an empty effects list");

    const auto linear = dynamo::build({"tiny", "linear", {"linear.lua", R"lua(
        return { name = 'tiny', kind = 'linear', operations = { { name = 'ret', operands = {} } } }
    )lua"}, {}});
    check(linear.graphical_profile() == nullptr, "linear model exposed a graphical profile");

    reject("node = compute_type()", "graph.lua:3:10:", "invalid type for 'node'");
    reject("edge = nil", "graph.lua:3:10:", "invalid type for 'edge'");
    reject("edge = ''", "graph.lua:3:10:", "'edge' must be nonempty text");
    reject("kinds = 1", "graph.lua:3:11:", "invalid type for 'kinds'");
    reject("kinds = { value = 'phi' }", "graph.lua:3:13:", "'kinds' requires an array");
    reject("invariants = { 1 }", "graph.lua:3:18:", "invalid type for 'invariants'");
    reject("invariants = { 'dominance', 'dominance' }", "graph.lua:3:31:", "duplicate 'invariants' entry");
    reject("effects = { '' }", "graph.lua:3:15:", "'effects' must be nonempty text");
    reject(R"lua(effects = { 'a\000b' })lua", "graph.lua:3:15:", "without NUL");
}

} // namespace

int main(int argc, char **argv) {
    try {
        check(argc == 2, "expected path to 02-graphical-ssa");
        run(argv[1]);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
