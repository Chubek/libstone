#include "pipeline.hpp"

#include <mull/mu3ac/Mu3AC.hpp>

namespace mlvm::backend::mull {

std::string compile(std::string_view source, Stage stage, const Options& options)
{
    switch (stage) {
    case Stage::graph:
    case Stage::mu3ac:
        break;
    case Stage::assembly:
        if (options.target != assembly_target)
            throw std::invalid_argument("unsupported MuLL assembly target '" + options.target +
                                        "'; supported target: " + std::string(assembly_target));
        if (options.selection_rules.empty())
            throw std::invalid_argument("MuLL assembly requires Firestone's mull-native.sexpr selection rules");
        break;
    default:
        throw std::invalid_argument("unknown MuLL compilation stage");
    }

    ::mull::Runtime runtime(std::vector<std::filesystem::path>{});
    // The native entry defines Args at startup. Model the binding while
    // validating, without needing any of the program's eventual arguments.
    runtime.define("Args", ::mull::Value{});
    runtime.rewrites.optimize = options.optimize;
    if (options.rewrite_rules) {
        // A nonempty bank is needed to override defaults in the native runtime,
        // including when the supplied replacement intentionally has no rules.
        runtime.rewrites.loadRules(options.rewrite_rules->empty() ? "\n" : *options.rewrite_rules);
    }
    const auto graph = runtime.compile(source, options.source_name);
    if (stage == Stage::graph)
        return graph.dump() + '\n';

    const auto program = ::mull::mu3ac::Lowering{}.compile(graph);
    if (stage == Stage::mu3ac)
        return program.dump();

    const auto catalog = dsl::isa::load("amd64", options.isa_directory);
    const auto rules = ::mull::mu3ac::selectionRules(runtime.readSource(options.selection_rules));
    ::mull::mu3ac::Options native;
    native.source = options.source_name;
    native.rewriteRules = runtime.rewrites.rulesSource();
    native.optimize = options.optimize;
    native.printResult = options.print_result;
    return ::mull::mu3ac::X86_64{}.emit(program, catalog, rules, native);
}

} // namespace mlvm::backend::mull
