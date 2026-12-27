#pragma once

// Language-neutral profile composition on the version-1 Shiba30 C ABI.
#include <shiba30/sdk.hpp>
#include <shiba30/pipeline.hpp>
#include <shiba30_features.h>
#include <shiba30_policy.h>
#include <shiba30/diagnostic_engine.hpp>
#include <shiba30/repair_engine.hpp>
#include <algorithm>
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace shiba30::frontend {

struct profile_error : shiba30::error {
    using shiba30::error::error;
};

enum class role {
    reader, preprocessor, token_macro, lexer, parser, ast, ppx, binder,
    type_system, semantic, control, constants, flow, semantic_rule,
    diagnostics, repair, analyze, transform, lowering, extension
};

inline constexpr std::string_view role_name(role r) noexcept {
    switch (r) {
    case role::reader: return "reader";
    case role::preprocessor: return "preprocessor";
    case role::token_macro: return "token_macro";
    case role::lexer: return "lexer";
    case role::parser: return "parser";
    case role::ast: return "ast";
    case role::ppx: return "ppx";
    case role::binder: return "binder";
    case role::type_system: return "type_system";
    case role::semantic: return "semantic";
    case role::control: return "control";
    case role::constants: return "constants";
    case role::flow: return "flow";
    case role::semantic_rule: return "semantic_rule";
    case role::diagnostics: return "diagnostics";
    case role::repair: return "repair";
    case role::analyze: return "analyze";
    case role::transform: return "transform";
    case role::lowering: return "lowering";
    case role::extension: return "extension";
    }
    return {};
}

inline role parse_role(std::string_view text) {
    for (auto r : {role::reader, role::preprocessor, role::token_macro,
                   role::lexer, role::parser, role::ast, role::ppx, role::binder,
                   role::type_system, role::semantic, role::control, role::constants,
                   role::flow, role::semantic_rule, role::diagnostics, role::repair,
                   role::analyze, role::transform, role::lowering, role::extension})
        if (role_name(r) == text) return r;
    throw profile_error("unknown service role: " + std::string(text));
}

enum class preprocessing { none, c23, custom };

// A service can allocate per-translation callback state; all held values
// outlive the native context. Do not retain references to this object itself.
class lifetime {
    std::vector<std::shared_ptr<void>> values_;
public:
    lifetime() = default;
    lifetime(const lifetime&) = delete;
    lifetime& operator=(const lifetime&) = delete;
    template<class T> T* hold(std::shared_ptr<T> value) {
        if (!value) throw profile_error("null per-translation service state");
        auto* raw = value.get();
        values_.emplace_back(std::move(value));
        return raw;
    }
    template<class T, class... Args> T* make(Args&&... args) {
        return hold(std::make_shared<T>(std::forward<Args>(args)...));
    }
};

struct service {
    std::string name;
    role kind = role::extension;
    // Exact names of prerequisites (may refer to services registered later).
    std::vector<std::string> dependencies;
    // Configure the fresh native context. Return 1 on success, 0 on failure.
    std::function<int(sh_context*)> install{};
    // Reader/token-macro callbacks run before native input and use a distinct
    // effective snapshot on rewrite. A preprocessor callback runs as SH_PREPARE.
    // Use install_scoped for native custom preparers with exact source maps.
    std::function<std::string(std::string_view, std::string_view)> prepare{};
    // Optional additional installer for explicitly per-translation state.
    std::function<int(sh_context*, lifetime&)> install_scoped{};
    // Version and authority metadata are checked before any installer runs.
    unsigned provider_version = SH_PROVIDER_ABI_VERSION;
    uint32_t required_permissions = 0;
    std::vector<std::string> required_capabilities;
};

struct profile {
    std::string name;
    std::string base;
    // One primary service per slot. An empty value removes an inherited slot.
    std::map<role, std::string> services;
    // Ordered additive services. Use remove_extensions to remove inherited ones.
    std::vector<std::string> extensions;
    std::vector<std::string> remove_extensions;
    std::optional<preprocessing> preprocess;
    // Absence preserves installed model's setting. C23 is legacy parse-only.
    std::optional<bool> semantic_default;
    bool abstract = false;
    std::optional<sh_policy> policy; // inherited restrictions intersect
    std::optional<pipeline_plan> pipeline; // inherited when absent
};

struct options {
    std::string target = "ast", format = "json", sink = "memory", path;
    bool no_preprocess = false, allow_import = false, no_system_includes = false,
         no_scripts = false;
    std::optional<bool> semantic;
    // Native shiba30 also independently bounds source and output to 64 MiB.
    std::size_t input_limit = 64u << 20;
    std::optional<sh_policy> policy; // cannot broaden inherited policy
    std::optional<pipeline_plan> pipeline; // per invocation replacement
    std::optional<std::string> relinquish_after; // per invocation stop override
};

struct resolved_profile {
    std::string name;
    std::vector<std::string> lineage; // oldest base through selected profile
    std::map<role, std::string> services;
    std::vector<std::string> extensions;
    preprocessing preprocess = preprocessing::none;
    std::optional<bool> semantic_default;
    bool abstract = false;
    // Immutable descriptors retained by registry, plans and translations.
    std::vector<std::shared_ptr<const service>> installation_order;
    std::optional<sh_policy> policy;
    pipeline_plan pipeline = pipeline_plan::standard();
};

namespace detail {
inline bool valid_policy(const sh_policy& p) {
    const auto d = sh_default_policy();
    return p.version == SH_POLICY_VERSION && p.size >= sizeof(sh_policy) &&
        !(p.permissions & ~SH_POLICY_ALL) &&
        p.input_bytes && p.input_bytes <= d.input_bytes &&
        p.tree_nodes && p.tree_nodes <= d.tree_nodes &&
        p.output_bytes && p.output_bytes <= d.output_bytes;
}
inline sh_policy restrict_policy(const sh_policy& a, const sh_policy& b) {
    if (!valid_policy(a) || !valid_policy(b)) throw profile_error("invalid frontend trust policy");
    return {SH_POLICY_VERSION,sizeof(sh_policy),a.permissions & b.permissions,
        std::min(a.input_bytes,b.input_bytes),std::min(a.tree_nodes,b.tree_nodes),
        std::min(a.output_bytes,b.output_bytes)};
}
inline void check_authority(const service& s, const sh_policy& p) {
    if ((s.required_permissions & p.permissions) != s.required_permissions)
        throw profile_error("service denied by trust policy: " + s.name);
    for (const auto& feature : s.required_capabilities)
        if (!sh_has_capability(feature.c_str()))
            throw profile_error("required provider capability unavailable: " + feature + " (" + s.name + ")");
}
inline bool name_ok(std::string_view s) {
    if (s.empty()) return false;
    for (const unsigned char c : s) {
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-' || c == ':'))
            return false;
    }
    return true;
}
inline bool source_stage(role r) {
    return r == role::reader || r == role::preprocessor || r == role::token_macro;
}
inline bool singular(role r) {
    return r == role::reader || r == role::preprocessor || r == role::lexer ||
           r == role::parser || r == role::binder || r == role::type_system ||
           r == role::semantic || r == role::control || r == role::constants ||
           r == role::flow || r == role::lowering;
}
inline void check(int ok, sh_context* c, std::string_view phase) {
    if (ok == 1) return;
    const auto* message = sh_error(c);
    throw profile_error(std::string(phase) + ": " +
                        (message && *message ? message : "installer failed"));
}
inline bool contains_nul(std::string_view s) {
    return s.find('\0') != std::string_view::npos;
}
inline std::string synthetic_name(std::string_view original, std::string_view name) {
    // Preserve the directory so C's quoted-include lookup remains meaningful,
    // but diagnostics clearly refer to a generated input snapshot.
    auto slash = original.find_last_of('/');
    return (slash == std::string_view::npos ? std::string{} :
            std::string(original.substr(0, slash + 1))) +
           "<shiba:" + std::string(name) + ":prepared>";
}
} // namespace detail

class registry;

// Move-only owning result. On a rejected translation the native ABI retains
// diagnostics even if the tree is cleared; keep both source snapshots.
class translation {
    struct streams {
        std::string out, err;
        static int append(void* target, const void* p, std::size_t n) noexcept {
            try {
                auto& s = *static_cast<std::string*>(target);
                constexpr std::size_t cap = 64u << 20;
                if ((!p && n) || n > cap - s.size()) return 0;
                if (n) s.append(static_cast<const char*>(p), n);
                return 1;
            } catch (...) { return 0; }
        }
    };
    // These lifetimes intentionally precede the context in member order.
    // The native context is destroyed first (reverse member order).
    struct state {
        resolved_profile profile;
        std::string original, prepared, file, effective_file, host_error;
        bool success = false;
        streams captured;
        lifetime owned;
        std::unique_ptr<sh_context, decltype(&sh_free)> ctx{sh_new_core(), sh_free};
        explicit state(resolved_profile p) : profile(std::move(p)) {
            if (!ctx) throw std::bad_alloc();
        }
    };
    std::unique_ptr<state> data_;
    explicit translation(resolved_profile p) : data_(std::make_unique<state>(std::move(p))) {}
    friend class registry;
    const state& get() const {
        if (!data_) throw profile_error("moved-from translation");
        return *data_;
    }
public:
    translation(translation&&) noexcept = default;
    translation& operator=(translation&&) noexcept = default;
    translation(const translation&) = delete;
    translation& operator=(const translation&) = delete;
    bool ok() const noexcept { return data_ && data_->success; }
    explicit operator bool() const noexcept { return ok(); }
    sh_context* native() const noexcept { return data_ ? data_->ctx.get() : nullptr; }
    const resolved_profile& selected_profile() const { return get().profile; }
    std::string error() const {
        const auto& d = get();
        if (!d.host_error.empty()) return d.host_error;
        auto p = sh_error(native()); return p ? std::string(p) : std::string{};
    }
    std::string output() const {
        (void)get();
        std::size_t len = 0;
        auto p = static_cast<const char*>(sh_output(native(), &len));
        return len ? std::string(p, len) : std::string{};
    }
    const std::string& original_source() const { return get().original; }
    const std::string& original_filename() const { return get().file; }
    const std::string& prepared_input() const { return get().prepared; }
    const std::string& effective_filename() const { return get().effective_file; }
    bool input_is_original() const { return get().prepared == get().original; }
    shiba30::translation tree() const { return shiba30::translation(native()); }
    sh_semantic_state semantic_status() const { return sh_semantic_status(native()); }
    bool relinquished() const noexcept { return sh_pipeline_relinquished(native())!=nullptr; }
    std::string handoff_stage() const {
        auto stage=sh_pipeline_relinquished(native());return stage?stage:"";
    }
    artifact_level artifact() const noexcept {return static_cast<artifact_level>(sh_pipeline_artifact(native()));}
    bool handoff_bytes_available() const noexcept {return sh_pipeline_handoff_bytes(native(),nullptr)!=nullptr;}
    std::string handoff_bytes() const {
        size_t n{};auto p=static_cast<const char*>(sh_pipeline_handoff_bytes(native(),&n));
        return p?std::string(p,n):std::string{};
    }
    std::vector<stage_record> pipeline_trace() const {return frontend::pipeline_trace(native());}
    std::string stage_payload(const std::string& stage) const {return frontend::stage_payload(native(),stage);}

    diagnostic_engine diagnostics() const { return diagnostic_engine(native()); }
    repair_engine repairs() const { return repair_engine(native()); }
    const std::string& stdout_text() const { return get().captured.out; }
    const std::string& stderr_text() const { return get().captured.err; }
};

class registry {
    std::map<std::string, std::shared_ptr<const service>, std::less<>> services_;
    std::map<std::string, profile, std::less<>> profiles_;

    struct inherited {
        resolved_profile result;
        std::set<role> disabled;
    };
    inherited inherit(std::string_view name, std::set<std::string>& active,
                      std::size_t depth) const {
        if (depth > 256) throw profile_error("profile inheritance depth limit exceeded");
        auto it = profiles_.find(name);
        if (it == profiles_.end()) throw profile_error("unknown profile: " + std::string(name));
        const auto& p = it->second;
        if (!active.insert(p.name).second)
            throw profile_error("profile inheritance cycle at " + p.name);
        inherited result;
        if (!p.base.empty()) result = inherit(p.base, active, depth + 1);
        active.erase(p.name);
        result.result.name = p.name;
        result.result.lineage.push_back(p.name);
        result.result.abstract = p.abstract;
        if (p.preprocess) result.result.preprocess = *p.preprocess;
        if (p.semantic_default.has_value()) result.result.semantic_default = p.semantic_default;
        if (p.policy) result.result.policy =
            detail::restrict_policy(result.result.policy.value_or(sh_default_policy()), *p.policy);
        if (p.pipeline) result.result.pipeline = *p.pipeline;
        for (const auto& [kind, binding] : p.services) {
            if (binding.empty()) {
                result.result.services.erase(kind);
                result.disabled.insert(kind);
            } else {
                result.result.services.insert_or_assign(kind, binding);
                result.disabled.erase(kind);
            }
        }
        for (const auto& n : p.remove_extensions) {
            auto k = std::find(result.result.extensions.begin(), result.result.extensions.end(), n);
            if (k == result.result.extensions.end())
                throw profile_error("profile " + p.name + " removes unavailable extension " + n);
            result.result.extensions.erase(k);
        }
        for (const auto& n : p.extensions) {
            if (std::find(result.result.extensions.begin(), result.result.extensions.end(), n) !=
                result.result.extensions.end())
                throw profile_error("duplicate inherited extension " + n + " in " + p.name);
            result.result.extensions.push_back(n);
        }
        return result;
    }

    struct prepare_state {
        const service* provider;
        std::size_t limit;
        static int invoke(sh_context* ctx, const sh_request* request, void* opaque) noexcept {
            try {
                if (!request || !opaque || (!request->data && request->size))
                    return sh_fail(ctx, "invalid preparation callback input");
                auto& state = *static_cast<const prepare_state*>(opaque);
                std::string_view input = request->size
                    ? std::string_view(static_cast<const char*>(request->data), request->size)
                    : std::string_view{};
                auto output = state.provider->prepare(input, request->argument ? request->argument : "");
                if (output.size() > state.limit)
                    return sh_fail(ctx, "custom preparation exceeds configured input limit");
                // The native preparer automatically recognizes exact identity.
                // For transformed bytes, no physical mapping is inferred.
                if (output.empty()) return 1;
                return request->write && request->write(request->writer, output.data(), output.size());
            } catch (const std::exception& e) { return sh_fail(ctx, e.what()); }
            catch (...) { return sh_fail(ctx, "unknown custom preparation exception"); }
        }
    };

    std::shared_ptr<const service> require_service(std::string_view name) const {
        auto it = services_.find(name);
        if (it == services_.end()) throw profile_error("unknown service: " + std::string(name));
        return it->second;
    }

public:
    void add_service(service s) {
        if (!detail::name_ok(s.name) || role_name(s.kind).empty())
            throw profile_error("invalid service name or role");
        if (!s.install && !s.install_scoped && !s.prepare)
            throw profile_error("service has no implementation: " + s.name);
        if (s.provider_version != sh_provider_abi_version() ||
                (s.required_permissions & ~SH_POLICY_ALL))
            throw profile_error("incompatible service provider version or permission mask: " + s.name);
        std::set<std::string> capabilities;
        for (const auto& feature : s.required_capabilities)
            if (!detail::name_ok(feature) || !capabilities.insert(feature).second)
                throw profile_error("invalid or duplicate required capability: " + s.name);
        if (s.prepare && !detail::source_stage(s.kind))
            throw profile_error("source preparation callback on non-source service: " + s.name);
        std::set<std::string> deps;
        for (const auto& d : s.dependencies)
            if (!detail::name_ok(d) || !deps.insert(d).second)
                throw profile_error("invalid or duplicate dependency of " + s.name);
        const auto name = s.name;
        if (services_.contains(name)) throw profile_error("duplicate service: " + name);
        services_.emplace(name, std::make_shared<const service>(std::move(s)));
    }

    void add_profile(profile p) {
        if (!detail::name_ok(p.name) || (!p.base.empty() && !detail::name_ok(p.base)))
            throw profile_error("invalid profile name or base");
        if (profiles_.contains(p.name)) throw profile_error("duplicate profile: " + p.name);
        if (p.policy && !detail::valid_policy(*p.policy))
            throw profile_error("invalid frontend trust policy: " + p.name);
        if (p.preprocess && *p.preprocess != preprocessing::none &&
            *p.preprocess != preprocessing::c23 && *p.preprocess != preprocessing::custom)
            throw profile_error("invalid preprocessing policy");
        for (const auto& [kind, n] : p.services)
            if (role_name(kind).empty() || (!n.empty() && !detail::name_ok(n)))
                throw profile_error("invalid service binding in " + p.name);
        for (const auto* collection : {&p.extensions, &p.remove_extensions}) {
            std::set<std::string> names;
            for (const auto& n : *collection)
                if (!detail::name_ok(n) || !names.insert(n).second)
                    throw profile_error("invalid or duplicate extension in " + p.name);
        }
        const auto name = p.name;
        profiles_.emplace(name, std::move(p));
    }

    bool has_profile(std::string_view name) const noexcept {
        return profiles_.find(name) != profiles_.end();
    }
    bool has_service(std::string_view name) const noexcept {
        return services_.find(name) != services_.end();
    }
    std::vector<std::string> profile_names() const {
        std::vector<std::string> names;
        for (const auto& [name, _] : profiles_) names.push_back(name);
        return names;
    }
    std::vector<std::string> service_names() const {
        std::vector<std::string> names;
        for (const auto& [name, _] : services_) names.push_back(name);
        return names;
    }

    resolved_profile resolve(std::string_view name) const {
        std::set<std::string> active;
        auto result = inherit(name, active, 0);
        auto& r = result.result;
        // Seed all explicit slots first. A dependency cannot silently replace
        // a different selected service or resurrect a disabled slot.
        std::map<role,std::string> singular_bindings;
        for (const auto& [kind, n] : r.services) {
            auto s = require_service(n);
            if (s->kind != kind)
                throw profile_error("profile " + r.name + " binds " + n + " to incompatible role " +
                                    std::string(role_name(kind)));
            if (detail::singular(kind)) singular_bindings.emplace(kind, n);
        }
        for (const auto& n : r.extensions) {
            auto s = require_service(n);
            if (detail::singular(s->kind))
                throw profile_error("exclusive service must be bound to a slot, not extension: " + n);
            for (const auto& [kind, bound] : r.services)
                if (bound == n) throw profile_error("service also listed as extension: " + n);
        }
        std::set<std::string> completed;
        std::function<void(const std::string&,std::size_t)> visit =
            [&](const std::string& n, std::size_t depth) {
                if (completed.contains(n)) return;
                if (depth > 256) throw profile_error("service dependency depth limit exceeded");
                if (!active.insert(n).second)
                    throw profile_error("service dependency cycle at " + n);
                auto s = require_service(n);
                if (detail::singular(s->kind) && result.disabled.contains(s->kind))
                    throw profile_error("service dependency requires disabled slot " +
                                        std::string(role_name(s->kind)) + ": " + n);
                if (detail::singular(s->kind)) {
                    const auto [it, inserted] = singular_bindings.emplace(s->kind, n);
                    if (!inserted && it->second != n)
                        throw profile_error("service dependency conflicts with selected slot " +
                            std::string(role_name(s->kind)) + ": " + it->second + " versus " + n);
                }
                for (const auto& d : s->dependencies) visit(d, depth + 1);
                active.erase(n);
                completed.insert(n);
                r.installation_order.push_back(std::move(s));
            };
        for (const auto& [kind, n] : r.services) visit(n, 0);
        for (const auto& n : r.extensions) visit(n, 0);
        const auto policy = r.policy.value_or(sh_default_policy());
        for (const auto& s : r.installation_order) detail::check_authority(*s,policy);
        // Include implicitly required exclusive services in effective bindings.
        for (const auto& [kind, n] : singular_bindings) r.services.try_emplace(kind, n);
        if (!r.abstract && !r.services.contains(role::parser))
            throw profile_error("concrete profile has no parser: " + r.name);
        if (r.preprocess == preprocessing::custom) {
            auto it = r.services.find(role::preprocessor);
            if (it == r.services.end())
                throw profile_error("custom preprocessing requires a preparation service");
        }
        if (r.preprocess == preprocessing::c23) {
            // A custom preprocessor must not also silently run the native C one.
            auto it = r.services.find(role::preprocessor);
            if (it != r.services.end() && require_service(it->second)->prepare)
                throw profile_error("custom and C preprocessing cannot be selected together");
        }
        return std::move(r);
    }

    void validate() const {
        // Check unused service graphs too, without requiring them to be bound.
        std::set<std::string> active, complete;
        std::function<void(const std::string&,std::size_t)> visit =
            [&](const std::string& name, std::size_t depth) {
                if (complete.contains(name)) return;
                if (depth > 256) throw profile_error("service dependency depth limit exceeded");
                if (!active.insert(name).second)
                    throw profile_error("service dependency cycle at " + name);
                for (const auto& d : require_service(name)->dependencies) visit(d, depth + 1);
                active.erase(name);
                complete.insert(name);
            };
        for (const auto& [n, _] : services_) visit(n, 0);
        for (const auto& [name, _] : profiles_) (void)resolve(name);
    }

    translation compile(std::string_view name, std::string_view code,
                        const std::string& file = "<input>", const options& opts = {}) const {
        auto plan = resolve(name);
        if (plan.abstract) throw profile_error("cannot compile abstract profile " + plan.name);
        if (opts.input_limit > (64u << 20))
            throw profile_error("profile input limit exceeds native source limit");
        auto policy = plan.policy.value_or(sh_default_policy());
        if (opts.policy) policy = detail::restrict_policy(policy, *opts.policy);
        if (code.size() > std::min(opts.input_limit,policy.input_bytes))
            throw profile_error("profile input exceeds configured limit");
        policy.input_bytes = std::min(policy.input_bytes,std::max(std::size_t{1},opts.input_limit));
        for (const auto& s : plan.installation_order) detail::check_authority(*s,policy);
        for (const auto* text : {&file, &opts.target, &opts.format, &opts.sink, &opts.path})
            if (detail::contains_nul(*text))
                throw profile_error("invalid NUL in filename or output options");
        if (file.empty()) throw profile_error("missing source filename");
        translation t(std::move(plan));
        auto& d = *t.data_;
        d.original.assign(code);
        d.prepared = d.original;
        d.file = file;
        d.effective_file = file;
        try {
            auto* c = d.ctx.get();
            detail::check(sh_set_policy(c, &policy), c, "frontend trust policy");
            // Legacy bare contexts default to C23, but a derived profile may
            // never inherit that parser accidentally. Every parser slot must
            // select its own language, even for syntax-only translations.
            constexpr auto unselected = "shiba.frontend.unselected.v1";
            detail::check(sh_set_language(c, unselected), c, "frontend parser initialization");
            detail::check(sh_set_streams(c, translation::streams::append, &d.captured.out,
                                         translation::streams::append, &d.captured.err),
                          c, "frontend stream setup");
            for (const auto& service : d.profile.installation_order) {
                if (service->install)
                    detail::check(service->install(c), c, service->name);
                if (service->install_scoped)
                    detail::check(service->install_scoped(c, d.owned), c, service->name);
            }
            const auto* language = sh_language_selected(c);
            if (!language || std::string_view(language) == unselected)
                throw profile_error("parser service did not select a native language");
            // Reader and early token macros run before the native preparation
            // stage. The latter runs through the actual SH_PREPARE hook when
            // custom, preserving native source mapping and pipeline ordering.
            for (auto stage : {role::reader, role::token_macro}) {
                if (stage == role::token_macro && opts.no_preprocess) continue;
                for (const auto& service : d.profile.installation_order) {
                    if (service->kind != stage || !service->prepare) continue;
                    auto next = service->prepare(d.prepared, d.effective_file);
                    if (next.size() > std::min(opts.input_limit,policy.input_bytes))
                        throw profile_error("source preparation exceeds limit: " + service->name);
                    d.prepared = std::move(next);
                    d.effective_file = d.prepared == d.original ? d.file :
                        detail::synthetic_name(d.file, d.profile.name);
                }
            }
            if (d.profile.preprocess == preprocessing::c23) {
                detail::check(sh_set_preparer(c, "c23"), c, "C preparation provider");
            } else if (d.profile.preprocess == preprocessing::custom && !opts.no_preprocess) {
                const auto& provider = require_service(d.profile.services.at(role::preprocessor));
                if (provider->prepare) {
                    auto* state = d.owned.make<prepare_state>(prepare_state{provider.get(), std::min(opts.input_limit,policy.input_bytes)});
                    constexpr auto hook = "shiba.frontend.prepare.v1";
                    detail::check(sh_register(c, SH_PREPARE, hook, prepare_state::invoke, state),
                                  c, "custom preparation hook");
                    detail::check(sh_set_preparer(c, hook), c, "custom preparation provider");
                }
                const auto* selected = sh_preparer_selected(c);
                if (!selected || std::string_view(selected) == "c23" ||
                        std::string_view(selected) == "identity")
                    throw profile_error("custom preparation service did not select a native hook");
            }
            // Source-only runs have no AST to analyze.
            const auto semantic = opts.target == "source" ? std::optional<bool>{false} :
                                  opts.semantic.has_value() ? opts.semantic : d.profile.semantic_default;
            // Explicit selection of an independent model is also permitted
            // in a combined parser/model installer (legacy provider SDKs).
            // No model means syntax-only, never accidental C23 checking.
            const auto* model = sh_semantic_selected(c);
            const bool has_model = model && *model && std::string_view(model) != "none";
            if (d.profile.services.contains(role::semantic) && !has_model)
                throw profile_error("semantic service did not select a native model");
            if (!has_model) {
                if (semantic.value_or(false))
                    throw profile_error("semantic checking requires an explicitly selected semantic model");
                detail::check(sh_set_semantic_analysis(c, 0), c, "syntax-only profile");
            } else if (semantic.has_value()) {
                detail::check(sh_set_semantic_analysis(c, *semantic), c, "semantic configuration");
            }
            auto effective_pipeline = opts.pipeline.value_or(d.profile.pipeline);
            if (opts.relinquish_after) effective_pipeline.relinquish_after(*opts.relinquish_after);
            effective_pipeline.install(c,d.owned);
            sh_options raw{opts.target.c_str(), opts.format.c_str(), opts.sink.c_str(),
                opts.path.c_str(), opts.no_preprocess || d.profile.preprocess == preprocessing::none,
                opts.allow_import, opts.no_system_includes, opts.no_scripts};
            d.success = sh_compile(c, d.prepared.data(), d.prepared.size(),
                                   d.effective_file.c_str(), &raw) == 1;
        } catch (const std::exception& e) { d.host_error = e.what(); }
        catch (...) { d.host_error = "unknown frontend service exception"; }
        return t;
    }
};

inline registry language_neutral_registry() {
    registry r;
    r.add_service({"core.diagnostics", role::diagnostics, {},
        [](sh_context* c) { return sh_diag_set_locale(c, "en"); }});
    r.add_service({"core.repair", role::repair, {"core.diagnostics"},
        [](sh_context* c) { sh_repair_clear_results(c); return 1; }});
    profile base;
    base.name = "ShibaCore"; base.abstract = true;
    base.preprocess = preprocessing::none;
    base.services = {{role::diagnostics, "core.diagnostics"}, {role::repair, "core.repair"}};
    r.add_profile(std::move(base));
    return r;
}

} // namespace shiba30::frontend
