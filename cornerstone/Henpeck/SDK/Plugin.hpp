#pragma once
#include "HenpeckPlugin.h"
#include "../Solvers/SatProof.hpp"
#include <libproof/LibProof.hpp>
#include <functional>
#include <string_view>

namespace Henpeck::sdk {
namespace fp = Firestone::proof;
enum class Role : std::uint32_t { Prover = HENPECK_PLUGIN_PROVER, Filter = HENPECK_PLUGIN_FILTER };
inline std::string goal_key(const fp::Judgment& goal, fp::Limits limits = {}) {
    fp::bounded(goal.assumptions.size() <= limits.nodes, "goal assumption limit");
    std::string out = "HPG1;";
    fp::wire::num(out, goal.assumptions.size());
    for (const auto& a : goal.assumptions) { fp::wire::emit_term(out, a); fp::wire::check_size(out, limits); }
    fp::wire::emit_term(out, goal.conclusion);
    fp::wire::check_size(out, limits);
    return out;
}
inline fp::Judgment read_goal(std::string_view input, fp::Limits limits = {}) {
    fp::bounded(input.size() <= limits.bytes, "goal byte limit");
    fp::require(input.substr(0, 5) == "HPG1;", "goal magic mismatch");
    fp::Budget b(limits);
    fp::wire::Reader r(input.substr(5), b);
    auto j = fp::wire::judgment(r, b);
    r.end();
    return j;
}
inline std::string names_key(const std::set<std::string>& names, fp::Limits limits) {
    fp::bounded(names.size() <= limits.nodes, "name set limit");
    std::string out = "HPA1;";
    fp::wire::num(out, names.size());
    for (const auto& name : names) { fp::check_name(name); fp::field(out, name); fp::wire::check_size(out, limits); }
    fp::wire::check_size(out, limits);
    return out;
}
struct Request {
    Role role;
    const fp::Theory* theory; // null for filters
    const fp::Judgment& goal;
    const fp::Policy& policy;
    fp::Limits limits;
    const std::string& theory_bytes;
    const std::string& goal_bytes;
    const std::string& display;
    const std::string& presentation;
    const std::string& axiom_policy;
    const std::string& dependencies;
};
using Handler = std::function<std::optional<std::string>(const Request&)>;

// Read-only scripting aid. The returned bytes are still only candidates.
inline std::optional<std::string> tactic_candidate(const Request& r, std::string_view method) {
    fp::require(r.role == Role::Prover && r.theory != nullptr, "proof tactic not available to filter");
    fp::Tactic tactic;
    if (method == "auto") tactic = fp::auto_tactic();
    else if (method == "finite") tactic = fp::finite_tactic();
    else if (method == "bv_decide") tactic = henpeck::solvers::sat::bv_decide();
    else if (method == "linarith") tactic = fp::linarith();
    else throw fp::Error("unknown built-in tactic");
    auto candidate = fp::run_tactic(tactic, *r.theory, r.goal, r.policy, r.limits);
    if (!candidate) return {};
    return fp::serialize(*candidate, r.limits);
}
struct ProofReply {
    std::optional<fp::Certificate> certificate;
    fp::CheckResult check;
    explicit operator bool() const noexcept { return bool(check); }
};
// The checked theorem is kept separate from arbitrary presentation bytes.
// A filter can omit or misrepresent text; it cannot change the theorem.
struct Presentation {
    fp::Theorem theorem;
    std::string text;
};
struct FilterReply {
    std::optional<Presentation> presentation;
    fp::Diagnostic diagnostic;
    explicit operator bool() const noexcept { return presentation.has_value(); }
};
class Registry {
    struct Entry { std::uint32_t roles; Handler handler; };
    std::map<std::string, Entry> entries_;
    static constexpr std::uint32_t roles_all = HENPECK_PLUGIN_PROVER | HENPECK_PLUGIN_FILTER;
    const Handler& get(const std::string& name, Role role) const {
        auto it = entries_.find(name);
        fp::require(it != entries_.end(), "unknown extension");
        fp::require((it->second.roles & static_cast<std::uint32_t>(role)) != 0, "extension role not registered");
        return it->second.handler;
    }
    static ProofReply failure(fp::Status status, std::string message) {
        return {{}, {{}, {status, std::move(message), {}}, 0}};
    }
    static FilterReply filter_failure(fp::Status status, std::string message) {
        return {{}, {status, std::move(message), {}}};
    }
public:
    void add(std::string name, std::uint32_t roles, Handler handler) {
        fp::check_name(name);
        fp::require(roles != 0 && (roles & ~roles_all) == 0 && bool(handler), "invalid extension descriptor");
        fp::require(entries_.emplace(std::move(name), Entry{roles, std::move(handler)}).second, "duplicate extension");
    }
    bool remove(const std::string& name) { return entries_.erase(name) != 0; }
    bool contains(const std::string& name, Role role) const {
        const auto it = entries_.find(name);
        return it != entries_.end() && (it->second.roles & static_cast<std::uint32_t>(role)) != 0;
    }
    std::vector<std::string> names(Role role) const {
        std::vector<std::string> out;
        for (const auto& entry : entries_) if (entry.second.roles & static_cast<std::uint32_t>(role)) out.push_back(entry.first);
        return out;
    }
    ProofReply prove(const std::string& name, const fp::Theory& theory, const fp::Judgment& goal,
                     const fp::Policy& policy = {}, fp::Limits limits = {}) const {
        try {
            // No plugin may be invoked on a malformed or unchecked input goal.
            fp::Budget budget(limits);
            theory.validate(goal, budget);
            const auto theory_data = fp::serialize_theory(theory, limits);
            const auto goal_data = goal_key(goal, limits);
            const auto display = fp::print(goal);
            fp::wire::check_size(display, limits);
            const auto axioms = names_key(policy.allowed_axioms, limits);
            const std::string empty;
            const Request r{Role::Prover, &theory, goal, policy, limits, theory_data, goal_data, display, empty, axioms, empty};
            // Copy callback: a trusted callback may reconfigure the registry.
            const auto handler = get(name, Role::Prover);
            auto bytes = handler(r);
            if (!bytes) return failure(fp::Status::Unknown, "extension returned no candidate");
            auto candidate = fp::deserialize(*bytes, limits);
            fp::require(candidate.claim == goal, "extension changed requested judgment");
            auto check = fp::Kernel().check(theory, candidate, policy, limits);
            if (!check) return {{}, std::move(check)};
            return {std::move(candidate), std::move(check)};
        } catch (const fp::Error& e) { return failure(e.status(), e.what()); }
        catch (const std::bad_alloc&) { return failure(fp::Status::ResourceLimit, "extension allocation failure"); }
        catch (const std::exception& e) { return failure(fp::Status::Error, e.what()); }
        catch (...) { return failure(fp::Status::Error, "unknown extension error"); }
    }
    FilterReply filter(const std::string& name, const Presentation& checked, fp::Limits limits = {}) const {
        try {
            const auto& theorem = checked.theorem;
            const auto& goal = theorem.judgment();
            const auto goal_data = goal_key(goal, limits);
            const auto display = fp::print(goal);
            const auto dependencies = names_key(theorem.dependencies(), limits);
            fp::wire::check_size(display, limits);
            fp::wire::check_size(theorem.theory_identity(), limits);
            fp::wire::check_size(checked.text, limits);
            const fp::Policy no_authority{{}, false};
            const auto policy_data = names_key(no_authority.allowed_axioms, limits);
            const Request r{Role::Filter, nullptr, goal, no_authority, limits, theorem.theory_identity(), goal_data, display, checked.text, policy_data, dependencies};
            const auto handler = get(name, Role::Filter);
            auto bytes = handler(r);
            if (!bytes) return filter_failure(fp::Status::Unknown, "filter returned no presentation");
            fp::wire::check_size(*bytes, limits);
            return {Presentation{theorem, std::move(*bytes)}, {theorem.status(), "presentation transformed; theorem unchanged", {}}};
        } catch (const fp::Error& e) { return filter_failure(e.status(), e.what()); }
        catch (const std::bad_alloc&) { return filter_failure(fp::Status::ResourceLimit, "filter allocation failure"); }
        catch (const std::exception& e) { return filter_failure(fp::Status::Error, e.what()); }
        catch (...) { return filter_failure(fp::Status::Error, "unknown filter error"); }
    }
    // The descriptor and context must outlive invocations. Pass a shared
    // lifetime token when appropriate; the descriptor itself is copied.
    void add_native(const henpeck_plugin_v1& descriptor, std::shared_ptr<void> owner = {}) {
        fp::require(descriptor.abi_version == HENPECK_PLUGIN_ABI &&
                    descriptor.struct_size >= sizeof(henpeck_plugin_v1) &&
                    descriptor.name && descriptor.invoke, "incompatible native extension descriptor");
        auto d = descriptor;
        std::string name(d.name);
        add(std::move(name), d.roles, [d, owner = std::move(owner)](const Request& r) -> std::optional<std::string> {
            (void)owner;
            const auto span = [](const std::string& s) { return henpeck_bytes{s.data(), s.size()}; };
            const henpeck_plugin_request_v1 request{
                HENPECK_PLUGIN_ABI, sizeof(henpeck_plugin_request_v1), static_cast<std::uint32_t>(r.role), r.policy.allow_classical ? 1u : 0u,
                span(r.theory_bytes), span(r.goal_bytes), span(r.display), span(r.presentation), span(r.axiom_policy),
                r.limits.bytes, r.limits.steps, r.limits.nodes, r.limits.depth, r.limits.bits, r.limits.assignments,
                span(r.dependencies)};
            struct Sink { std::optional<std::string> result; std::size_t limit; bool bad = false; bool exhausted = false; } sink{{}, r.limits.bytes};
            const auto emit = [](void* p, const char* data, std::size_t size) -> int {
                auto& s = *static_cast<Sink*>(p);
                if (s.bad || s.result || (!data && size)) { s.bad = true; return HENPECK_PLUGIN_ERROR; }
                if (size > s.limit) { s.bad = true; s.exhausted = true; return HENPECK_PLUGIN_ERROR; }
                try { s.result.emplace(data ? data : "", size); }
                catch (const std::bad_alloc&) { s.bad = true; s.exhausted = true; return HENPECK_PLUGIN_ERROR; }
                catch (...) { s.bad = true; return HENPECK_PLUGIN_ERROR; }
                return HENPECK_PLUGIN_OK;
            };
            auto status = d.invoke(d.context, &request, emit, &sink);
            fp::bounded(!sink.exhausted, "native extension output limit");
            fp::require(!sink.bad, "invalid native extension output");
            if (status == HENPECK_PLUGIN_NO_RESULT) { fp::require(!sink.result, "native extension emitted unexpected result"); return {}; }
            fp::require(status == HENPECK_PLUGIN_OK && sink.result.has_value(), "native extension invocation failed");
            return std::move(sink.result);
        });
    }
};
}
