#include <dynamo/documentation.hpp>

#include <iostream>
#include <stdexcept>

namespace {

void check(bool condition, const char *description) {
    if (!condition)
        throw std::runtime_error(description);
}

void test_linear() {
    dynamo::Project project{
        "sample", "linear", {"/first/worktree/control.lua", R"lua(
            local typing = require("typing")
            local Reg = typing.NewTerm("Sample.Reg", function() error("validator executed") end)
            return {
                name = "sample", kind = "linear",
                operands = { reg = Reg, imm = "sint<64>", ["field`"] = "type\tname" },
                operations = {
                    { name = "set", operands = { "reg", "imm" }, result = Reg },
                    { name = "stop", operands = {} },
                    { name = "odd```\n# heading", operands = { "field`", "extra" }, result = "out\r\nline" },
                },
            }
        )lua"},
        {{"analysis", {"/first/worktree/analysis.sample.lua", R"lua(
              return { facet = "analysis", ir = "sample", form = "linear", domain = "constant",
                       transfer = function() error("callback executed") end }
          )lua"}},
         {"rewrite", {"C:\\private\\rewrite`name.lua", R"lua(
              return { facet = "rewrite", ir = "sample", form = "linear",
                       name = "`<script>alert(1)</script> [link](https://example.test)\r\n# heading\x1B",
                       rules = { "example" } }
          )lua"}}}};
    const auto model = dynamo::build(project);
    const auto markdown = dynamo::emit_markdown(model);
    check(markdown == dynamo::emit_markdown(model), "emission is not deterministic");
    check(markdown.starts_with("# IR: `sample`\n\nKind: `linear`\n"), "missing IR identity");
    check(markdown.find("## Graphical profile") == std::string::npos,
          "graphical section leaked into linear reference");
    check(markdown.find("does not execute callbacks or run facet backends") != std::string::npos,
          "missing declaration-only scope");
    check(markdown.find("validator executed") == std::string::npos &&
              markdown.find("callback executed") == std::string::npos,
          "callback source was published");
    check(markdown.find("- `set(reg: Sample.Reg, imm: sint<64>) -> Sample.Reg`\n- `stop()`\n") !=
              std::string::npos,
          "incorrect signatures or declaration order");
    check(markdown.find("- `reg`: `Sample.Reg` (CCAMR term)\n- `imm`: `sint<64>`\n") != std::string::npos,
          "missing operand types or term marker");
    check(markdown.find(R"(- `odd\x60\x60\x60\x0A# heading(field\x60: type\x09name, extra) -> out\x0D\x0Aline`)") !=
              std::string::npos,
          "unsafe operation, operand or type text");
    check(markdown.find("- `analysis`: `analysis.sample` (source: `analysis.sample.lua`)\n") != std::string::npos,
          "missing analysis facet or its basename");
    check(markdown.find(R"(- `rewrite`: `\x60<script>alert(1)</script> [link](https://example.test)\x0D\x0A# heading\x1B` (source: `rewrite\x60name.lua`))") !=
              std::string::npos,
          "unsafe facet name or basename");
    check(markdown.find("\n# heading") == std::string::npos && markdown.find('\r') == std::string::npos &&
              markdown.find('\x1b') == std::string::npos,
          "model text escaped its code span");

    project.control.path = "/second/worktree/control.lua";
    project.facets[0].source.path = "/second/worktree/analysis.sample.lua";
    project.facets[1].source.path = "/second/worktree/rewrite`name.lua";
    check(markdown == dynamo::emit_markdown(dynamo::build(project)),
          "output depends on source directories or separator style");
}

void test_graphical() {
    const auto graphical = dynamo::build({"graph", "graphical", {"graph.lua", R"lua(
        local typing = require("typing")
        local Node = typing.NewTerm("Graph.Node`\n# heading", function() error("graph validator executed") end)
        return {
            name = "graph", kind = "graphical",
            node = Node,
            edge = " edge\\path\r\n ",
            kinds = { "phi", "block`\n## heading" },
            invariants = { "single_assignment", "dominance`<b>" },
            effects = { "writes_memory\t`", "pure" },
        }
    )lua"}, {}});
    const auto graph_doc = dynamo::emit_markdown(graphical);
    check(graph_doc.find("Kind: `graphical`") != std::string::npos &&
              graph_doc.find("No operation signatures in the normalized model.") != std::string::npos &&
              graph_doc.find("No operand type declarations.") != std::string::npos &&
              graph_doc.find("No facet declarations.") != std::string::npos,
          "missing graphical identity or empty section markers");
    check(graph_doc.find(R"md(## Graphical profile

These are declarations, not enforcement. This reference does not validate graphs against the declared types, kinds, invariants, or effects.

- Node type: `Graph.Node\x60\x0A# heading`
- Edge type: `  edge\\path\x0D\x0A  `

### Declared kinds

- `phi`
- `block\x60\x0A## heading`

### Declared invariants

- `single_assignment`
- `dominance\x60<b>`

### Declared effects

- `writes_memory\x09\x60`
- `pure`
)md") != std::string::npos,
          "missing, reordered, or unescaped graphical declarations or scope note");
    check(graph_doc.find("graph validator executed") == std::string::npos,
          "graph validator source was published");
    check(graph_doc == dynamo::emit_markdown(graphical), "graphical emission is not deterministic");

    const auto minimal = dynamo::build({"minimal", "graphical", {"minimal.lua", R"lua(
        return { name = "minimal", kind = "graphical", kinds = { "block" }, effects = {} }
    )lua"}, {}});
    const auto minimal_doc = dynamo::emit_markdown(minimal);
    check(minimal_doc.find("- Node type: Not declared.\n- Edge type: Not declared.\n") != std::string::npos &&
              minimal_doc.find("### Declared invariants\n\nNone declared.\n") != std::string::npos &&
              minimal_doc.find("### Declared effects\n\nNone declared.\n") != std::string::npos,
          "missing markers for absent or empty graphical declarations");
}

} // namespace

int main() {
    try {
        test_linear();
        test_graphical();
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
