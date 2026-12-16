#include <postscript/session.hpp>
#include <postscript/output.hpp>
#include <ccamr/ccamr.hpp>
#include "session_internal.hpp"
#include <charconv>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <vector>

namespace quoinstone::postscript {
namespace {

constexpr ccamr::Limits session_limits() {
    ccamr::Limits limits;
    limits.instructions = 1000000;
    return limits;
}

constexpr std::size_t page_queue_limit = ccamr::default_heap_budget;
constexpr const char* page_queue_key = "postscript.session.page_queue";
constexpr std::string_view interrupted = "!0:limitcheck:";

struct PageQueue {
    std::vector<std::string> pages;
    std::size_t bytes = 0;
};

ccamr::Value enqueue_page(ccamr::State& state, std::span<const ccamr::Value> args,
                          ccamr::Span) {
    const auto* entry = state.find_value(page_queue_key);
    const auto* handle = entry ? entry->as_light_userdata() : nullptr;
    const auto* page = args.size() == 1 ? args.front().as_string() : nullptr;
    if (!handle || !page)
        throw std::runtime_error("invalid PostScript page callback");

    auto* const pending = reinterpret_cast<PageQueue**>(static_cast<std::uintptr_t>(*handle));
    if (!*pending) throw std::runtime_error("PostScript page emitted outside a submission");
    auto& queue = **pending;
    const std::size_t remaining = page_queue_limit - queue.bytes;
    if (remaining < sizeof(std::string) || page->size() > remaining - sizeof(std::string))
        return ccamr::Value(false);
    queue.pages.push_back(*page);
    queue.bytes += sizeof(std::string) + page->size();
    return ccamr::Value(true);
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

class PageQueueBinding {
public:
    PageQueueBinding(PageQueue*& slot, PageQueue* queue) : slot_(slot) { slot_ = queue; }
    ~PageQueueBinding() { slot_ = nullptr; }

private:
    PageQueue*& slot_;
};

struct Runtime {
    PageQueue* pending = nullptr;
    ccamr::State state;
    ccamr::ExecResult closure;

    Runtime(const Runtime&) = delete;
    Runtime& operator=(const Runtime&) = delete;

    Runtime(const ccamr::Program& program, std::size_t stack_limit, bool has_output) {
        state.set_limits(session_limits());
        if (!state.set_global("ps_limit", stack_limit))
            throw std::runtime_error("unable to initialize PostScript session");
        if (has_output) {
            const auto context = static_cast<ccamr::LightUserdata>(
                reinterpret_cast<std::uintptr_t>(&pending));
            if (!state.register_value(page_queue_key, ccamr::Value(context)) ||
                !state.register_function("ps_emit_page", &enqueue_page))
                throw std::runtime_error("unable to initialize PostScript output");
        }

        // The session keeps the compiled program alive across all its resets.
        auto machine = std::make_shared<ccamr::vm_detail::Machine>(state, program, state.limits());
        auto entry = machine->execute_program();
        if (!ccamr::as_function_object(entry))
            throw std::runtime_error("PostScript session bootstrap did not return a function");
        closure = ccamr::ExecResult(std::move(machine), std::move(entry));
    }

    ccamr::Value submit(std::string_view source, PageQueue* pages) {
        PageQueueBinding binding(pending, pages);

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
        : stack_limit(options.stack_limit), output(options.output) {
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
            runtime = std::make_unique<Runtime>(program, stack_limit, output != nullptr);
        }
    }

    std::size_t stack_limit;
    OutputSink* output;
    bool active = false;
    std::optional<ccamr::Program> extensions;
    std::unique_ptr<Runtime> runtime;
};

Session::Session(SessionOptions options) : impl_(std::make_unique<Impl>(options)) {}
Session::~Session() = default;

Result Session::evaluate(std::string_view source) {
    ActiveSubmission active(impl_->active);
    if (!impl_->valid_stack_limit() || source.size() > session_limits().source_bytes)
        return {"", "limitcheck", 0};
    if (!impl_->runtime) impl_->reset();

    PageQueue pages;
    Result result;
    try {
        const auto value = impl_->runtime->submit(source, impl_->output ? &pages : nullptr);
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

    for (const auto& page : pages.pages)
        impl_->output->write_page(decode_recorded_page(page));
    return result;
}

void Session::reset() {
    ActiveSubmission active(impl_->active);
    impl_->reset();
}

} // namespace quoinstone::postscript
