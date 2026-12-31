#include "skemata/plugin.h"
#include "skemata/skemata.hpp"

#include <dynload/dynload.hpp>

#include <exception>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

namespace skemata {
namespace {

using tourchstone::dynload::Library;

std::string plugin_path(const std::filesystem::path& path)
{
    if (path.empty())
        throw std::invalid_argument("Skemata plugin path is empty");
    auto filename = std::filesystem::absolute(path).string();
    if (filename.find('\0') != std::string::npos)
        throw std::invalid_argument("Skemata plugin path contains a NUL byte");
    return filename;
}

std::runtime_error plugin_error(const std::string& path, const std::string& message)
{
    return std::runtime_error("Skemata plugin '" + path + "': " + message);
}

skemata_view view(std::string_view text)
{
    return {text.data(), text.size()};
}

skemata_action plugin_action(Action action)
{
    switch (action) {
    case Action::serialize: return SKEMATA_SERIALIZE;
    case Action::deserialize: return SKEMATA_DESERIALIZE;
    case Action::validate: return SKEMATA_VALIDATE;
    case Action::generate: return SKEMATA_GENERATE;
    }
    throw std::invalid_argument("invalid Skemata action");
}

struct WriteBuffer {
    std::string text;
    std::exception_ptr failure;

    skemata_writer writer() { return {append, this}; }

    void check() const {
        if (failure)
            std::rethrow_exception(failure);
    }

    static skemata_status append(void* context, skemata_view bytes) noexcept {
        auto& buffer = *static_cast<WriteBuffer*>(context);
        if (buffer.failure)
            return SKEMATA_ERROR;
        try {
            if (bytes.size != 0) {
                if (!bytes.data)
                    throw std::invalid_argument("Skemata plugin supplied a null buffer");
                buffer.text.append(bytes.data, bytes.size);
            }
            return SKEMATA_OK;
        } catch (...) {
            buffer.failure = std::current_exception();
            return SKEMATA_ERROR;
        }
    }
};

std::string run_operation(skemata_operation_fn operation, void* user_data,
                          Action action, const Format& format, std::string_view input)
{
    std::vector<skemata_aspect> aspects;
    aspects.reserve(format.aspects.size());
    for (const auto& [name, value] : format.aspects)
        aspects.push_back({view(name), view(value)});

    const skemata_request request{
        plugin_action(action), view(format.name), aspects.data(), aspects.size(), view(input),
    };
    WriteBuffer output;
    WriteBuffer diagnostic;
    const auto status = operation(user_data, &request, output.writer(), diagnostic.writer());
    output.check();
    diagnostic.check();
    if (status != SKEMATA_OK) {
        auto message = "Skemata plugin operation failed (status " + std::to_string(status) + ")";
        if (!diagnostic.text.empty())
            message += ": " + diagnostic.text;
        throw std::runtime_error(message);
    }
    return std::move(output.text);
}

struct Registration {
    Engine& engine;
    std::shared_ptr<Library> library;
    std::exception_ptr failure;

    static skemata_status add(void* context, skemata_view name, skemata_operation_fn operation,
                              void* user_data) noexcept {
        auto& registration = *static_cast<Registration*>(context);
        if (registration.failure)
            return SKEMATA_ERROR;
        try {
            if (!name.data || !name.size || !operation)
                throw std::invalid_argument("operation name and callback are required");
            registration.engine.register_operation(
                std::string(name.data, name.size),
                // Every copy of the operation keeps the native code loaded.
                [library = registration.library, operation, user_data](
                    Action action, const Format& format, std::string_view input) {
                    return run_operation(operation, user_data, action, format, input);
                });
            return SKEMATA_OK;
        } catch (...) {
            registration.failure = std::current_exception();
            return SKEMATA_ERROR;
        }
    }
};

} // namespace

void load_plugin(Engine& engine, const std::filesystem::path& path)
{
    static_assert(std::is_nothrow_move_assignable_v<Engine>);
    const auto filename = plugin_path(path);
    try {
        auto library = std::make_shared<Library>(Library::open(filename));
        const auto init = library->symbol<skemata_plugin_init_fn>(SKEMATA_PLUGIN_ENTRY_SYMBOL);
        if (!init)
            throw plugin_error(filename, "plugin entry point has a null address");

        Engine staged(engine);
        Registration registration{staged, library, {}};
        WriteBuffer diagnostic;
        const skemata_plugin_host host{
            SKEMATA_PLUGIN_ABI_VERSION, &registration, Registration::add, diagnostic.writer(),
        };
        const auto status = init(&host);
        if (registration.failure) {
            try {
                std::rethrow_exception(registration.failure);
            } catch (const std::exception& error) {
                throw plugin_error(filename, error.what());
            }
        }
        diagnostic.check();
        if (status != SKEMATA_OK) {
            auto message = "initialization failed (status " + std::to_string(status) + ")";
            if (!diagnostic.text.empty())
                message += ": " + diagnostic.text;
            throw plugin_error(filename, message);
        }
        engine = std::move(staged);
    } catch (const tourchstone::dynload::Error& error) {
        throw plugin_error(filename, error.what());
    }
}

std::optional<std::string> plugin_idl(const std::filesystem::path& path)
{
    const auto filename = plugin_path(path);
    try {
        auto library = Library::open(filename, TDYN_OPEN_INSPECT_ONLY);
        const void* data = nullptr;
        std::size_t size = 0;
        const auto status = tdyn_library_krnidl(library.get(), &data, &size);
        if (status == TDYN_NOT_FOUND)
            return std::nullopt;
        tourchstone::dynload::check(status);
        return std::string(static_cast<const char*>(data), size);
    } catch (const tourchstone::dynload::Error& error) {
        throw plugin_error(filename, error.what());
    }
}

} // namespace skemata
