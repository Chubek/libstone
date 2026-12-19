#include "internal.hpp"
#include "config.hpp"
#define LIBDSL_FIRESTONE 1
#include "libdsl/LibDSL.hpp"

void sh_context::run() {
    using V = mull::Value;
    mull::Runtime vm(vector<std::filesystem::path>{});
    V::Object api;
    auto bind = [&](const string &name, auto fn) {
        api[name] = V(V::Native([fn](const V::List &args) {
            mull::arity(args, 0);
            return fn();
        }));
    };
    bind("Preprocessing", [&] { return V(!no_pp); });
    bind("Target", [&] { return V(target); });
    bind("Source", [&] { return V(stage == input ? original : source); });
    bind("Count", [&] { return V(double(trees[0].nodes.size())); });
    bind("Root", [&] {
        require(trees[0].root != SH_NONE, "no AST");
        return V(double(trees[0].root));
    });
    bind("Pragmas", [&] {
        V::List result;
        for (auto &p : pragmas)
            result.emplace_back(
                V::Object{{"name", p.name}, {"argument", p.arg}, {"line", double(p.line)}});
        return V(std::move(result));
    });
    auto index = [&](const V &arg) {
        double i = arg.number();
        require(i >= 0 && i < trees[0].nodes.size() && std::floor(i) == i, "invalid AST node");
        return sh_id(i);
    };
    api["Node"] = V(V::Native([&](const V::List &args) {
        mull::arity(args, 1);
        auto &n = trees[0].nodes[index(args[0])];
        V::List children;
        for (auto id : n.children)
            children.emplace_back(double(id));
        return V(V::Object{{"kind", n.kind},
                           {"text", n.text},
                           {"begin", double(n.begin)},
                           {"end", double(n.end)},
                           {"children", std::move(children)}});
    }));
    api["Rewrite"] = V(V::Native([&](const V::List &args) {
        mull::arity(args, 3);
        require(stage == parsed, "rewrite after parsing and before Transform");
        check(sh_rewrite(this, index(args[0]), args[1].string().c_str(), args[2].string().c_str()),
              "rewrite failed");
        return V{};
    }));
    bind("Preprocess", [&] {
        require(stage == input && !no_pp, "invalid preprocessing stage");
        preprocess();
        stage = prepared;
        return V{};
    });
    bind("UseInput", [&] {
        require(stage == input && no_pp, "raw input not selected");
        source = original;
        stage = prepared;
        return V{};
    });
    bind("Parse", [&] {
        require(stage == prepared, "parse requires prepared input");
        parse();
        stage = parsed;
        return V{};
    });
    bind("Analyze", [&] {
        require(stage == parsed || stage == transformed, "analysis requires syntax");
        passesFor(SH_ANALYZE);
        return V{};
    });
    bind("Transform", [&] {
        require(stage == parsed, "transform requires parsed input");
        validate();
        passesFor(SH_TRANSFORM);
        stage = transformed;
        return V{};
    });
    bind("Adapt", [&] {
        require(stage == transformed, "IR requires transformed input");
        adapt();
        stage = adapted;
        return V{};
    });
    bind("Serialize", [&] {
        bool irTarget = target == "graph" || target == "linear";
        require(stage == (target == "source" ? prepared
                          : irTarget         ? adapted
                                             : transformed),
                "target prerequisites unsatisfied");
        render();
        stage = rendered;
        return V{};
    });
    // Commit external side effects only after the entire MuLL program succeeds.
    bind("Deliver", [&] {
        require(stage == rendered, "no serialized result");
        stage = done;
        return V{};
    });
    vm.extendFirestone({{"Shiba", std::move(api)}});
    vm.run(pipeline.empty() ? shiba_pipeline : pipeline, "pipeline.mull");
    check(stage == done, "pipeline did not deliver a result");
    deliver();
}
