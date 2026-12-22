#include <postscript/session.hpp>
#include <postscript/output.hpp>
#include <ccamr/ccamr.hpp>
#include "flate.hpp"
#include "session_internal.hpp"
#include "type1_fonts.hpp"
#include <charconv>
#include <cstdint>
#include <limits>
#include <optional>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>

namespace quoinstone::postscript {
namespace {

constexpr ccamr::Limits session_limits(std::size_t instructions) {
    ccamr::Limits limits;
    limits.instructions = instructions;
    return limits;
}

constexpr std::size_t page_queue_limit = ccamr::default_heap_budget;
constexpr std::size_t stdout_limit = 1024 * 1024;
constexpr const char* submission_output_key = "postscript.session.submission_output";
constexpr const char* resource_catalog_key = "postscript.session.resource_catalog";
constexpr std::string_view interrupted = "!0:limitcheck:";

struct SubmissionOutput {
    std::vector<std::string> pages;
    std::size_t page_bytes = 0;
    std::string stdout_bytes;
};

SubmissionOutput& submission_output(ccamr::State& state) {
    const auto* entry = state.find_value(submission_output_key);
    const auto* handle = entry ? entry->as_light_userdata() : nullptr;
    if (!handle) throw std::runtime_error("invalid PostScript output callback");
    auto* const pending = reinterpret_cast<SubmissionOutput**>(static_cast<std::uintptr_t>(*handle));
    if (!*pending) throw std::runtime_error("PostScript output emitted outside a submission");
    return **pending;
}

ccamr::Value enqueue_page(ccamr::State& state, std::span<const ccamr::Value> args,
                          ccamr::Span) {
    const auto* page = args.size() == 1 ? args.front().as_string() : nullptr;
    if (!page) throw std::runtime_error("invalid PostScript page callback");
    auto& output = submission_output(state);
    const std::size_t remaining = page_queue_limit - output.page_bytes;
    if (remaining < sizeof(std::string) || page->size() > remaining - sizeof(std::string))
        return ccamr::Value(false);
    output.pages.push_back(*page);
    output.page_bytes += sizeof(std::string) + page->size();
    return ccamr::Value(true);
}

ccamr::Value capture_stdout(ccamr::State& state, std::span<const ccamr::Value> args,
                            ccamr::Span) {
    const auto* bytes = args.size() == 1 ? args.front().as_string() : nullptr;
    if (!bytes) throw std::runtime_error("invalid PostScript stdout callback");
    auto& captured = submission_output(state).stdout_bytes;
    if (bytes->size() > stdout_limit - captured.size()) return ccamr::Value(false);
    captured.append(*bytes);
    return ccamr::Value(true);
}

void validate_resources(const std::vector<ResourceSource>& resources) {
    constexpr std::size_t max_resources = 256;
    constexpr std::size_t max_name_bytes = 127; // PostScript VM name limit.
    constexpr std::size_t max_resource_bytes = 64 * 1024;
    if (resources.size() > max_resources)
        throw std::invalid_argument("too many PostScript resources");
    std::set<std::pair<std::string_view, std::string_view>> keys;
    for (const auto& resource : resources) {
        if (resource.category.empty() || resource.category.size() > max_name_bytes ||
            resource.category == "Category" || resource.category == "FontType" ||
            resource.name.empty() || resource.name.size() > max_name_bytes ||
            resource.source.empty() || resource.source.size() > max_resource_bytes)
            throw std::invalid_argument("invalid PostScript resource catalog entry");
        if (!keys.emplace(resource.category, resource.name).second)
            throw std::invalid_argument("duplicate PostScript resource catalog entry");
    }
}

ccamr::Value catalog_field(ccamr::State& state, std::span<const ccamr::Value> args, ccamr::Span) {
    const auto* entry = state.find_value(resource_catalog_key);
    const auto* handle = entry ? entry->as_light_userdata() : nullptr;
    const auto* index = args.size() == 2 ? args[0].as_integer() : nullptr;
    const auto* field = args.size() == 2 ? args[1].as_integer() : nullptr;
    if (!handle || !index || !field || *index < 1)
        throw std::runtime_error("invalid PostScript resource catalog callback");
    const auto& resources = *reinterpret_cast<const std::vector<ResourceSource>*>(
        static_cast<std::uintptr_t>(*handle));
    if (static_cast<std::uint64_t>(*index) > resources.size()) return {};
    const auto& resource = resources[static_cast<std::size_t>(*index) - 1];
    switch (*field) {
    case 1: return ccamr::Value(resource.category);
    case 2: return ccamr::Value(resource.name);
    case 3: return ccamr::Value(resource.source);
    default: throw std::runtime_error("invalid PostScript resource catalog field");
    }
}

Result parse_result(std::string_view text) {
    const auto first = text.find(':');
    const auto second = first == text.npos ? text.npos : text.find(':', first + 1);
    if (second == text.npos)
        throw std::runtime_error("malformed PostScript session response");
    Result result;
    const char* end = text.data() + first;
    const auto offset = std::from_chars(text.data(), end, result.offset);
    if (offset.ec != std::errc{} || offset.ptr != end)
        throw std::runtime_error("invalid PostScript session offset");
    result.error = text.substr(first + 1, second - first - 1);
    result.stack = text.substr(second + 1);
    return result;
}

class ActiveSubmission {
public:
    explicit ActiveSubmission(bool& active) : active_(active) {
        if (active_) throw std::logic_error("PostScript session is already evaluating");
        active_ = true;
    }

    ~ActiveSubmission() { active_ = false; }

private:
    bool& active_;
};

class OutputBinding {
public:
    OutputBinding(SubmissionOutput*& slot, SubmissionOutput& output) : slot_(slot) {
        slot_ = &output;
    }
    ~OutputBinding() { slot_ = nullptr; }

private:
    SubmissionOutput*& slot_;
};

struct Runtime {
    SubmissionOutput* pending = nullptr;
    // The budget must outlive the codecs owned by the CCAMR heap.
    detail::FlateBudget flate_budget;
    ccamr::State state;
    ccamr::ExecResult closure;

    Runtime(const Runtime&) = delete;
    Runtime& operator=(const Runtime&) = delete;

    Runtime(const ccamr::Program& program, std::size_t stack_limit, std::size_t execution_step_limit,
            const ccamr::Limits& limits, bool has_page_sink,
            const std::vector<ResourceSource>& resources, const detail::Type1Fonts& type1_fonts) {
        state.set_limits(limits);
        detail::install_flate(state, flate_budget);
        type1_fonts.install(state);
        if (!state.set_global("ps_limit", stack_limit) ||
            !state.set_global("ps_execution_step_limit", execution_step_limit))
            throw std::runtime_error("unable to initialize PostScript session");
        const auto context = static_cast<ccamr::LightUserdata>(
            reinterpret_cast<std::uintptr_t>(&pending));
        if (!state.register_value(submission_output_key, ccamr::Value(context)) ||
            !state.register_function("ps_emit_stdout", &capture_stdout) ||
            (has_page_sink && !state.register_function("ps_emit_page", &enqueue_page)))
            throw std::runtime_error("unable to initialize PostScript output");
        if (!resources.empty()) {
            const auto catalog = static_cast<ccamr::LightUserdata>(
                reinterpret_cast<std::uintptr_t>(&resources));
            if (!state.register_value(resource_catalog_key, ccamr::Value(catalog)) ||
                !state.register_function("ps_resource_catalog", &catalog_field))
                throw std::runtime_error("unable to initialize PostScript resource catalog");
        }

        // The session keeps the compiled program alive across all its resets.
        auto machine = std::make_shared<ccamr::vm_detail::Machine>(state, program, state.limits());
        auto entry = machine->execute_program();
        if (!ccamr::as_function_object(entry))
            throw std::runtime_error("PostScript session bootstrap did not return a function");
        closure = ccamr::ExecResult(std::move(machine), std::move(entry));
    }

    ccamr::Value submit(std::string_view source, SubmissionOutput& output) {
        OutputBinding binding(pending, output);

        // A retained Machine's main instruction counter is cumulative. A fresh
        // coroutine gives each submission its own ceiling on the same heap.
        auto* machine = ccamr::vm_current_machine(state);
        if (!machine) throw std::runtime_error("PostScript session lost its retained machine");
        ccamr::GcRoot thread(machine->heap(), machine->create_coroutine(closure.value(), {}));
        const ccamr::Value input(source);
        auto results = machine->resume_coroutine_results(thread.value(), &input, 1, {});
        if (results.size() != 2 || !results[0].is_boolean())
            throw std::runtime_error("invalid PostScript session response");
        if (!results[0].truthy()) {
            const auto* message = results[1].as_string();
            // CCAMR's coroutine seam turns the categorized error into a
            // Lua string, which can carry a source/line prefix.
            if (message) {
                std::string_view reason(*message);
                const auto prefix = reason.rfind(": ");
                if (prefix != reason.npos) reason.remove_prefix(prefix + 2);
                if (reason == "instruction budget exhausted") return ccamr::Value(interrupted);
            }
            throw std::runtime_error(message ? *message : "PostScript session execution failed");
        }
        const auto status = machine->coroutine_status(thread.value(), {});
        if (!status.as_string() || *status.as_string() != "dead")
            throw std::runtime_error("PostScript session unexpectedly suspended");
        return results[1];
    }
};

} // namespace

struct Session::Impl {
    explicit Impl(SessionOptions options)
        : stack_limit(options.stack_limit), limits(session_limits(options.instruction_limit)),
          execution_step_limit(options.execution_step_limit),
          output(options.output),
          resources(std::move(options.resources)), type1_fonts(std::move(options.type1_fonts)) {
        validate_resources(resources);
        if (limits.instructions == 0 || execution_step_limit == 0 ||
            execution_step_limit > std::numeric_limits<std::int64_t>::max())
            throw std::invalid_argument("invalid PostScript execution budget");
        if (!valid_stack_limit()) return;
        if (options.operators) extensions.emplace(detail::make_session_program(options.operators));
        reset();
    }

    bool valid_stack_limit() const {
        return stack_limit <= std::numeric_limits<std::int64_t>::max();
    }

    void reset() {
        if (valid_stack_limit()) {
            const auto& program = extensions ? *extensions : detail::builtin_session_program();
            runtime = std::make_unique<Runtime>(
                program, stack_limit, execution_step_limit, limits, output != nullptr,
                resources, type1_fonts);
        }
    }

    std::size_t stack_limit;
    ccamr::Limits limits;
    std::size_t execution_step_limit;
    OutputSink* output;
    std::vector<ResourceSource> resources;
    detail::Type1Fonts type1_fonts;
    bool active = false;
    std::optional<ccamr::Program> extensions;
    std::unique_ptr<Runtime> runtime;
};

Session::Session(SessionOptions options) : impl_(std::make_unique<Impl>(std::move(options))) {}
Session::~Session() = default;

Result Session::evaluate(std::string_view source) {
    ActiveSubmission active(impl_->active);
    if (!impl_->valid_stack_limit() || source.size() > impl_->limits.source_bytes)
        return {"", "limitcheck", 0};
    if (!impl_->runtime) impl_->reset();

    SubmissionOutput output;
    Result result;
    try {
        const auto value = impl_->runtime->submit(source, output);
        const auto* text = value.as_string();
        if (!text) throw std::runtime_error("invalid PostScript session response");
        if (*text == interrupted) {
            impl_->runtime.reset();
            result = {"", "limitcheck", 0};
        } else {
            result = parse_result(*text);
        }
    } catch (const ccamr::Error& error) {
        impl_->runtime.reset();
        if (error.category() != ccamr::ErrorCategory::limit) throw;
        result = {"", "limitcheck", 0};
    } catch (...) {
        impl_->runtime.reset();
        throw;
    }

    for (const auto& page : output.pages)
        impl_->output->write_page(decode_recorded_page(page));
    result.stdout_bytes = std::move(output.stdout_bytes);
    return result;
}

void Session::reset() {
    ActiveSubmission active(impl_->active);
    impl_->reset();
}

std::size_t Session::collect_garbage() {
    ActiveSubmission active(impl_->active);
    if (!impl_->runtime) return 0;
    auto* machine = ccamr::vm_current_machine(impl_->runtime->state);
    if (!machine) throw std::runtime_error("PostScript session lost its retained machine");
    auto& heap = machine->heap();
    const auto before = heap.stats().objects_freed;
    heap.collect();
    return heap.stats().objects_freed - before;
}

} // namespace quoinstone::postscript
