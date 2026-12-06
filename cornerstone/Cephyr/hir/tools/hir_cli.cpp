#include <cephyr/diagnostics.hpp>
#include <cephyr/hir/Pipeline.hpp>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#ifndef CEPHYR_HIR_CATALOG_DIR
#define CEPHYR_HIR_CATALOG_DIR "hir"
#endif
#ifndef CEPHYR_HIR_SOURCE_CATALOG_DIR
#define CEPHYR_HIR_SOURCE_CATALOG_DIR CEPHYR_HIR_CATALOG_DIR
#endif

namespace {

std::string find_catalog_directory()
{
    if (const char *explicit_path = std::getenv("CEPHYR_HIR_CATALOG");
        explicit_path && *explicit_path) {
        return explicit_path;
    }
    std::error_code error;
    // Relocatable installs: <prefix>/bin/cephyr-hir and
    // <prefix>/share/cephyr/hir are siblings. Linux exposes the executable
    // path through /proc/self/exe; other platforms fall through to the
    // configured paths.
    const auto executable = std::filesystem::read_symlink("/proc/self/exe", error);
    if (!error && !executable.empty()) {
        const auto installed = executable.parent_path() / ".." / "share" / "cephyr" / "hir";
        if (std::filesystem::is_directory(installed, error))
            return installed.lexically_normal().string();
        error.clear();
    }
    for (const char *candidate : {CEPHYR_HIR_CATALOG_DIR, CEPHYR_HIR_SOURCE_CATALOG_DIR}) {
        if (std::filesystem::is_directory(candidate, error))
            return candidate;
        error.clear();
    }
    return CEPHYR_HIR_CATALOG_DIR;
}

struct Options {
    std::string input;
    std::string output = "-";
    std::string catalog = find_catalog_directory();
    std::string emit = "mir";
    std::string diagnostics_format = "text";
    std::string cache_directory;
    unsigned optimization = 2;
    unsigned window = 0;
    unsigned iterations = 0;
    std::vector<std::string> passes;
    std::vector<std::string> analyses;
    std::vector<std::string> lowerings;
    bool use_cache = true;
    bool cache_explicit = false;
    bool schedule = true;
    bool verify_mir = true;
    bool metrics = false;
    bool help = false;
};

void usage(std::ostream &out)
{
    out << "usage: cephyr-hir [options] INPUT\n"
           "Translate Cephyr HIR to Archon MachineIR v1.\n\n"
           "  --opt=N                    optimisation level 0..3 (default 2)\n"
           "  --pass=ID                  select rewrite pass (repeat or comma separated)\n"
           "  --analyze=ID               select analysis (repeat or comma separated)\n"
           "  --lower=ID                 select lowering stage (repeat or comma separated)\n"
           "  --catalog=DIR              HIR catalog directory\n"
           "  --emit=mir|hir|stats|analysis\n"
           "  -o FILE                    output path; '-' is stdout (default)\n"
           "  --cache / --no-cache       content-addressed memo cache (default on)\n"
           "  --cache-dir=DIR            cache location\n"
           "  --schedule / --no-schedule enable dependency scheduling (default on)\n"
           "  --window=N                 scheduler lookahead window\n"
           "  --iterations=N             rewrite fixpoint bound (default 32)\n"
           "  --verify-mir / --no-verify-mir\n"
           "  --diagnostics=text|json|sarif\n"
           "  --metrics                  emit MAHAK-METRIC lines on stderr\n"
           "  --help\n";
}

bool split_list(const std::string &text, std::vector<std::string> &out)
{
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t comma = text.find(',', start);
        const std::string item = text.substr(start, comma == std::string::npos
                                                        ? std::string::npos
                                                        : comma - start);
        if (!item.empty())
            out.push_back(item);
        if (comma == std::string::npos)
            break;
        start = comma + 1;
    }
    return true;
}

bool parse_number(const std::string &text, unsigned &out)
{
    if (text.empty())
        return false;
    std::size_t consumed = 0;
    try {
        const unsigned long value = std::stoul(text, &consumed);
        if (consumed != text.size())
            return false;
        out = static_cast<unsigned>(value);
        return true;
    } catch (...) {
        return false;
    }
}

bool parse_options(int argc, char **argv, Options &options)
{
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        const auto value_after = [&](std::string_view prefix) -> std::string {
            return argument.substr(prefix.size());
        };
        if (argument == "--help" || argument == "-h") {
            options.help = true;
        } else if (argument.rfind("--opt=", 0) == 0) {
            if (!parse_number(value_after("--opt="), options.optimization))
                return false;
        } else if (argument == "--opt" && i + 1 < argc) {
            if (!parse_number(argv[++i], options.optimization))
                return false;
        } else if (argument.rfind("--pass=", 0) == 0) {
            split_list(value_after("--pass="), options.passes);
        } else if (argument == "--pass" && i + 1 < argc) {
            split_list(argv[++i], options.passes);
        } else if (argument.rfind("--analyze=", 0) == 0) {
            split_list(value_after("--analyze="), options.analyses);
        } else if (argument == "--analyze" && i + 1 < argc) {
            split_list(argv[++i], options.analyses);
        } else if (argument.rfind("--lower=", 0) == 0) {
            split_list(value_after("--lower="), options.lowerings);
        } else if (argument == "--lower" && i + 1 < argc) {
            split_list(argv[++i], options.lowerings);
        } else if (argument.rfind("--catalog=", 0) == 0) {
            options.catalog = value_after("--catalog=");
        } else if (argument == "--catalog" && i + 1 < argc) {
            options.catalog = argv[++i];
        } else if (argument.rfind("--emit=", 0) == 0) {
            options.emit = value_after("--emit=");
        } else if (argument == "--emit" && i + 1 < argc) {
            options.emit = argv[++i];
        } else if (argument == "-o" && i + 1 < argc) {
            options.output = argv[++i];
        } else if (argument.rfind("--cache-dir=", 0) == 0) {
            options.cache_directory = value_after("--cache-dir=");
        } else if (argument == "--cache-dir" && i + 1 < argc) {
            options.cache_directory = argv[++i];
        } else if (argument == "--cache") {
            options.use_cache = true;
            options.cache_explicit = true;
        } else if (argument == "--no-cache") {
            options.use_cache = false;
            options.cache_explicit = true;
        } else if (argument == "--schedule") {
            options.schedule = true;
        } else if (argument == "--no-schedule") {
            options.schedule = false;
        } else if (argument.rfind("--window=", 0) == 0) {
            if (!parse_number(value_after("--window="), options.window))
                return false;
        } else if (argument == "--window" && i + 1 < argc) {
            if (!parse_number(argv[++i], options.window))
                return false;
        } else if (argument.rfind("--iterations=", 0) == 0) {
            if (!parse_number(value_after("--iterations="), options.iterations))
                return false;
        } else if (argument == "--iterations" && i + 1 < argc) {
            if (!parse_number(argv[++i], options.iterations))
                return false;
        } else if (argument.rfind("--diagnostics=", 0) == 0) {
            options.diagnostics_format = value_after("--diagnostics=");
        } else if (argument == "--verify-mir") {
            options.verify_mir = true;
        } else if (argument == "--no-verify-mir") {
            options.verify_mir = false;
        } else if (argument == "--metrics") {
            options.metrics = true;
        } else if (!argument.empty() && argument.front() == '-') {
            std::cerr << "cephyr-hir: unknown option '" << argument << "'\n";
            return false;
        } else if (options.input.empty()) {
            options.input = argument;
        } else {
            std::cerr << "cephyr-hir: unexpected argument '" << argument << "'\n";
            return false;
        }
    }
    if (options.help)
        return true;
    if (options.input.empty()) {
        std::cerr << "cephyr-hir: missing input\n";
        return false;
    }
    if (options.emit != "mir" && options.emit != "hir" && options.emit != "stats" &&
        options.emit != "analysis") {
        std::cerr << "cephyr-hir: unknown --emit value '" << options.emit << "'\n";
        return false;
    }
    if (options.diagnostics_format != "text" && options.diagnostics_format != "json" &&
        options.diagnostics_format != "sarif") {
        std::cerr << "cephyr-hir: unknown --diagnostics value '" << options.diagnostics_format
                  << "'\n";
        return false;
    }
    return true;
}

std::string read_input(const std::string &path)
{
    if (path == "-") {
        std::ostringstream buffer;
        buffer << std::cin.rdbuf();
        return buffer.str();
    }
    std::ifstream input(path, std::ios::binary);
    if (!input)
        return {};
    std::ostringstream buffer;
    buffer << input.rdbuf();
    return buffer.str();
}

void emit_metric(const char *name, const char *unit, unsigned long long value)
{
    std::cerr << "MAHAK-METRIC {\"name\":\"" << name << "\",\"unit\":\"" << unit
              << "\",\"value\":" << value << ",\"source\":\"hir\"}\n";
}

std::string stats_json(const cephyr::hir::PipelineStats &stats, bool cache_hit)
{
    std::ostringstream out;
    out << R"({"version":1,"cache_hit":)" << (cache_hit ? "true" : "false")
        << R"(,"functions":)" << stats.function_count
        << R"(,"blocks":)" << stats.block_count
        << R"(,"instructions":)" << stats.instruction_count
        << R"(,"rewrites":)" << stats.rewrites
        << R"(,"rule_matches":)" << stats.rule_matches
        << R"(,"iterations":)" << stats.iterations
        << R"(,"memo_hits":)" << stats.memo_hits
        << R"(,"memo_misses":)" << stats.memo_misses
        << R"(,"analysis_hits":)" << stats.analysis_hits
        << R"(,"analysis_misses":)" << stats.analysis_misses
        << R"(,"cache_hits":)" << stats.cache_hits
        << R"(,"cache_misses":)" << stats.cache_misses
        << R"(,"cse_eliminated":)" << stats.cse_eliminated
        << R"(,"dce_removed":)" << stats.dce_removed
        << R"(,"block_params_folded":)" << stats.block_params_folded
        << R"(,"branches_simplified":)" << stats.branches_simplified
        << R"(,"scheduled_cycles":)" << stats.scheduled_cycles
        << R"(,"critical_path":)" << stats.critical_path
        << R"(,"peak_live":)" << stats.peak_live
        << R"(,"hir_bytes":)" << stats.hir_bytes
        << R"(,"mir_bytes":)" << stats.mir_bytes
        << R"(,"wall_ns":)" << stats.wall_ns
        << R"(,"catalog":")" << stats.catalog_fingerprint << R"("})";
    return out.str();
}

} // namespace

int main(int argc, char **argv)
{
    Options options;
    if (!parse_options(argc, argv, options)) {
        usage(std::cerr);
        return 2;
    }
    if (options.help) {
        usage(std::cout);
        return 0;
    }

    const std::string source = read_input(options.input);
    if (options.input != "-" && source.empty()) {
        std::cerr << "cephyr-hir: cannot read '" << options.input << "'\n";
        return 2;
    }

    cephyr::hir::PipelineOptions pipeline;
    pipeline.catalog_directory = options.catalog;
    pipeline.optimization = options.optimization;
    pipeline.passes = options.passes;
    pipeline.analyses = options.analyses;
    pipeline.lowerings = options.lowerings;
    pipeline.schedule_enabled = options.schedule;
    pipeline.verify_mir = options.verify_mir;
    pipeline.use_cache = options.use_cache;
    pipeline.cache_directory = options.cache_directory;
    if (options.window != 0)
        pipeline.schedule.window = options.window;
    if (options.iterations != 0)
        pipeline.max_iterations = options.iterations;
    // Cache stores the lowered MIR; for HIR/analysis output always run the
    // pipeline so the requested representation is fresh.
    if (options.emit == "hir" || options.emit == "analysis" || options.emit == "stats")
        pipeline.use_cache = false;
    else if (!options.cache_explicit)
        pipeline.use_cache = options.use_cache;

    cephyr::Diagnostics diagnostics;
    cephyr::hir::PipelineResult result =
        cephyr::hir::run_pipeline(source, options.input, pipeline, diagnostics);

    if (diagnostics.failed()) {
        if (options.diagnostics_format == "json")
            diagnostics.render_json(std::cerr);
        else
            diagnostics.render(std::cerr, options.diagnostics_format == "sarif");
        if (options.diagnostics_format != "text")
            std::cerr << '\n';
        if (options.metrics) {
            emit_metric("hir_status", "bool", 0);
            emit_metric("hir_errors", "count", diagnostics.error_count());
        }
        return 1;
    }

    std::string output;
    if (options.emit == "mir")
        output = result.mir;
    else if (options.emit == "hir")
        output = result.canonical_hir;
    else if (options.emit == "analysis")
        output = result.analysis_json;
    else
        output = stats_json(result.stats, result.cache_hit);

    if (options.output == "-") {
        std::cout << output;
        if (!output.empty() && output.back() != '\n')
            std::cout << '\n';
    } else {
        std::ofstream file(options.output, std::ios::binary | std::ios::trunc);
        if (!file) {
            std::cerr << "cephyr-hir: cannot write '" << options.output << "'\n";
            return 2;
        }
        file << output;
        if (!file) {
            std::cerr << "cephyr-hir: write failed for '" << options.output << "'\n";
            return 2;
        }
    }

    if (options.metrics) {
        emit_metric("wall_ns", "ns", result.stats.wall_ns);
        emit_metric("hir_bytes", "bytes", result.stats.hir_bytes);
        emit_metric("mir_bytes", "bytes", result.stats.mir_bytes);
        emit_metric("rewrites", "count", result.stats.rewrites);
        emit_metric("memo_hits", "count", result.stats.memo_hits);
        emit_metric("memo_misses", "count", result.stats.memo_misses);
        emit_metric("analysis_hits", "count", result.stats.analysis_hits);
        emit_metric("analysis_misses", "count", result.stats.analysis_misses);
        emit_metric("cache_hit", "bool", result.cache_hit ? 1 : 0);
        emit_metric("scheduled_cycles", "cycles", result.stats.scheduled_cycles);
        emit_metric("peak_live", "values", result.stats.peak_live);
        emit_metric("hir_status", "bool", 1);
    }
    return 0;
}
