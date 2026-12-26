#include "internal.hpp"
#include "config.hpp"
#include <cmath>
#define LIBDSL_FIRESTONE 1
#include "libdsl/LibDSL.hpp"

namespace {
const char *stageName(sh_context::Stage stage) {
    switch (stage) {
        case sh_context::idle: return "idle";
        case sh_context::input: return "input";
        case sh_context::prepared: return "prepared";
        case sh_context::parsed: return "parsed";
        case sh_context::transformed: return "transformed";
        case sh_context::adapted: return "adapted";
        case sh_context::rendered: return "serialized";
        case sh_context::done: return "delivery requested";
    }
    return "unknown";
}
} // namespace

void sh_context::run() {
    using V = mull::Value;
    mull::Runtime vm(vector<std::filesystem::path>{});
    if (stdoutWriter)
        vm.stdoutSink = [&](string_view text) {
            check(stdoutWriter(stdoutUser, text.data(), text.size()), "stdout write failed");
        };
    V::Object api;
    auto bindArgs = [&](const string &name, size_t arity, auto fn) {
        api[name] = V(V::Native([name, arity, fn](const V::List &args) {
            try {
                mull::arity(args, arity);
                return fn(args);
            } catch (const std::exception &e) {
                throw mull::Error("FS:Shiba:" + name + ": " + e.what());
            }
        }));
    };
    auto bind = [&](const string &name, auto fn) {
        bindArgs(name, 0, [fn](const V::List &) { return fn(); });
    };
    auto needStage = [&](bool allowed, const char *prerequisite) {
        if (!allowed)
            throw mull::Error(string(prerequisite) + " (current stage: " + stageName(stage) + ")");
    };
    const auto &ast = trees[SH_AST];
    bind("Preprocessing", [&] { return V(!no_pp); });
    bind("Target", [&] { return V(target); });
    bind("Source", [&] { return V(stage == input ? original : source); });
    bind("Count", [&] { return V(double(ast.nodes.size())); });
    bind("Root", [&] {
        needStage(ast.root != SH_NONE, "no AST; call Parse first");
        return V(double(ast.root));
    });
    bind("Extensions", [&] {
        V::List result;
        sh_atx_spec spec{};
        for (size_t i = 0; sh_atx_at(this, i, &spec); ++i) {
            result.emplace_back(V::Object{
                {"slot", string(atx_slot_name(spec.slot))}, {"label", string(spec.label)},
                {"ebnf", string(spec.ebnf)}, {"keyword", string(spec.keyword ? spec.keyword : "")},
                {"priority", double(spec.priority)}, {"max_tokens", double(spec.max_tokens)}});
        }
        return V(std::move(result));
    });
    bind("Pragmas", [&] {
        V::List result;
        for (auto &p : pragmas)
            result.emplace_back(
                V::Object{{"name", p.name}, {"argument", p.arg}, {"line", double(p.line)}});
        return V(std::move(result));
    });
    auto index = [&](const V &arg) {
        needStage(ast.root != SH_NONE, "no AST; call Parse first");
        double i = arg.number();
        require(i >= 0 && i < ast.nodes.size() && std::floor(i) == i,
                "invalid AST node ID; expected an integer in [0, Count())");
        return sh_id(i);
    };
    bindArgs("Node", 1, [&](const V::List &args) {
        const auto &n = ast.nodes[index(args[0])];
        V::List children;
        for (auto id : n.children)
            children.emplace_back(double(id));
        return V(V::Object{{"kind", n.kind},
                           {"text", n.text},
                           {"begin", double(n.begin)},
                           {"end", double(n.end)},
                           {"children", std::move(children)}});
    });
    bindArgs("Rewrite", 3, [&](const V::List &args) {
        needStage(stage == parsed, "call after Parse and before Transform");
        auto id = index(args[0]);
        const auto &kind = args[1].string();
        const auto &text = args[2].string();
        require(kind.find('\0') == string::npos && text.find('\0') == string::npos,
                "node kind and text cannot contain NUL bytes");
        check(sh_rewrite(this, id, kind.c_str(), text.c_str()), "rewrite failed");
        return V{};
    });
    bind("Preprocess", [&] {
        needStage(stage == input, "call before input preparation");
        require(!no_pp, "preprocessing is disabled; call UseInput");
        preprocess();
        stage = prepared;
        return V{};
    });
    bind("UseInput", [&] {
        needStage(stage == input, "call before input preparation");
        require(no_pp, "preprocessing is enabled; call Preprocess");
        source = original;
        stage = prepared;
        return V{};
    });
    bind("Parse", [&] {
        needStage(stage == prepared, "call after Preprocess or UseInput");
        parse();
        stage = parsed;
        if (semanticAnalysis) analyzeSelected();
        return V{};
    });
    bind("Analyze", [&] {
        needStage(stage == parsed || stage == transformed,
                  "call after Parse or Transform, before Adapt or Serialize");
        // MuLL may have changed node kinds after Parse validated the tree.
        validate();
        if (semanticAnalysis) analyzeSelected();
        passesFor(SH_ANALYZE);
        if (semanticAnalysis) analyzeSelected();
        return V{};
    });
    bind("Transform", [&] {
        needStage(stage == parsed, "call after Parse and before Adapt or Serialize");
        validate();
        passesFor(SH_TRANSFORM);
        if (semanticAnalysis) analyzeSelected();
        stage = transformed;
        return V{};
    });
    bind("Adapt", [&] {
        needStage(stage == transformed, "call after Transform and before Serialize");
        if (semanticAnalysis) analyzeSelected();
        adapt();
        stage = adapted;
        return V{};
    });
    bind("Serialize", [&] {
        if (target == "source")
            needStage(stage == prepared,
                      "source target requires Preprocess or UseInput, without Parse");
        else if (target == "graph" || target == "linear")
            needStage(stage == adapted, "graph and linear targets require Adapt");
        else
            needStage(stage == transformed, "syntax targets require Transform, without Adapt");
        if (semanticAnalysis && target != "source") analyzeSelected();
        render();
        stage = rendered;
        return V{};
    });
    // Call the selected sink only after the entire MuLL program succeeds.
    bind("Deliver", [&] {
        needStage(stage == rendered, "call once after Serialize");
        stage = done;
        return V{};
    });
    vm.extendFirestone({{"Shiba", std::move(api)}});
    vm.run(pipeline.empty() ? string_view(shiba_pipeline) : string_view(pipeline), "pipeline.mull");
    check(stage == done, string("pipeline.mull: program finished at stage '") + stageName(stage) +
                             "' without calling FS:Shiba:Deliver()");
    require(!diagnostics.has_errors(),diagnostics.last_error());
    deliver();
}
