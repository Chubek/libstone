#pragma once

#include "lifetime_handle.hpp"

#ifdef MLVM_HAVE_INTEROP_PLUGINS
#include <dynload.h>
#include <sequentir/extension.h>

#include <filesystem>
#include <mutex>
#endif

namespace mlvm::ilkern::detail::interop_lifetimes {

#ifdef MLVM_HAVE_INTEROP_PLUGINS
class PluginRuntime {
public:
    explicit PluginRuntime(long long owner) : owner_(owner) {}
    ~PluginRuntime()
    {
        Guard guard(*this);
        while (!loaded_.empty())
            loaded_.erase(std::prev(loaded_.end()));
    }

    bool inside_callback() const { return current_ != nullptr; }

    Value authorize(const char *path, Node host, Node manifest)
    {
        Guard guard(*this);
        if (!path || !std::filesystem::path(path).is_absolute())
            throw std::invalid_argument("plugin authorization requires an absolute trusted path");
        const auto file = std::filesystem::canonical(path);
        if (!std::filesystem::is_regular_file(file))
            throw std::invalid_argument("trusted plugin path is not a regular file");
        const auto advertised_abi = "sequentir-extension-v1";
        if (interop_kernels::name(host, "abi") != advertised_abi ||
            interop_kernels::name(manifest, "abi") != advertised_abi)
            throw std::invalid_argument("native plugin requires the SequentIR extension v1 ABI");
        auto payload = object();
        put(payload.get(), "host_abi", clone(host));
        put(payload.get(), "plugin_manifest", clone(manifest));
        auto negotiated = interop_kernels::negotiate_plugin(payload.get());
        if (!get(negotiated.get(), "compatible")->as.boolean)
            throw std::invalid_argument("plugin has no compatible protocol version or required capabilities");
        const auto id = std::string(interop_kernels::name(manifest, "name"));
        const auto entrypoints = interop_kernels::names(get(manifest, "entrypoints"), "entrypoints");
        if (entrypoints.empty() || entrypoints.size() > 1024)
            throw std::invalid_argument("trusted plugin manifest must declare 1–1024 entrypoints");
        Names allowed;
        for (const auto name : entrypoints) {
            if (!qualified(name))
                throw std::invalid_argument("invalid qualified plugin entrypoint: " + std::string(name));
            allowed.emplace(name);
        }
        auto result = clone(negotiated.get());
        std::lock_guard lock(mutex_);
        if (!policies_.try_emplace(id, Authorization{file, std::move(allowed), std::move(negotiated)}).second)
            throw std::invalid_argument("plugin is already authorized in this interop context");
        return result;
    }

    Value execute(Text op, Node source)
    {
        Guard guard(*this);
        std::lock_guard lock(mutex_);
        if (op == "load_plugin")
            return load(source);
        if (op == "bind_entrypoints")
            return bind(source);
        return unload(source);
    }

    Value invoke(Node binding, const char *input)
    {
        Guard guard(*this);
        std::lock_guard lock(mutex_);
        const auto id = handle_id(binding, "plugin-binding", owner_);
        auto &plugin = find(id);
        const auto name = interop_kernels::name(binding, "entrypoint");
        const auto entry = plugin.bound.find(name);
        if (entry == plugin.bound.end())
            throw std::invalid_argument("entrypoint was not bound through the plugin manifest");
        std::string output;
        const auto sink = [](void *user, const char *bytes, size_t count) noexcept {
            auto &buffer = *static_cast<std::string *>(user);
            constexpr size_t limit = 1024 * 1024;
            if ((!bytes && count) || count > limit - buffer.size())
                return 1;
            try {
                if (count)
                    buffer.append(bytes, count);
                return 0;
            } catch (...) {
                return 1;
            }
        };
        if (seq_invoke(plugin.context.get(), entry->c_str(), input ? input : "", sink, &output))
            throw std::runtime_error(std::string("SequentIR entrypoint failed: ") + seq_error(plugin.context.get()));
        auto bytes = array();
        for (const unsigned char byte : output)
            push(bytes.get(), integer(byte));
        auto value = object();
        put(value.get(), "bytes", std::move(bytes));
        return value;
    }

private:
    using Names = std::set<std::string, std::less<>>;
    using Library = std::unique_ptr<tdyn_library_t, decltype(&tdyn_library_close)>;
    using Context = std::unique_ptr<seq_context, decltype(&seq_destroy)>;

    struct Authorization {
        std::filesystem::path path;
        Names allowed;
        Value negotiated;
    };

    struct Loaded {
        // Destroy the registered runtime before releasing its code.
        Library library{nullptr, &tdyn_library_close};
        Context context{nullptr, &seq_destroy};
        std::string name;
        Names bound;
    };

    class Guard {
    public:
        explicit Guard(const PluginRuntime &owner) : previous_(current_)
        {
            if (previous_)
                throw std::invalid_argument("interop plugin calls and lifecycle hooks cannot reenter plugin dispatch");
            current_ = &owner;
        }
        ~Guard() { current_ = previous_; }
    private:
        const PluginRuntime *previous_;
    };

    const long long owner_;
    long long last_ = 0;
    std::mutex mutex_;
    std::map<std::string, Authorization, std::less<>> policies_;
    std::map<long long, Loaded> loaded_;
    inline static thread_local const PluginRuntime *current_ = nullptr;

    static bool qualified(Text name)
    {
        if (name.empty() || name.size() > 255 || name.starts_with('.') || name.ends_with('.') ||
            name.find('.') == name.npos || name.find("..") != name.npos)
            return false;
        if (name.starts_with("std.") || name.starts_with("rpc.") ||
            name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789.") != name.npos)
            return false;
        constexpr Text start = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_";
        if (start.find(name.front()) == Text::npos)
            return false;
        for (size_t dot = name.find('.'); dot != name.npos; dot = name.find('.', dot + 1))
            if (start.find(name[dot + 1]) == Text::npos)
                return false;
        return true;
    }

    static void require_dynload(tdyn_status_t status, Text step)
    {
        if (status != TDYN_OK)
            throw std::runtime_error(std::string(step) + ": " + tdyn_last_error());
    }

    static tdyn_symbol_info_t query_symbol(tdyn_library_t *library)
    {
        tdyn_symbol_info_t symbol{};
        require_dynload(tdyn_library_find_symbol_info(library, SEQ_EXTENSION_ENTRY_V1,
                                                     TDYN_SYMBOL_TABLE_DYNAMIC, &symbol),
                        "trusted plugin has no SequentIR descriptor export");
        if (symbol.undefined || !symbol.exported || symbol.hidden || symbol.kind != TDYN_SYMBOL_FUNCTION)
            throw std::invalid_argument("SequentIR descriptor query is not a defined function export");
        return symbol;
    }

    static Library open_library(const std::filesystem::path &path)
    {
        if (std::filesystem::canonical(path) != path || !std::filesystem::is_regular_file(path))
            throw std::invalid_argument("authorized plugin file is no longer at its trusted path");
        tdyn_library_t *raw = nullptr;
        require_dynload(tdyn_library_open(path.c_str(), TDYN_OPEN_INSPECT_ONLY, &raw),
                        "cannot inspect the authorized plugin");
        Library inspected(raw, &tdyn_library_close);
        query_symbol(inspected.get());
        if (tdyn_library_native_compatibility(inspected.get()) != TDYN_NATIVE_COMPAT_COMPATIBLE)
            throw std::invalid_argument("authorized plugin is not a compatible native image");
        raw = nullptr;
        require_dynload(tdyn_library_open(path.c_str(), TDYN_OPEN_REQUIRE_INSPECT | TDYN_OPEN_NOW |
                                                      TDYN_OPEN_LOCAL, &raw), "cannot load the authorized plugin");
        return Library(raw, &tdyn_library_close);
    }

    static void register_filtered(const Loaded &plugin, const Authorization &authorization)
    {
        const auto symbol = query_symbol(plugin.library.get());
        void *query_address = nullptr;
        require_dynload(tdyn_library_symbol(plugin.library.get(), SEQ_EXTENSION_ENTRY_V1, &query_address),
                        "cannot bind the SequentIR descriptor query");
        uint64_t expected = 0;
        require_dynload(tdyn_library_runtime_address(plugin.library.get(), symbol.value, &expected),
                        "cannot verify the SequentIR descriptor's loaded address");
        if (!query_address || reinterpret_cast<uintptr_t>(query_address) != expected)
            throw std::invalid_argument("descriptor query did not resolve to the authorized image");
        const auto query = reinterpret_cast<seq_extension_query_v1_fn>(query_address);
        const auto *descriptor = query();
        if (!descriptor || descriptor->abi_version != SEQ_EXTENSION_ABI_VERSION ||
            descriptor->struct_size < sizeof(seq_extension_v1) || !descriptor->name ||
            plugin.name != descriptor->name || !descriptor->exports ||
            descriptor->export_count > 4096)
            throw std::invalid_argument("loaded SequentIR descriptor identity or ABI does not match the manifest");
        std::vector<seq_extension_export_v1> exports;
        Names found;
        for (size_t i = 0; i < descriptor->export_count; ++i) {
            const auto &entry = descriptor->exports[i];
            if (entry.name && authorization.allowed.contains(entry.name)) {
                if (!entry.invoke || !found.emplace(entry.name).second)
                    throw std::invalid_argument("plugin descriptor has an invalid or duplicate authorized entrypoint");
                exports.push_back(entry);
            }
        }
        if (found != authorization.allowed)
            throw std::invalid_argument("plugin descriptor does not export every authorized entrypoint");
        const seq_extension_v1 filtered{
            descriptor->abi_version, sizeof(seq_extension_v1), plugin.name.c_str(),
            exports.size(), exports.data(), descriptor->initialize, descriptor->finalize
        };
        if (seq_register_extension(plugin.context.get(), &filtered))
            throw std::runtime_error(std::string("SequentIR extension registration failed: ") +
                                     seq_error(plugin.context.get()));
    }

    Loaded &find(long long id)
    {
        const auto found = loaded_.find(id);
        if (found == loaded_.end())
            throw std::invalid_argument("unknown or unloaded plugin");
        return found->second;
    }

    Value load(Node source)
    {
        if (get(source, "path") || get(source, "plugin_manifest") || get(source, "host_abi"))
            throw std::invalid_argument("catalog plugin loads select a host-authorized name only");
        const auto name = interop_kernels::name(source, "name");
        const auto authorization = policies_.find(name);
        if (authorization == policies_.end())
            throw std::invalid_argument("plugin was not authorized by the host");
        for (const auto &[id, plugin] : loaded_)
            if (plugin.name == name)
                throw std::invalid_argument("plugin is already loaded in this interop context");
        const auto id = allocate_id(last_);
        auto output = clone(authorization->second.negotiated.get());
        put(output.get(), "plugin", handle("plugin", owner_, id));
        const auto slot = loaded_.try_emplace(id).first;
        try {
            auto &plugin = slot->second;
            plugin.name = name;
            plugin.library = open_library(authorization->second.path);
            plugin.context.reset(seq_create());
            if (!plugin.context)
                throw std::runtime_error("cannot create an isolated SequentIR plugin context");
            register_filtered(plugin, authorization->second);
        } catch (...) {
            loaded_.erase(slot);
            throw;
        }
        return output;
    }

    Value bind(Node source)
    {
        const auto id = handle_id(get(source, "plugin"), "plugin", owner_);
        auto &plugin = find(id);
        const auto &allowed = policies_.at(plugin.name).allowed;
        const auto requested = get(source, "entrypoints");
        const auto names = interop_kernels::names(requested, "entrypoints");
        Names bindings = plugin.bound;
        auto output = object();
        const auto bind_name = [&](Text name) {
            if (!allowed.contains(name))
                throw std::invalid_argument("entrypoint is absent from the trusted plugin manifest");
            auto token = handle("plugin-binding", owner_, id);
            put(token.get(), "entrypoint", string(name));
            put(output.get(), name, std::move(token));
            bindings.emplace(name);
        };
        if (requested) {
            if (!interop_kernels::kind(requested, MLVM_K_ARRAY) || names.empty())
                throw std::invalid_argument("entrypoints must be a nonempty array when supplied");
            for (const auto name : names)
                bind_name(name);
        } else {
            for (const auto &name : allowed)
                bind_name(name);
        }
        auto result = object();
        put(result.get(), "bindings", std::move(output));
        plugin.bound.swap(bindings);
        return result;
    }

    Value unload(Node source)
    {
        const auto id = handle_id(get(source, "plugin"), "plugin", owner_);
        auto &plugin = find(id);
        auto result = object();
        put(result.get(), "unloaded", boolean(true));
        // SequentIR removes registrations even if finalize reports failure.
        if (seq_unload_extension(plugin.context.get(), plugin.name.c_str())) {
            auto retired = loaded_.extract(id);
            throw std::runtime_error(std::string("SequentIR extension unload failed: ") +
                                     seq_error(retired.mapped().context.get()));
        }
        loaded_.erase(id);
        return result;
    }
};
#else
class PluginRuntime {
public:
    explicit PluginRuntime(long long) {}
    bool inside_callback() const { return false; }
    Value authorize(const char *, Node, Node) { return unavailable(); }
    Value execute(Text, Node) { return unavailable(); }
    Value invoke(Node, const char *) { return unavailable(); }
private:
    [[noreturn]] static Value unavailable()
    {
        throw Unavailable("native plugin lifecycle requires the SequentIR/Tourchstone provider");
    }
};
#endif

} // namespace mlvm::ilkern::detail::interop_lifetimes
