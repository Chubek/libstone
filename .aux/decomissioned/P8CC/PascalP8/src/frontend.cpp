#include <pascalp8/compiler.hpp>
#include <p8code/compiler.hpp>

#include "analysis.hpp"
#include "lowering.hpp"
#include "rewrite.hpp"
#include "syntax.hpp"

#include <shiba30_diag.h>
#include <shiba30_policy.h>
#include <shiba30_repair.h>
#include <shiba30_semantic.h>

#include <algorithm>
#include <exception>
#include <memory>
#include <sstream>

namespace pascalp8 {
namespace {

constexpr auto flow_stage = "wetstone-analysis";
constexpr auto emission_stage = "emit-p8code";
enum class FrontendGoal { lint, object };
constexpr std::size_t source_limit = 1024 * 1024;
using Context = std::unique_ptr<sh_context, decltype(&sh_free)>;

struct Pipeline {
    std::optional<p8ir::Module> ir;
    std::optional<p8code::Module> lowered;
    bool rewrite = false;
    detail::InstructionLocations locations;
    std::exception_ptr unexpected;
    Context context{sh_new(), sh_free};
};

int fail(sh_context* ctx, const char* code, const char* message,
         std::size_t begin = Diagnostic::no_offset, std::size_t end = Diagnostic::no_offset) {
    sh_diag_report(ctx, code, message, begin != Diagnostic::no_offset,
                   begin, end, nullptr, 0);
    return sh_fail(ctx, message);
}

sh_semantic_state bind_and_verify(sh_context* ctx, void* user) {
    auto& pipeline = *static_cast<Pipeline*>(user);
    try {
        pipeline.ir = detail::lower(ctx);
        pipeline.lowered = pipeline.ir->preview(pipeline.locations);
    } catch (const Diagnostic& diagnostic) {
        fail(ctx, "pascalp8.semantic", diagnostic.message.c_str(), diagnostic.begin, diagnostic.end);
        return SH_SEMANTIC_INVALID;
    } catch (const p8code::Error& error) {
        fail(ctx, "pascalp8.semantic", error.what());
        return SH_SEMANTIC_INVALID;
    } catch (...) {
        pipeline.unexpected = std::current_exception();
        return SH_SEMANTIC_INVALID;
    }

    try {
        p8code::verify(*pipeline.lowered);
        return SH_SEMANTIC_CHECKED;
    } catch (const p8code::Error& error) {
        const auto message = std::string("P8Code verification: ") + error.what();
        std::istringstream input(error.what());
        std::string function, block, instruction;
        p8code::Id f, b, i;
        const auto& locations = pipeline.locations;
        if (input >> function >> f >> block >> b >> instruction >> i &&
            function == "function" && block == "block" && instruction == "instruction") {
            if (const auto location = locations.find({f, b, i}); location != locations.end()) {
                fail(ctx, "pascalp8.verifier", message.c_str(),
                     location->second.begin, location->second.end);
                return SH_SEMANTIC_INVALID;
            }
        }
        fail(ctx, "pascalp8.verifier", message.c_str());
    } catch (...) {
        pipeline.unexpected = std::current_exception();
    }
    return SH_SEMANTIC_INVALID;
}

int analyze_flow(sh_context* ctx, void* user) {
    auto& pipeline = *static_cast<Pipeline*>(user);
    try {
        pipeline.ir->analyze();
        detail::analyze(ctx, pipeline.lowered.value(), pipeline.locations);
        return !sh_diag_has_errors(ctx);
    } catch (...) {
        pipeline.unexpected = std::current_exception();
        return sh_fail(ctx, "Pascal-P8 flow analysis failed");
    }
}

int emit_object(sh_context* ctx, void* user) {
    auto& pipeline = *static_cast<Pipeline*>(user);
    try {
        if (pipeline.rewrite)
            pipeline.lowered = std::move(*pipeline.ir).emit(pipeline.locations);
        auto bytes = p8code::compile_object(pipeline.lowered.value());
        return sh_pipeline_write(ctx, bytes.data(), bytes.size());
    } catch (const p8code::Error& error) {
        return fail(ctx, "pascalp8.object", error.what());
    } catch (...) {
        pipeline.unexpected = std::current_exception();
        return sh_fail(ctx, "Pascal-P8 object emission failed");
    }
}

int append(void* output, const void* data, std::size_t size) {
    try {
        static_cast<std::string*>(output)->append(static_cast<const char*>(data), size);
        return 1;
    } catch (...) {
        return 0;
    }
}

FrontendResult run_frontend(Pipeline& pipeline, std::string_view source, const CompileOptions& options,
                            FrontendGoal goal) {
    auto* ctx = pipeline.context.get();
    const auto& filename = options.filename;
    pipeline.rewrite = options.rewrite;
    if (!ctx) throw std::bad_alloc();
    auto policy = sh_restricted_policy();
    policy.input_bytes = source_limit;
    const sh_diag_descriptor descriptors[] = {
        {"pascalp8.semantic", "Pascal-P8 semantic error", "semantic", nullptr, SH_DIAG_ERROR},
        {"pascalp8.verifier", "Invalid typed P8Code", "verification", nullptr, SH_DIAG_ERROR},
        {"pascalp8.object", "P8Code object emission failed", "emission", nullptr, SH_DIAG_ERROR},
        {"pascalp8.frontend", "Pascal-P8 frontend error", "frontend", nullptr, SH_DIAG_ERROR},
    };
    auto check = [ctx](int status) {
        if (!status) throw p8code::Error(std::string("Shiba30 setup: ") + sh_error(ctx));
    };
    check(sh_set_policy(ctx, &policy));
    for (const auto& descriptor : descriptors) check(sh_diag_register(ctx, &descriptor));
    detail::register_diagnostics(ctx);
    check(detail::install_syntax(ctx));
    if (options.rewrite) check(detail::install_rewrites(ctx));
    check(sh_set_language(ctx, detail::syntax_language));
    check(sh_semantic_register(ctx, detail::syntax_language, bind_and_verify, &pipeline));
    check(sh_semantic_select(ctx, detail::syntax_language));
    const sh_pipeline_stage flow{flow_stage, SH_ARTIFACT_ANALYZED, analyze_flow, &pipeline};
    check(sh_pipeline_add_stage(ctx, &flow));
    check(sh_pipeline_place(ctx, "analyze", flow_stage, 1));
    const auto* handoff_stage = goal == FrontendGoal::object ? emission_stage : flow_stage;
    if (goal == FrontendGoal::object) {
        const sh_pipeline_stage emission{emission_stage, SH_ARTIFACT_TRANSFORMED, emit_object, &pipeline};
        check(sh_pipeline_add_stage(ctx, &emission));
        check(sh_pipeline_place(ctx, "transform", emission_stage, 1));
    }
    check(sh_pipeline_relinquish_after(ctx, handoff_stage, nullptr, nullptr));

    const sh_options shiba_options{"ast", "json", "memory", "", 1, 0, 1, 1};
    const bool success = sh_compile(ctx, source.empty() ? "" : source.data(),
                                    source.size(), filename.c_str(), &shiba_options);
    if (pipeline.unexpected) std::rethrow_exception(pipeline.unexpected);
    if (!success && !sh_diag_has_errors(ctx))
        sh_diag_report(ctx, "pascalp8.frontend", sh_error(ctx), 0, 0, 0, nullptr, 0);

    FrontendResult result;
    for (std::size_t i = 0; i < sh_pipeline_trace_count(ctx); ++i) {
        sh_stage_record stage{};
        if (sh_pipeline_trace_at(ctx, i, &stage)) result.stages.emplace_back(stage.name);
    }
    for (std::size_t i = 0; i < sh_diag_count(ctx); ++i) {
        sh_diag_record record{};
        if (!sh_diag_at(ctx, i, &record)) continue;
        Report report{record.code, record.message, record.file ? record.file : filename,
                      static_cast<Severity>(record.severity), record.line, record.byte_column,
                      record.has_span ? record.begin : Diagnostic::no_offset,
                      record.has_span ? record.end : Diagnostic::no_offset, {}};
        if (!sh_diag_render(ctx, i, SH_DIAG_JSON, append, &report.json)) report.json.clear();
        result.diagnostics.push_back(std::move(report));
    }
    if (success) {
        const auto* handoff = sh_pipeline_relinquished(ctx);
        p8code::require(pipeline.lowered && handoff && std::string_view(handoff) == handoff_stage,
                        "Shiba30 finished without handing off Pascal-P8");
        if (goal == FrontendGoal::object) {
            std::size_t size = 0;
            const auto* bytes = static_cast<const std::uint8_t*>(sh_pipeline_payload(ctx, emission_stage, &size));
            p8code::require(bytes && size, "Shiba30 finished without emitting P8Code");
            result.object.assign(bytes, bytes + size);
        }
        result.module = std::move(pipeline.lowered);
    }
    return result;
}

std::optional<FrontendResult> repair(sh_context* ctx, const CompileOptions& options, FrontendGoal goal) {
    // At most eight diagnostic searches and four independent compiler replays.
    constexpr sh_repair_limits limits{4, 0};
    const auto count = sh_diag_count(ctx);
    if (count > 8) return std::nullopt;
    std::optional<FrontendResult> accepted;
    std::vector<std::string> tried;
    for (std::size_t i = 0; i < count; ++i) {
        sh_diag_record report{};
        if (!sh_diag_at(ctx, i, &report) || report.severity < SH_DIAG_ERROR) continue;
        sh_repair_summary summary{};
        if (!sh_repair_generate(ctx, i, &limits, &summary)) continue;
        if (summary.candidate_limit_reached || summary.provider_issues) return std::nullopt;
        for (std::size_t j = 0; j < sh_repair_count(ctx); ++j) {
            sh_repair_view candidate{};
            if (!sh_repair_get(ctx, j, &candidate) ||
                candidate.applicability != SH_REPAIR_MACHINE_APPLICABLE) continue;
            std::size_t size = 0;
            const char* preview = sh_repair_preview(ctx, j, &size);
            if (!preview || size > source_limit) continue;
            std::string source(preview, size);
            if (std::find(tried.begin(), tried.end(), source) != tried.end()) continue;
            if (tried.size() == limits.max_candidates) return std::nullopt;
            tried.push_back(source);
            Pipeline fresh;
            auto result = run_frontend(fresh, source, options, goal);
            if (!result.module) continue;
            if (accepted) return std::nullopt;
            result.repaired_source = std::move(source);
            accepted = std::move(result);
        }
    }
    return accepted;
}

[[noreturn]] void reject(const FrontendResult& result) {
    for (const auto& report : result.diagnostics) {
        if (report.severity >= Severity::error)
            throw Diagnostic(report.line ? report.line : 1, report.column ? report.column : 1,
                             report.message, report.begin, report.end);
    }
    throw p8code::Error("Pascal-P8 translation failed");
}

FrontendResult run(std::string_view source, const CompileOptions& options, FrontendGoal goal) {
    p8code::require(!options.filename.empty() && options.filename.find('\0') == std::string::npos,
                    "invalid Pascal-P8 source filename");
    Pipeline pipeline;
    auto result = run_frontend(pipeline, source, options, goal);
    if (!result.module && options.repair) {
        if (auto fixed = repair(pipeline.context.get(), options, goal)) {
            fixed->original_diagnostics = std::move(result.diagnostics);
            return std::move(*fixed);
        }
    }
    return result;
}

} // namespace

FrontendResult translate(std::string_view source, const CompileOptions& options) {
    return run(source, options, FrontendGoal::object);
}

FrontendResult lint(std::string_view source, const CompileOptions& options) {
    return run(source, options, FrontendGoal::lint);
}

p8code::Module compile(std::string_view source) {
    auto result = translate(source);
    if (!result.module) reject(result);
    return std::move(*result.module);
}

p8code::Bytes compile_object(std::string_view source) {
    auto result = translate(source);
    if (!result.module) reject(result);
    return std::move(result.object);
}

} // namespace pascalp8
