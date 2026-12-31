#pragma once

#include "../ir/compiler_detail.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <limits>

namespace mlvm::ilkern::detail::interop_kernels {

using Node = const mlvm_k_value *;
using Text = std::string_view;
using Names = std::set<Text>;

inline bool kind(Node value, mlvm_k_kind expected)
{
    return value && value->kind == expected;
}

inline Node object_field(Node value, Text key)
{
    const auto item = get(value, key);
    if (!kind(item, MLVM_K_OBJECT))
        throw std::invalid_argument(std::string(key) + " must be an object");
    return item;
}

inline Text name(Node value, Text key)
{
    const auto item = text(get(value, key));
    if (item.empty())
        throw std::invalid_argument(std::string(key) + " must be a nonempty string");
    return item;
}

inline long long nonnegative(Node value, Text key)
{
    const auto item = get(value, key);
    if (!kind(item, MLVM_K_INTEGER) || item->as.integer < 0)
        throw std::invalid_argument(std::string(key) + " must be a nonnegative integer");
    return item->as.integer;
}

inline std::vector<Node> sequence(Node value, Text key, bool required = true)
{
    if ((!value && required) || (value && !kind(value, MLVM_K_ARRAY)))
        throw std::invalid_argument(std::string(key) + " must be an array");
    return items(value);
}

inline Names names(Node value, Text key)
{
    Names result;
    for (auto item : sequence(value, key, false)) {
        const auto token = text(item);
        if (token.empty() || !result.insert(token).second)
            throw std::invalid_argument(std::string(key) + " must contain unique nonempty strings");
    }
    return result;
}

inline Value name_array(const Names &names)
{
    auto result = array();
    for (auto name : names)
        push(result.get(), string(name));
    return result;
}

inline Names difference(const Names &required, const Names &provided)
{
    Names result;
    std::ranges::set_difference(required, provided, std::inserter(result, result.end()));
    return result;
}

struct Versions {
    std::set<long long> offered;
    Names features, required;
};

inline Versions manifest(Node value)
{
    Versions result;
    for (const auto version : sequence(get(value, "versions"), "versions")) {
        if (!kind(version, MLVM_K_INTEGER) || version->as.integer <= 0 ||
            !result.offered.insert(version->as.integer).second)
            throw std::invalid_argument("versions must contain unique positive integers");
    }
    if (result.offered.empty())
        throw std::invalid_argument("version manifest must offer at least one version");
    result.features = names(get(value, "features"), "features");
    result.required = names(get(value, "requires"), "requires");
    return result;
}

inline std::array<unsigned, 3> dialect_version(Text input)
{
    std::array<unsigned, 3> value{};
    for (size_t i = 0; i < value.size(); ++i) {
        const auto dot = input.find('.');
        const auto part = input.substr(0, dot);
        const auto parsed = std::from_chars(part.data(), part.data() + part.size(), value[i]);
        if (part.empty() || (part.size() > 1 && part.front() == '0') ||
            parsed.ec != std::errc{} || parsed.ptr != part.data() + part.size() ||
            (i + 1 == value.size()) != (dot == Text::npos))
            throw std::invalid_argument("dialect version must have the form major.minor.patch");
        if (dot != Text::npos)
            input.remove_prefix(dot + 1);
    }
    return value;
}

inline Value dialect_handshake(Text op, Node source)
{
    auto output = object();
    if (get(source, "version")) {
        const auto version = name(source, "version");
        dialect_version(version);
        put(output.get(), "version", string(version));
        put(output.get(), "features", name_array(names(get(source, "features"), "features")));
        if (op == "negotiate_version")
            put(output.get(), "compatible", boolean(true));
        return output;
    }
    const auto requested = name(source, "requested");
    const auto provided = name(source, "provided");
    const auto need = dialect_version(requested);
    const auto have = dialect_version(provided);
    const bool compatible = need[0] == have[0] && have >= need;
    put(output.get(), "compatible", boolean(compatible));
    put(output.get(), "requested", string(requested));
    put(output.get(), "provided", string(provided));
    put(output.get(), "version", compatible ? string(requested) : clone(nullptr));
    auto diagnostics = array();
    if (!compatible) {
        auto item = object();
        put(item.get(), "severity", string("error"));
        put(item.get(), "code", string("interop.version-mismatch"));
        put(item.get(), "message", string("provided dialect version cannot satisfy the requested version"));
        push(diagnostics.get(), std::move(item));
    }
    put(output.get(), "diagnostics", std::move(diagnostics));
    return output;
}

inline Value handshake(Text op, Node source)
{
    if (!get(source, "local_manifest") &&
        (get(source, "requested") || (get(source, "version") &&
          (op == "advertise_features" || op == "negotiate_version"))))
        return dialect_handshake(op, source);
    const auto local_value = object_field(source, "local_manifest");
    const auto local = manifest(local_value);
    auto value = object();
    if (op == "advertise_features") {
        auto versions = array();
        for (auto version : local.offered)
            push(versions.get(), integer(version));
        put(value.get(), "versions", std::move(versions));
        put(value.get(), "features", name_array(local.features));
        put(value.get(), "requires", name_array(local.required));
        return value;
    }
    const auto peer = manifest(object_field(source, "peer_manifest"));
    std::optional<long long> selected;
    for (auto offered = local.offered.rbegin(); offered != local.offered.rend(); ++offered) {
        if (peer.offered.contains(*offered)) {
            selected = *offered;
            break;
        }
    }
    const auto missing_local = difference(peer.required, local.features);
    const auto missing_peer = difference(local.required, peer.features);
    const bool compatible = selected && missing_local.empty() && missing_peer.empty();
    put(value.get(), "compatible", boolean(compatible));
    if (op != "report_mismatch") {
        put(value.get(), "version", compatible ? integer(*selected) : clone(nullptr));
        Names shared;
        if (compatible)
            std::ranges::set_intersection(local.features, peer.features, std::inserter(shared, shared.end()));
        put(value.get(), "features", name_array(shared));
    }
    auto diagnostics = array();
    const auto report = [&](Text code, Text item) {
        auto row = object();
        put(row.get(), "code", string(code));
        put(row.get(), "feature", item.empty() ? clone(nullptr) : string(item));
        put(row.get(), "severity", string("error"));
        put(row.get(), "message", string(item.empty() ? "no common protocol version" :
                                                        "required feature unavailable: " + std::string(item)));
        push(diagnostics.get(), std::move(row));
    };
    if (!selected)
        report("interop.version-mismatch", "");
    for (const auto item : missing_local)
        report("interop.local-feature-missing", item);
    for (const auto item : missing_peer)
        report("interop.peer-feature-missing", item);
    put(value.get(), "diagnostics", std::move(diagnostics));
    return value;
}

inline Value ownership(Text op, Node source)
{
    const auto handle = object_field(source, "handle");
    const auto id = name(handle, "id");
    const auto owner = name(handle, "owner");
    const auto actor = name(source, "actor");
    const auto count = nonnegative(handle, "refcount");
    const auto requested_generation = get(source, "generation");
    const auto generation_value = get(handle, "generation");
    const auto generation = generation_value ? nonnegative(handle, "generation") : 0;
    if (requested_generation && nonnegative(source, "generation") != generation)
        throw std::invalid_argument("stale handle generation");
    const bool alive = count != 0;
    auto value = object();
    if (op == "validate_lifetime") {
        put(value.get(), "id", string(id));
        put(value.get(), "alive", boolean(alive));
        put(value.get(), "valid", boolean(alive && owner == actor));
        return value;
    }
    if (owner != actor || !alive)
        throw std::invalid_argument("ownership operation requires the live handle's owner");
    auto result = clone(handle);
    if (op == "retain") {
        if (count == std::numeric_limits<long long>::max())
            throw std::invalid_argument("reference count overflow");
        put(result.get(), "refcount", integer(count + 1));
    } else if (op == "release") {
        put(result.get(), "refcount", integer(count - 1));
        put(value.get(), "destroy", boolean(count == 1));
    } else if (op == "transfer") {
        const auto target = name(source, "target_owner");
        if (count != 1 || generation == std::numeric_limits<long long>::max())
            throw std::invalid_argument("transfer requires exclusive ownership and a free generation");
        if (owner == target)
            throw std::invalid_argument("transfer requires a different owner");
        put(result.get(), "owner", string(target));
        put(result.get(), "generation", integer(generation + 1));
    }
    put(value.get(), "handle", std::move(result));
    return value;
}

inline Value negotiate_plugin(Node source)
{
    const auto host = object_field(source, "host_abi");
    const auto plugin = object_field(source, "plugin_manifest");
    const auto plugin_id = name(plugin, "name");
    const auto host_abi = name(host, "abi");
    const auto plugin_abi = name(plugin, "abi");
    if (host_abi != plugin_abi)
        throw std::invalid_argument("plugin ABI does not match the host ABI");
    auto request = object();
    put(request.get(), "local_manifest", clone(host));
    put(request.get(), "peer_manifest", clone(plugin));
    auto result = handshake("negotiate_version", request.get());
    put(result.get(), "plugin", string(plugin_id));
    put(result.get(), "abi", string(host_abi));
    return result;
}

using Exports = std::map<Text, Node>;

inline Exports module_exports(Node module)
{
    Exports output;
    for (auto entry : sequence(get(module, "exports"), "exports", false)) {
        const auto symbol = name(entry, "name");
        name(entry, "type");
        name(entry, "entry");
        if (!output.emplace(symbol, entry).second)
            throw std::invalid_argument("duplicate module export: " + std::string(symbol));
    }
    return output;
}

struct Module {
    Node record;
    Exports exports;
    Names deps;
};

inline Value modules(Text op, Node source)
{
    auto value = object();
    if (op == "publish_exports") {
        const auto record = object_field(source, "module");
        auto exports = object();
        for (const auto &[symbol, entry] : module_exports(record))
            put(exports.get(), symbol, clone(entry));
        put(value.get(), "module", string(name(record, "name")));
        put(value.get(), "exports", std::move(exports));
        return value;
    }

    std::map<Text, Module> modules;
    for (const auto record : sequence(get(source, "modules"), "modules")) {
        const auto module_name = name(record, "name");
        Module module{record, module_exports(record), {}};
        for (const auto import : sequence(get(record, "imports"), "imports", false))
            module.deps.insert(name(import, "module"));
        if (!modules.emplace(module_name, std::move(module)).second)
            throw std::invalid_argument("duplicate module: " + std::string(module_name));
    }

    if (op == "check_cycles") {
        // Kahn's algorithm; names order ready modules deterministically.
        std::map<Text, size_t> remaining;
        std::map<Text, Names> users;
        Names ready;
        for (const auto &[module_name, module] : modules) {
            remaining[module_name] = module.deps.size();
            if (module.deps.empty())
                ready.insert(module_name);
            for (const auto dep : module.deps) {
                if (!modules.contains(dep))
                    throw std::invalid_argument("unknown import module: " + std::string(dep));
                users[dep].insert(module_name);
            }
        }
        auto order = array();
        while (!ready.empty()) {
            const auto leaf = *ready.begin();
            ready.erase(ready.begin());
            push(order.get(), string(leaf));
            for (const auto user : users[leaf])
                if (--remaining[user] == 0)
                    ready.insert(user);
        }
        Names blocked;
        for (const auto &[module_name, count] : remaining)
            if (count)
                blocked.insert(module_name);
        put(value.get(), "has_cycle", boolean(!blocked.empty()));
        put(value.get(), "order", std::move(order));
        put(value.get(), "blocked_modules", name_array(blocked));
        return value;
    }
    const auto requested = name(source, "module");
    const auto found = modules.find(requested);
    if (found == modules.end())
        throw std::invalid_argument("unknown module: " + std::string(requested));
    auto bindings = object();
    for (const auto import : sequence(get(found->second.record, "imports"), "imports", false)) {
        const auto origin = name(import, "module");
        const auto symbol = name(import, "name");
        const auto type = name(import, "type");
        const auto alias_arg = get(import, "alias");
        const auto alias = alias_arg ? name(import, "alias") : symbol;
        const auto provider = modules.find(origin);
        if (provider == modules.end())
            throw std::invalid_argument("unknown import module: " + std::string(origin));
        const auto entry = provider->second.exports.find(symbol);
        if (entry == provider->second.exports.end())
            throw std::invalid_argument("unresolved import: " + std::string(origin) + "." + std::string(symbol));
        if (name(entry->second, "type") != type || get(bindings.get(), alias))
            throw std::invalid_argument("incompatible or duplicate import: " + std::string(alias));
        auto bound = object();
        put(bound.get(), "module", string(origin));
        put(bound.get(), "symbol", string(symbol));
        put(bound.get(), "type", string(type));
        put(bound.get(), "entry", string(name(entry->second, "entry")));
        put(bindings.get(), alias, std::move(bound));
    }
    if (op == "adapt_module") {
        auto module = clone(found->second.record);
        put(module.get(), "bindings", std::move(bindings));
        put(value.get(), "module", std::move(module));
    } else {
        put(value.get(), "bindings", std::move(bindings));
    }
    return value;
}

} // namespace mlvm::ilkern::detail::interop_kernels
