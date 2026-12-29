#pragma once
#include "../../SDK/Plugin.hpp"
#include <ccamr/ccamr.hpp>

namespace Henpeck::sdk::ccamr_adapter {
struct Options {
    ccamr::Limits vm_limits{};
    std::size_t heap_budget = ccamr::default_heap_budget;
    std::size_t max_tactic_calls = 8;
};
namespace detail {
struct Context { const Request& request; std::size_t remaining; bool exhausted = false; };
inline Context& context(ccamr::State& state) {
    const auto* v = state.find_value("Henpeck.context.v1");
    fp::require(v && v->as_light_userdata(), "missing lhenpeck request context");
    auto* p = reinterpret_cast<Context*>(static_cast<std::uintptr_t>(*v->as_light_userdata()));
    fp::require(p != nullptr, "missing lhenpeck request context");
    return *p;
}
using Args = std::span<const ccamr::Value>;
inline void no_args(Args args) { fp::require(args.empty(), "lhenpeck query takes no arguments"); }
inline ccamr::Value goal(ccamr::State& s, Args args, ccamr::Span) { no_args(args); return ccamr::Value(context(s).request.display); }
inline ccamr::Value claim(ccamr::State& s, Args args, ccamr::Span) { no_args(args); return ccamr::Value(context(s).request.goal_bytes); }
inline ccamr::Value theory(ccamr::State& s, Args args, ccamr::Span) { no_args(args); return ccamr::Value(context(s).request.theory_bytes); }
inline ccamr::Value presentation(ccamr::State& s, Args args, ccamr::Span) { no_args(args); return ccamr::Value(context(s).request.presentation); }
inline ccamr::Value dependencies(ccamr::State& s, Args args, ccamr::Span) { no_args(args); return ccamr::Value(context(s).request.dependencies); }
inline ccamr::Value axiom_policy(ccamr::State& s, Args args, ccamr::Span) { no_args(args); return ccamr::Value(context(s).request.axiom_policy); }
inline ccamr::Value classical(ccamr::State& s, Args args, ccamr::Span) { no_args(args); return ccamr::Value(context(s).request.policy.allow_classical); }
inline ccamr::Value role(ccamr::State& s, Args args, ccamr::Span) {
    no_args(args); return ccamr::Value(context(s).request.role == Role::Prover ? "prover" : "filter");
}
inline ccamr::Value prove(ccamr::State& s, Args args, ccamr::Span) {
    fp::require(args.size() == 1 && args[0].as_string(), "lhenpeck.prove expects tactic name");
    auto& c = context(s);
    try {
        fp::bounded(c.remaining > 0, "lhenpeck tactic-call limit");
        --c.remaining;
        auto candidate = tactic_candidate(c.request, *args[0].as_string());
        return candidate ? ccamr::Value(std::move(*candidate)) : ccamr::Value();
    } catch (const fp::Error& e) {
        if (e.status() == fp::Status::ResourceLimit) c.exhausted = true;
        throw;
    } catch (const std::bad_alloc&) {
        c.exhausted = true;
        throw;
    }
}
inline void install(ccamr::State& state, Context& c) {
    fp::bounded(state.register_value("Henpeck.context.v1", ccamr::Value(ccamr::LightUserdata{reinterpret_cast<std::uintptr_t>(&c)})), "cannot bind lhenpeck context within heap budget");
    const auto add = [&](const char* n, ccamr::NativeFn f) {
        fp::require(state.register_function(n, f), "cannot bind lhenpeck function");
    };
    add("lhenpeck.goal", goal); add("lhenpeck.claim", claim); add("lhenpeck.theory", theory);
    add("lhenpeck.presentation", presentation); add("lhenpeck.dependencies", dependencies);
    add("lhenpeck.axiom_policy", axiom_policy); add("lhenpeck.allow_classical", classical);
    add("lhenpeck.role", role); add("lhenpeck.prove", prove);
}
}
inline Handler script(std::string source, Options options = {}) {
    return [source = std::move(source), options](const Request& r) -> std::optional<std::string> {
        fp::bounded(source.size() <= options.vm_limits.source_bytes && source.size() <= r.limits.bytes, "CCAMR script input limit");
        ccamr::StateOptions settings;
        settings.limits = options.vm_limits;
        settings.limits.instructions = std::min(settings.limits.instructions, r.limits.steps);
        settings.heap_budget = options.heap_budget;
        // Default deny capabilities. This is not a process sandbox.
        detail::Context context{r, options.max_tactic_calls};
        ccamr::State state(settings);
        try {
            detail::install(state, context);
            // Plain run() maps VM-owned object results to nil.
            const auto result = ccamr::run_retained(state, source);
            fp::bounded(!context.exhausted, "CCAMR tactic or allocation resource limit");
            const auto& value = result.value();
            if (value.is_nil()) return {};
            const auto* bytes = value.as_string();
            fp::require(bytes != nullptr, "CCAMR extension must return candidate bytes or nil");
            fp::wire::check_size(*bytes, r.limits);
            return *bytes;
        } catch (const ccamr::StateError& e) {
            const bool limit = context.exhausted || e.kind() == ccamr::ErrorKind::limit ||
                               e.kind() == ccamr::ErrorKind::out_of_memory;
            throw fp::Error(e.what(), limit ? fp::Status::ResourceLimit : fp::Status::Error);
        } catch (const ccamr::Error& e) {
            const bool limit = context.exhausted || e.category() == ccamr::ErrorCategory::limit;
            throw fp::Error(e.what(), limit ? fp::Status::ResourceLimit : fp::Status::Error);
        } catch (...) {
            fp::bounded(!context.exhausted, "CCAMR tactic or allocation resource limit");
            throw;
        }
    };
}
inline void add_script(Registry& registry, std::string name, std::uint32_t roles, std::string source, Options options = {}) {
    registry.add(std::move(name), roles, script(std::move(source), options));
}
}
