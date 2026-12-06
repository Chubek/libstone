#include <cephyr/hir/Pipeline.hpp>

#include <cephyr/hir/Verify.hpp>

#ifdef CEPHYR_HIR_HAVE_MIR_VERIFY
#include <Backend.h>
extern "C" ArchonBackendStatus cephyr_verify_mir(const char *text, size_t size,
                                                 ArchonBackendDiagnostic *diagnostic);
#endif

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace cephyr::hir {
namespace {

constexpr std::string_view cache_magic = "HIR-CACHE 1";

std::uint64_t mix64(std::uint64_t hash, std::uint64_t value)
{
    hash ^= value + 0x9e3779b97f4a7c15ull + (hash << 6) + (hash >> 2);
    return hash;
}

std::string env_string(const char *name)
{
    const char *value = std::getenv(name);
    return value ? std::string(value) : std::string();
}

std::uint64_t pipeline_key(std::string_view source, const PipelineOptions &options,
                           std::string_view catalog_fingerprint)
{
    std::uint64_t key = hash_bytes("cephyr-hir-pipeline-v2");
    key = mix64(key, hash_bytes(source));
    key = mix64(key, options.optimization);
    key = mix64(key, options.schedule_enabled ? 1 : 0);
    key = mix64(key, options.schedule.window);
    key = mix64(key, options.enable_cse ? 1 : 0);
    key = mix64(key, options.enable_dce ? 1 : 0);
    key = mix64(key, options.enable_block_params ? 1 : 0);
    key = mix64(key, options.enable_branches ? 1 : 0);
    key = mix64(key, options.max_iterations);
    key = mix64(key, hash_bytes(catalog_fingerprint));
    for (const auto &pass : options.passes)
        key = mix64(key, hash_bytes(pass));
    for (const auto &analysis : options.analyses)
        key = mix64(key, hash_bytes(analysis));
    return key;
}

std::string cache_path(const std::string &directory, std::uint64_t key)
{
    std::ostringstream name;
    name << std::hex << key << ".hircache";
    return (std::filesystem::path(directory) / name.str()).string();
}

bool read_cache(const std::string &path, std::string &mir)
{
    std::ifstream input(path, std::ios::binary);
    if (!input)
        return false;
    std::string line;
    if (!std::getline(input, line) || line != cache_magic)
        return false;
    std::ostringstream buffer;
    buffer << input.rdbuf();
    mir = buffer.str();
    return mir.rfind("archon-mir 1\n", 0) == 0;
}

bool write_cache(const std::string &path, std::string_view mir)
{
    std::error_code error;
    std::filesystem::create_directories(std::filesystem::path(path).parent_path(), error);
    if (error)
        return false;
    const std::string temporary = path + ".tmp";
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output)
            return false;
        output << cache_magic << '\n' << mir;
        if (!output)
            return false;
    }
    std::filesystem::rename(temporary, path, error);
    if (error) {
        std::filesystem::remove(path, error);
        error.clear();
        std::filesystem::rename(temporary, path, error);
    }
    return !error;
}


// Rewrites leave dead values in the value table. MachineIR requires every value
// ID to have exactly one definition, so compact the table and remap every
// reference before scheduling and lowering. Function parameters stay first.
void compact_values(Function &function)
{
    std::vector<bool> defined(function.values.size(), false);
    for (const unsigned parameter : function.params)
        defined[parameter] = true;
    for (const auto &block : function.blocks) {
        for (const unsigned parameter : block.params)
            defined[parameter] = true;
        for (const auto &inst : block.insts) {
            if (inst.has_result)
                defined[inst.result] = true;
        }
    }
    std::vector<unsigned> order;
    order.reserve(function.values.size());
    for (const unsigned parameter : function.params)
        order.push_back(parameter);
    for (unsigned value = 0; value < function.values.size(); ++value) {
        if (!defined[value])
            continue;
        if (std::find(function.params.begin(), function.params.end(), value) !=
            function.params.end())
            continue;
        order.push_back(value);
    }
    std::vector<unsigned> remap(function.values.size(), static_cast<unsigned>(-1));
    std::vector<Value> values;
    values.reserve(order.size());
    for (unsigned i = 0; i < order.size(); ++i) {
        remap[order[i]] = i;
        values.push_back(std::move(function.values[order[i]]));
    }
    for (auto &parameter : function.params)
        parameter = remap[parameter];
    for (auto &block : function.blocks) {
        for (auto &parameter : block.params)
            parameter = remap[parameter];
        for (auto &inst : block.insts) {
            if (inst.has_result)
                inst.result = remap[inst.result];
            for (auto &arg : inst.args)
                arg = remap[arg];
        }
        auto &term = block.terminator;
        if (term.value < remap.size() && remap[term.value] != static_cast<unsigned>(-1))
            term.value = remap[term.value];
        for (auto &arg : term.args) {
            if (arg < remap.size() && remap[arg] != static_cast<unsigned>(-1))
                arg = remap[arg];
        }
        for (auto &arg : term.false_args) {
            if (arg < remap.size() && remap[arg] != static_cast<unsigned>(-1))
                arg = remap[arg];
        }
    }
    function.values = std::move(values);
}

void remove_unreachable(Function &function)
{
    const std::size_t count = function.blocks.size();
    if (count == 0)
        return;
    std::vector<std::vector<unsigned>> successors(count);
    for (unsigned i = 0; i < count; ++i) {
        const auto &term = function.blocks[i].terminator;
        const auto add = [&](std::string_view name) {
            if (const auto target = function.block_of(name))
                successors[i].push_back(*target);
        };
        if (term.kind == Terminator::Kind::Br)
            add(term.target);
        else if (term.kind == Terminator::Kind::CBr) {
            add(term.target);
            add(term.false_target);
        }
    }
    std::vector<bool> reachable(count, false);
    std::vector<unsigned> worklist{0};
    reachable[0] = true;
    while (!worklist.empty()) {
        const unsigned block = worklist.back();
        worklist.pop_back();
        for (const unsigned successor : successors[block]) {
            if (!reachable[successor]) {
                reachable[successor] = true;
                worklist.push_back(successor);
            }
        }
    }
    std::vector<unsigned> remap(count, static_cast<unsigned>(-1));
    std::vector<Block> kept;
    for (unsigned i = 0; i < count; ++i) {
        if (!reachable[i])
            continue;
        remap[i] = static_cast<unsigned>(kept.size());
        kept.push_back(std::move(function.blocks[i]));
    }
    function.blocks = std::move(kept);
    function.block_index.clear();
    for (unsigned i = 0; i < function.blocks.size(); ++i)
        function.block_index[function.blocks[i].name] = i;
    for (auto &value : function.values) {
        if (value.block < remap.size() && remap[value.block] != static_cast<unsigned>(-1))
            value.block = remap[value.block];
    }
}

std::string analysis_json(const Module &module, const std::vector<std::pair<std::string, Facts>> &facts)
{
    std::ostringstream out;
    out << R"({"version":1,"functions":[)";
    bool first = true;
    for (std::size_t f = 0; f < module.functions.size() && f < facts.size(); ++f) {
        if (!first)
            out << ',';
        first = false;
        const auto &function = module.functions[f];
        const auto &entry = facts[f];
        out << R"({"name":")" << function.name << R"(","blocks":)" << function.blocks.size()
            << R"(,"instructions":)" << entry.second.instruction_count
            << R"(,"memory_operations":)" << entry.second.memory_operations
            << R"(,"max_live":)" << entry.second.max_live << R"(,"loop_headers":[)";
        for (std::size_t i = 0; i < entry.second.loop_headers.size(); ++i) {
            if (i)
                out << ',';
            out << entry.second.loop_headers[i];
        }
        out << R"(],"constants":[)";
        bool first_constant = true;
        for (std::size_t value = 0; value < entry.second.constants.size(); ++value) {
            if (!entry.second.constants[value])
                continue;
            if (!first_constant)
                out << ',';
            first_constant = false;
            out << R"({"value":)" << value << R"(,"bits":)" << *entry.second.constants[value] << '}';
        }
        out << "]}";
    }
    out << "]}";
    return out.str();
}

} // namespace

std::string default_cache_directory()
{
    if (const std::string explicit_path = env_string("CEPHYR_HIR_CACHE"); !explicit_path.empty())
        return explicit_path;
    if (const std::string xdg = env_string("XDG_CACHE_HOME"); !xdg.empty())
        return (std::filesystem::path(xdg) / "cephyr" / "hir").string();
    if (const std::string home = env_string("HOME"); !home.empty())
        return (std::filesystem::path(home) / ".cache" / "cephyr" / "hir").string();
    return "/tmp/cephyr-hir";
}

PipelineResult run_pipeline(std::string_view source, std::string_view filename,
                            const PipelineOptions &options, cephyr::Diagnostics &diagnostics)
{
    const auto start = std::chrono::steady_clock::now();
    PipelineResult result;

    ParseResult parsed = parse_module(source);
    if (!parsed.ok) {
        for (const auto &error : parsed.errors)
            diagnostics.error(error.code, error.message,
                              Location{std::string(filename), error.line, error.column});
        return result;
    }
    Module &module = parsed.module;
    result.stats.hir_bytes = static_cast<unsigned>(source.size());

    if (!verify_module(module, diagnostics, std::string(filename))) {
        result.canonical_hir = print_module(module);
        return result;
    }
    for (auto &function : module.functions)
        remove_unreachable(function);
    if (!verify_module(module, diagnostics, std::string(filename)))
        return result;
    Catalog catalog;
    if (!load_catalog(options.catalog_directory, catalog, diagnostics))
        return result;
    result.stats.catalog_fingerprint = catalog_fingerprint(catalog);

    PipelineOptions effective = options;
    if (const auto *schedule_stage = catalog.find_lowering("schedule")) {
        effective.schedule = schedule_stage->schedule;
    } else {
        for (const auto &lowering : catalog.lowerings) {
            if (lowering.kind == "Schedule") {
                effective.schedule = lowering.schedule;
                break;
            }
        }
    }
    effective.schedule.enabled = options.schedule_enabled;

    const std::uint64_t key = pipeline_key(source, effective, result.stats.catalog_fingerprint);
    const std::string cache_dir =
        effective.cache_directory.empty() ? default_cache_directory() : effective.cache_directory;
    const std::string cache_file = cache_path(cache_dir, key);
    if (effective.use_cache) {
        std::string cached;
        if (read_cache(cache_file, cached)) {
            result.ok = true;
            result.cache_hit = true;
            result.mir = std::move(cached);
            result.stats.mir_bytes = static_cast<unsigned>(result.mir.size());
            result.stats.cache_hits = 1;
            result.stats.function_count = static_cast<unsigned>(module.functions.size());
            result.stats.wall_ns = static_cast<unsigned long long>(
                std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now() - start)
                    .count());
            result.canonical_hir = print_module(module);
            return result;
        }
        result.stats.cache_misses = 1;
    }

    // Resolve requested analyses. An empty list means every declared analysis.
    AnalysisOptions analysis_options;
    if (effective.analyses.empty()) {
        for (const auto &analysis : catalog.analyses)
            analysis_options.enabled.push_back(analysis.kind);
        analysis_options.all = false;
    } else {
        for (const auto &id : effective.analyses) {
            const auto *analysis = catalog.find_analysis(id);
            if (!analysis) {
                diagnostics.error("hir.pipeline.unknown-analysis",
                                  "unknown analysis '" + id + "'",
                                  Location{std::string(filename), 0, 0});
                return result;
            }
            analysis_options.enabled.push_back(analysis->kind);
        }
        analysis_options.all = false;
    }
    result.stats.analysis_count = static_cast<unsigned>(analysis_options.enabled.size());

    // Requested rewrite passes. An empty list selects every pass at or below the
    // requested optimisation level.
    std::vector<const RewritePass *> selected;
    if (effective.passes.empty()) {
        selected = select_passes(catalog, effective.optimization, {});
    } else {
        for (const auto &id : effective.passes) {
            const auto *pass = catalog.find_pass(id);
            if (!pass) {
                diagnostics.error("hir.pipeline.unknown-pass", "unknown rewrite pass '" + id + "'",
                                  Location{std::string(filename), 0, 0});
                return result;
            }
            selected.push_back(pass);
        }
    }

    // Analysis memoisation is keyed by the structural function hash. The
    // function changes during rewriting, so a new hash is a new entry and a
    // stale fact set can never be reused.
    std::unordered_map<std::uint64_t, Facts> analysis_memo;
    const auto analyse = [&](Function &function) -> Facts {
        const std::uint64_t hash = hash_function(function);
        const auto found = analysis_memo.find(hash);
        if (found != analysis_memo.end()) {
            ++result.stats.analysis_hits;
            return found->second;
        }
        ++result.stats.analysis_misses;
        cephyr::Diagnostics scratch;
        const FunctionShape shape = verify_function(function, scratch, std::string(filename), &module);
        Facts facts = analyze_function(function, shape, analysis_options);
        analysis_memo.emplace(hash, facts);
        return facts;
    };

    RewriteOptions rewrite_options;
    rewrite_options.max_iterations = effective.max_iterations;
    rewrite_options.enable_cse = effective.enable_cse;
    rewrite_options.enable_dce = effective.enable_dce;
    rewrite_options.enable_block_params = effective.enable_block_params;
    rewrite_options.enable_branches = effective.enable_branches;
    // -O0 means no optimisation, including the cleanup passes that otherwise
    // run even when no rewrite pass is selected. An explicit --pass list keeps
    // cleanup enabled because the caller asked for a transformation.
    if (effective.optimization == 0 && effective.passes.empty()) {
        rewrite_options.enable_cse = false;
        rewrite_options.enable_dce = false;
        rewrite_options.enable_block_params = false;
        rewrite_options.enable_branches = false;
    }

    for (auto &function : module.functions) {
        RewriteStats stats;
        if (!rewrite_function(function, selected, analysis_options, rewrite_options, stats,
                              diagnostics, std::string(filename), &module)) {
            result.canonical_hir = print_module(module);
            return result;
        }
        result.stats.rewrites += stats.rewrites;
        result.stats.rule_matches += stats.rule_matches;
        result.stats.iterations += stats.iterations;
        result.stats.memo_hits += stats.memo_hits;
        result.stats.memo_misses += stats.memo_misses;
        result.stats.cse_eliminated += stats.cse_eliminated;
        result.stats.dce_removed += stats.dce_removed;
        result.stats.block_params_folded += stats.block_params_folded;
        result.stats.branches_simplified += stats.branches_simplified;
    }

    for (auto &function : module.functions)
        compact_values(function);
    if (!verify_module(module, diagnostics, std::string(filename))) {
        result.canonical_hir = print_module(module);
        return result;
    }
    // Final analyses and scheduling.
    for (auto &function : module.functions)
        (void)analyse(function);

    for (auto &function : module.functions) {
        cephyr::Diagnostics scratch;
        const FunctionShape shape = verify_function(function, scratch, std::string(filename), &module);
        const Facts facts = analyze_function(function, shape, analysis_options);
        result.stats.peak_live = std::max(result.stats.peak_live, facts.max_live);
        for (const auto &block : function.blocks) {
            ++result.stats.block_count;
            result.stats.instruction_count += static_cast<unsigned>(block.insts.size());
        }
        ScheduleResult schedule;
        if (!schedule_function(function, facts, effective.schedule, schedule, diagnostics,
                               std::string(filename))) {
            result.canonical_hir = print_module(module);
            return result;
        }
        result.stats.scheduled_cycles += schedule.estimated_cycles;
        result.stats.critical_path = std::max(result.stats.critical_path, schedule.critical_path);
    }
    result.stats.function_count = static_cast<unsigned>(module.functions.size());

    LowerResult lowered;
    if (!lower_to_mir(module, lowered, diagnostics, std::string(filename)))
        return result;
    result.mir = std::move(lowered.mir);
    result.stats.mir_bytes = lowered.mir_bytes;

#ifdef CEPHYR_HIR_HAVE_MIR_VERIFY
    if (effective.verify_mir && !result.mir.empty()) {
        ArchonBackendDiagnostic diagnostic{};
        const ArchonBackendStatus status =
            cephyr_verify_mir(result.mir.data(), result.mir.size(), &diagnostic);
        if (status != ARCHON_BACKEND_OK) {
            diagnostics.error("hir.lower.mir-verification",
                              "generated MachineIR failed verification: " +
                                  std::string(diagnostic.message),
                              Location{std::string(filename), 0, 0});
            return result;
        }
    }
#endif

    // Final analysis document for --emit=analysis.
    std::vector<std::pair<std::string, Facts>> final_facts;
    for (auto &function : module.functions)
        final_facts.emplace_back(function.name, analyse(function));
    result.analysis_json = analysis_json(module, final_facts);
    result.canonical_hir = print_module(module);
    result.ok = true;

    if (effective.use_cache)
        (void)write_cache(cache_file, result.mir);

    result.stats.wall_ns = static_cast<unsigned long long>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start)
            .count());
    return result;
}

} // namespace cephyr::hir
