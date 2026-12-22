#include "semantic.hpp"
#include <cstdio>

void sh_context::analyzeC23() {
    desugar();
    const auto &tree = trees[SH_AST];
    auto diagnostic = [&](sh_id id, const char *severity, string_view message) {
        const char *name = file.c_str();
        size_t line = 1;
        sh_location(this, tree.nodes.at(id).begin, &name, &line);
        return string(name) + ":" + std::to_string(line) + ": " + severity + ": " +
               string(message);
    };
    auto constraint = [&](sh_id id, string_view message) {
        throw std::runtime_error(diagnostic(id, "error", message));
    };
    auto warning = [&](sh_id id, string_view message) {
        auto text = diagnostic(id, "warning", message) + "\n";
        if (stderrWriter)
            check(stderrWriter(stderrUser, text.data(), text.size()), "stderr write failed");
        else
            std::fwrite(text.data(), 1, text.size(), stderr);
    };
    SemanticFacts facts;
    sh_semantic_types(tree, constraint, warning, facts);
    sh_semantic_control(tree, constraint, facts);
    sh_semantic_constants(tree, constraint);
    sh_semantic_flow(tree, warning, facts);
}
