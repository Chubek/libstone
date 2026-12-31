#include "skemata/skemata.hpp"

#include <stdexcept>

#if defined(SKEMATA_WITH_SCRIPT_EXTENSIONS) && SKEMATA_WITH_SCRIPT_EXTENSIONS
#include <extens1bl.hpp>

#include <array>
#include <charconv>
#include <fstream>
#include <system_error>
#include <vector>
#endif

namespace skemata {

#if defined(SKEMATA_WITH_SCRIPT_EXTENSIONS) && SKEMATA_WITH_SCRIPT_EXTENSIONS
namespace {

// Extens1bl 0.2 limits each source or string value to 1 MiB.
constexpr std::size_t max_bytes = 1024 * 1024;
constexpr std::size_t max_aspects = 4095; // One tree node is the map itself.

struct ScriptCall {
    std::string_view action;
    const Format& format;
    std::string_view input;
};

std::string_view action_name(Action action)
{
    switch (action) {
    case Action::serialize: return "serialize";
    case Action::deserialize: return "deserialize";
    case Action::validate: return "validate";
    case Action::generate: return "generate";
    }
    throw std::invalid_argument("unknown Skemata action");
}

ex1_string bytes(std::string_view text)
{
    return {text.empty() ? "" : text.data(), text.size()};
}

ex1_value string_value(std::string_view text)
{
    ex1_value value{};
    value.type = EX1_STRING;
    value.as.string = bytes(text);
    return value;
}

void return_string(ex1_call* call, std::string_view text)
{
    const auto value = string_value(text);
    ex1_return(call, &value);
}

void script_action(ex1_call* call, void* data, const ex1_value*, std::size_t) noexcept
{
    return_string(call, static_cast<const ScriptCall*>(data)->action);
}

void script_format(ex1_call* call, void* data, const ex1_value*, std::size_t) noexcept
{
    return_string(call, static_cast<const ScriptCall*>(data)->format.name);
}

void script_input(ex1_call* call, void* data, const ex1_value*, std::size_t) noexcept
{
    return_string(call, static_cast<const ScriptCall*>(data)->input);
}

void script_input_hex(ex1_call* call, void* data, const ex1_value*, std::size_t) noexcept
{
    const auto input = static_cast<const ScriptCall*>(data)->input;
    if (input.size() > max_bytes / 2) {
        ex1_fail(call, "hex input exceeds the 512 KiB payload limit");
        return;
    }

    try {
        constexpr char hex[] = "0123456789abcdef";
        std::string encoded(input.size() * 2, '\0');
        for (std::size_t i = 0; i < input.size(); ++i) {
            const auto byte = static_cast<unsigned char>(input[i]);
            encoded[2 * i] = hex[byte >> 4];
            encoded[2 * i + 1] = hex[byte & 15];
        }
        return_string(call, encoded);
    } catch (const std::exception& error) {
        ex1_fail(call, error.what());
    }
}

void script_output_hex(ex1_call* call, void*, const ex1_value* args, std::size_t) noexcept
{
    const auto [data, size] = args[0].as.string;
    if (size % 2 != 0) {
        ex1_fail(call, "hex output must contain two digits per byte");
        return;
    }

    try {
        std::string decoded(size / 2, '\0');
        for (std::size_t i = 0; i < decoded.size(); ++i) {
            unsigned byte = 0;
            const char* first = data + 2 * i;
            const char* last = first + 2;
            const auto result = std::from_chars(first, last, byte, 16);
            if (result.ec != std::errc{} || result.ptr != last) {
                ex1_fail(call, "hex output contains a non-hex digit");
                return;
            }
            decoded[i] = static_cast<char>(byte);
        }
        return_string(call, decoded);
    } catch (const std::exception& error) {
        ex1_fail(call, error.what());
    }
}

void script_aspects(ex1_call* call, void* data, const ex1_tree*, std::size_t) noexcept
{
    const auto& aspects = static_cast<const ScriptCall*>(data)->format.aspects;
    if (aspects.size() > max_aspects) {
        ex1_fail(call, "too many format aspects");
        return;
    }

    try {
        std::vector<ex1_string> keys;
        std::vector<ex1_tree> values;
        keys.reserve(aspects.size());
        values.reserve(aspects.size());
        for (const auto& [key, value] : aspects) {
            keys.push_back(bytes(key));
            values.push_back(ex1_tree{string_value(value), nullptr, nullptr, 0});
        }
        ex1_tree map{};
        map.value.type = EX1_MAP;
        map.items = values.data();
        map.keys = keys.data();
        map.count = values.size();
        ex1_return_tree(call, &map);
    } catch (const std::exception& error) {
        ex1_fail(call, error.what());
    }
}

std::string run_script(ex1_language language, std::string_view source, ScriptCall& context)
{
    extens1bl::Registry registry;
    static constexpr ex1_type string_param[] = { EX1_STRING };
    registry.add(ex1_function{"skemata.action", nullptr, 0, EX1_STRING, script_action, &context});
    registry.add(ex1_function{"skemata.format", nullptr, 0, EX1_STRING, script_format, &context});
    registry.add(ex1_function{"skemata.input", nullptr, 0, EX1_STRING, script_input, &context});
    registry.add(ex1_function{"skemata.input_hex", nullptr, 0, EX1_STRING, script_input_hex, &context});
    registry.add(ex1_function{"skemata.output_hex", string_param, 1, EX1_STRING, script_output_hex, nullptr});
    registry.add(ex1_tree_function{"skemata.aspects", "()->map<string>", script_aspects, &context});
    extens1bl::Session session(registry, language);

    ex1_value result{};
    const auto status = ex1_eval(session.get(), source.data(), source.size(), &result);
    if (status != EX1_OK)
        throw extens1bl::Error(status, ex1_error(session.get()));
    if (result.type != EX1_STRING)
        throw std::runtime_error("expected a string result from the extension");
    return std::string(result.as.string.data, result.as.string.size);
}

bool valid_name(std::string_view name)
{
    if (name.empty()) return false;
    const auto identifier_start = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
    };
    if (!identifier_start(name.front())) return false;
    for (char c : name.substr(1)) {
        if (!identifier_start(c) && !(c >= '0' && c <= '9') && c != '-')
            return false;
    }
    return true;
}

std::string read_script(const std::filesystem::path& path)
{
    if (!std::filesystem::is_regular_file(path))
        throw std::runtime_error("expected a regular script file");
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("cannot open script file");

    std::array<char, 4096> chunk;
    std::string source;
    while (file) {
        file.read(chunk.data(), chunk.size());
        const auto count = static_cast<std::size_t>(file.gcount());
        if (count > max_bytes - source.size())
            throw std::runtime_error("script source exceeds the 1 MiB limit");
        source.append(chunk.data(), count);
    }
    if (file.bad() || !file.eof()) throw std::runtime_error("cannot read script file");
    if (source.find('\0') != std::string::npos)
        throw std::runtime_error("NUL in script source");
    return source;
}

} // namespace
#endif

void load_script_extension(Engine& engine, const std::filesystem::path& path)
{
    const auto filename = path.string();
    if (filename.find('\0') != std::string::npos)
        throw std::invalid_argument("Skemata script extension path contains a NUL byte");
    const auto origin = "Skemata script extension '" + filename + "'";
#if defined(SKEMATA_WITH_SCRIPT_EXTENSIONS) && SKEMATA_WITH_SCRIPT_EXTENSIONS
    try {
        const auto suffix = path.extension();
        ex1_language language;
        const char* backend;
        if (suffix == ".lua" || suffix == ".ccamr") {
            language = EX1_CCAMR;
            backend = "CCAMR";
        } else if (suffix == ".tcl" || suffix == ".xtl") {
            language = EX1_XTL;
            backend = "Xtl";
        } else if (suffix == ".rb" || suffix == ".lazuli") {
            language = EX1_LAZULI;
            backend = "Lazuli";
        } else {
            throw std::runtime_error("expected a .lua, .ccamr, .tcl, .xtl, .rb, or .lazuli script");
        }
        if (!ex1_available(language))
            throw std::runtime_error(std::string("Extens1bl's ") + backend +
                                     " backend is unavailable");

        const auto name = path.stem().string();
        if (!valid_name(name))
            throw std::runtime_error("the file stem must be a simple operation name");
        engine.register_operation(name, [origin, language, source = read_script(path)](
            Action action, const Format& format, std::string_view input) {
            ScriptCall context{action_name(action), format, input};
            try {
                return run_script(language, source, context);
            } catch (const std::exception& error) {
                throw std::runtime_error(origin + " (" + std::string(context.action) +
                                         "): " + error.what());
            }
        });
    } catch (const std::exception& error) {
        throw std::runtime_error(origin + ": " + error.what());
    }
#else
    (void)engine;
    throw std::runtime_error(origin + ": script extension support is disabled in this build");
#endif
}

} // namespace skemata
