#include "runtime.hpp"

#include "mulib-mune.h"

#include <algorithm>
#include <memory>
#include <span>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace archbox {
namespace {

using Vm = mulib_mune_state_t;
using Value = mulib_mune_value_t;
using Result = mulib_mune_result_t;
using Status = mulib_mune_status_t;

constexpr std::size_t max_text = 4096;
constexpr std::size_t max_entries = 256;
constexpr mulib_mune_runtime_options_t limits{16 * 1024 * 1024, 1000000, 100, 4096};

struct Script {
    Settings &settings;
    const Paths &paths;
    Value module{};
    Value error{};
};

void check(Status status)
{
    if (status != MULIB_MUNE_OK)
        throw std::runtime_error("Mune binding setup failed (status " +
                                 std::to_string(status) + ")");
}

std::string_view text(Value value)
{
    std::size_t length = 0;
    const char *bytes = mulib_mune_value_string(value, &length);
    if (!bytes || length > max_text)
        throw std::invalid_argument("expected a string of at most 4096 bytes");
    const std::string_view string(bytes, length);
    if (string.find('\0') != string.npos)
        throw std::invalid_argument("strings must not contain NUL");
    return string;
}

Status raise(Vm *vm, const Script &script, std::string_view message) noexcept
{
    Value argument;
    auto status = mulib_mune_make_string(vm, message.data(), message.size(), &argument);
    if (status != MULIB_MUNE_OK)
        return status;
    Result *result = nullptr;
    status = mulib_mune_call(vm, script.error, &argument, 1, &result, nullptr);
    mulib_mune_result_destroy(result);
    return status;
}

Status require_larchbox(Vm *vm, const Value *args, std::size_t count,
                        Result *out, void *user) noexcept
{
    const auto &script = *static_cast<Script *>(user);
    std::size_t length = 0;
    const char *name = count == 1 ? mulib_mune_value_string(args[0], &length) : nullptr;
    if (!name || std::string_view(name, length) != "larchbox")
        return raise(vm, script, "only require('larchbox') is available in ArchBox scripts");
    return mulib_mune_result_push(out, script.module) ? MULIB_MUNE_OK : MULIB_MUNE_MEMORY;
}

void set_backend(Script &script, Vm *, std::span<const Value> args)
{
    const auto backend = text(args[0]);
    if (backend != "namespace" && backend != "ebpf")
        throw std::invalid_argument("backend must be namespace or ebpf");
    script.settings.backend = backend;
}

void set_network(Script &script, Vm *, std::span<const Value> args)
{
    const auto network = text(args[0]);
    if (network != "none" && network != "host" && network != "filter")
        throw std::invalid_argument("network mode must be none, host, or filter");
    script.settings.network = network;
}

void set_proxy(Script &script, Vm *, std::span<const Value> args)
{
    script.settings.proxy = text(args[0]);
}

void set_virtual_env(Script &script, Vm *, std::span<const Value> args)
{
    fs::path path(text(args[0]));
    if (!path.empty() && path.is_relative())
        path = (script.paths.project / path).lexically_normal();
    script.settings.virtual_env = std::move(path);
}

void set_dbus(Script &script, Vm *, std::span<const Value> args)
{
    if (args[0].type != MULIB_MUNE_BOOLEAN)
        throw std::invalid_argument("expected a boolean");
    script.settings.dbus = args[0].as.boolean != 0;
}

template<auto member>
void set_addresses(Script &script, Vm *vm, std::span<const Value> args)
{
    if (args[0].type != MULIB_MUNE_TABLE)
        throw std::invalid_argument("expected an array of addresses");
    std::vector<std::string> addresses;
    std::size_t cursor = 0;
    std::size_t count = 0;
    Value key, value;
    while (mulib_mune_table_next(vm, args[0], &cursor, &key, &value) == 1) {
        if (key.type != MULIB_MUNE_INTEGER || key.as.integer < 1 ||
            key.as.integer > static_cast<int64_t>(max_entries))
            throw std::invalid_argument("expected an array of at most 256 addresses");
        const auto address = text(value);
        if (address.empty())
            throw std::invalid_argument("addresses must not be empty");
        const auto index = static_cast<std::size_t>(key.as.integer);
        if (index > addresses.size())
            addresses.resize(index);
        addresses[index - 1] = address;
        ++count;
    }
    if (addresses.size() != count)
        throw std::invalid_argument("address array must not have gaps");
    script.settings.*member = std::move(addresses);
}

void set_env(Script &script, Vm *, std::span<const Value> args)
{
    const auto name = text(args[0]);
    if (name.empty() || name.find('=') != name.npos)
        throw std::invalid_argument("environment name must be nonempty and contain no '='");
    const auto value = text(args[1]);
    std::string prefix(name);
    prefix += '=';
    std::string entry = prefix;
    entry += value;
    auto &environment = script.settings.environment;
    const auto matches = [&](const std::string &current) { return current.starts_with(prefix); };
    if (environment.size() >= max_entries && std::ranges::none_of(environment, matches))
        throw std::invalid_argument("too many environment entries");
    std::erase_if(environment, matches);
    environment.push_back(std::move(entry));
}

template<auto setter, std::size_t arity = 1>
Status apply_setter(Vm *vm, const Value *args, std::size_t count, Result *, void *user) noexcept
{
    auto &script = *static_cast<Script *>(user);
    try {
        if (count != arity)
            throw std::invalid_argument(arity == 1 ? "expected one argument" : "expected two arguments");
        setter(script, vm, {args, count});
        return MULIB_MUNE_OK;
    } catch (const std::invalid_argument &error) {
        return raise(vm, script, error.what());
    } catch (const std::bad_alloc &) {
        return MULIB_MUNE_MEMORY;
    } catch (...) {
        return MULIB_MUNE_RUNTIME;
    }
}

void expose_safe_globals(Vm *vm)
{
    constexpr std::string_view allowed[] = {
        "_G", "_VERSION", "assert", "error", "ipairs", "math", "next", "pairs",
        "pcall", "rawequal", "rawget", "rawlen", "select", "string", "table",
        "tonumber", "tostring", "type", "utf8", "xpcall"
    };
    Value globals, key, value;
    check(mulib_mune_get_global(vm, "_G", &globals));
    std::vector<Value> removed;
    std::size_t cursor = 0;
    while (mulib_mune_table_next(vm, globals, &cursor, &key, &value) == 1) {
        std::size_t length = 0;
        const char *name = mulib_mune_value_string(key, &length);
        if (!name || std::ranges::find(allowed, std::string_view(name, length)) == std::end(allowed))
            removed.push_back(key);
    }
    for (const auto name : removed)
        check(mulib_mune_raw_set(vm, globals, name, mulib_mune_nil()));
}

void install_module(Vm *vm, Script &script, Result *roots)
{
    check(mulib_mune_get_global(vm, "error", &script.error));
    check(mulib_mune_make_table(vm, &script.module));
    if (!mulib_mune_result_push(roots, script.module) ||
        !mulib_mune_result_push(roots, script.error))
        throw std::bad_alloc();

    const struct { const char *name; mulib_mune_native_fn setter; } setters[] = {
        {"set_backend", apply_setter<set_backend>},
        {"set_network", apply_setter<set_network>},
        {"set_proxy", apply_setter<set_proxy>},
        {"set_virtual_env", apply_setter<set_virtual_env>},
        {"set_dbus", apply_setter<set_dbus>},
        {"set_whitelist", apply_setter<set_addresses<&Settings::whitelist>>},
        {"set_blacklist", apply_setter<set_addresses<&Settings::blacklist>>},
        {"set_env", apply_setter<set_env, 2>},
    };
    for (const auto &setter : setters) {
        Value function;
        check(mulib_mune_make_function(vm, setter.setter, &script, &function));
        check(mulib_mune_set_field(vm, script.module, setter.name, function));
    }
    check(mulib_mune_set_global(vm, "larchbox", script.module));
    check(mulib_mune_bind(vm, "require", require_larchbox, &script));
}

void run_script(const fs::path &path, Settings &settings, const Paths &paths)
{
    if (!fs::is_regular_file(path))
        throw std::runtime_error("ArchBox Lua script is not a regular file: " + path.string());

    // A file can share settings with the next file, but cannot change its Lua globals.
    Script script{settings, paths};
    const std::unique_ptr<Vm, decltype(&mulib_mune_state_destroy)> vm(
        mulib_mune_state_create(&limits), mulib_mune_state_destroy);
    if (!vm)
        throw std::runtime_error("could not initialize Mune for " + path.string());
    expose_safe_globals(vm.get());
    const std::unique_ptr<Result, decltype(&mulib_mune_result_destroy)> roots(
        mulib_mune_result_create(vm.get()), mulib_mune_result_destroy);
    if (!roots)
        throw std::bad_alloc();
    install_module(vm.get(), script, roots.get());

    mulib_mune_error_t error{};
    Result *result = nullptr;
    const auto status = mulib_mune_run_file(vm.get(), path.c_str(), &result, &error);
    mulib_mune_result_destroy(result);
    if (status != MULIB_MUNE_OK)
        throw std::runtime_error(path.string() + " (Lua byte " + std::to_string(error.offset) +
                                 "): " + (error.message ? error.message : "script failed"));
}

} // namespace

void apply_scripts(Settings &settings, const Paths &paths)
{
    if (settings.script.empty() && settings.extensions.empty())
        return;

    Settings updated = settings;
    if (!settings.script.empty())
        run_script(settings.script, updated, paths);
    for (const auto &name : settings.extensions) {
        const auto path = find_addon(paths, "extensions", name);
        if (path.empty())
            throw std::runtime_error("ArchBox Lua extension not found: " + name);
        run_script(path, updated, paths);
    }
    settings = std::move(updated);
}

} // namespace archbox
