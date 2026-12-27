#include "lua_library.hpp"
#include "internal.hpp"
#include "shiba30_plugin.h"
#include <ccamr/vm.hpp>
#include <dynload.hpp>

namespace shiba_lua {
using namespace ccamr;

struct Libraries::Impl {
    static constexpr auto registryKey = "shiba30.native.libraries";
    const sh_context *context;
    struct Entry {
        string path;
        tdyn::Library library;
        sh_lua_plugin_fn call;
    };
    vector<Entry> entries;

    explicit Impl(const sh_context *ctx) : context(ctx) {}

    struct Result {
        string bytes;
        bool ok = true;

        static int append(void *user, const void *data, size_t size) noexcept {
            auto &result = *static_cast<Result *>(user);
            if (!result.ok || (!data && size) || size > limit - result.bytes.size())
                return result.ok = false;
            try {
                if (size) result.bytes.append(static_cast<const char *>(data), size);
                return 1;
            } catch (...) {
                return result.ok = false;
            }
        }
    };

    static Impl &get(State &state) {
        return *reinterpret_cast<Impl *>(*state.find_value(registryKey)->as_light_userdata());
    }

    static const string &name(const Value &value, Span where, const char *label) {
        auto text = value.as_string();
        if (!text || text->empty() || text->find('\0') != string::npos)
            throw Error(where, string(label) + " must be a nonempty string without NUL bytes");
        return *text;
    }

    Value open(const string &path, Span where) {
        if (context && !sh_policy_allows(context, SH_ALLOW_NATIVE))
            throw Error(where, "native plugins denied by trust policy");
        for (size_t i = 0; i < entries.size(); ++i)
            if (entries[i].path == path) return Value(int64_t(i + 1));
        if (entries.size() >= 64) throw Error(where, "Lua native library limit exceeded");
        try {
            auto library = tdyn::Library::open(path);
            auto call = library.symbol<sh_lua_plugin_fn>(SH_LUA_PLUGIN_SYMBOL);
            if (!call) throw std::runtime_error("native plugin entry point is null");
            entries.push_back({path, std::move(library), call});
        } catch (const std::exception &error) {
            throw Error(where, "cannot load " + path + ": " + error.what());
        }
        return Value(int64_t(entries.size()));
    }

    static Value load(State &state, std::span<const Value> args, Span where) {
        if (args.size() != 1) throw Error(where, "expected load_library(path)");
        return get(state).open(name(args[0], where, "library path"), where);
    }

    static Value plugin(State &state, std::span<const Value> args, Span where) {
        if (args.size() != 1) throw Error(where, "expected load_plugin(name)");
        const auto &alias = name(args[0], where, "plugin name");
        auto &libraries = get(state);
        if (libraries.context) {
            const auto &plugins = libraries.context->luaPlugins;
            auto found = plugins.find(alias);
            if (found != plugins.end()) return libraries.open(found->second, where);
        }
        throw Error(where, "unknown Lua plugin: " + alias);
    }

    static Value call(State &state, std::span<const Value> args, Span where) {
        if (args.size() != 3) throw Error(where, "expected call(handle, operation, bytes)");
        auto &entries = get(state).entries;
        int64_t id;
        if (!args[0].is_number() || !tointeger(args[0], id) || id < 1 ||
            static_cast<uint64_t>(id) > entries.size())
            throw Error(where, "invalid Lua native library handle");
        const auto &operation = name(args[1], where, "native operation");
        auto bytes = args[2].as_string();
        if (!bytes) throw Error(where, "native operation input must be a byte string");
        Result result;
        int success;
        try {
            success = entries[id - 1].call(operation.c_str(), bytes->data(), bytes->size(),
                                          &Result::append, &result);
        } catch (...) {
            throw Error(where, "native Lua operation threw an exception: " + operation);
        }
        if (success != 1 || !result.ok)
            throw Error(where, "native Lua operation failed: " + operation);
        return Value(std::move(result.bytes));
    }
};

Libraries::Libraries(const sh_context *ctx) : impl(std::make_unique<Impl>(ctx)) {}
Libraries::~Libraries() = default;

void Libraries::bind(State &state, const char *table) {
    const string prefix = string(table) + ".";
    require((state.find_value(Impl::registryKey) ||
             state.register_value(Impl::registryKey, Value(LightUserdata{
                 reinterpret_cast<std::uintptr_t>(impl.get())}))) &&
                 state.register_function(prefix + "load_library", &Impl::load) &&
                 state.register_function(prefix + "load_plugin", &Impl::plugin) &&
                state.register_function(prefix + "call", &Impl::call),
            "could not initialize Lua native library bindings");
}
}
