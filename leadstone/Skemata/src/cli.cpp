#include <skemata/skemata.hpp>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>

#ifdef _WIN32
#include <cstdio>
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#elif defined(__APPLE__)
#include <cstdint>
#include <mach-o/dyld.h>
#endif

#ifndef SKEMATA_STD_PATH_FROM_BIN
#define SKEMATA_STD_PATH_FROM_BIN "../share/skemata/stdspec"
#endif
#ifndef SKEMATA_PLUGINS_PATH_FROM_BIN
#define SKEMATA_PLUGINS_PATH_FROM_BIN "../lib/skemata/plugins"
#endif
#ifndef SKEMATA_DEFAULT_STD_PATH
#define SKEMATA_DEFAULT_STD_PATH ""
#endif
#ifndef SKEMATA_DEFAULT_PLUGINS_PATH
#define SKEMATA_DEFAULT_PLUGINS_PATH ""
#endif

namespace {

namespace fs = std::filesystem;
using Paths = std::vector<fs::path>;

constexpr std::string_view usage =
    "Usage: skemata [OPTIONS] check|ir FORMAT\n"
    "       skemata [OPTIONS] serialize|deserialize|validate|generate FORMAT [INPUT]\n"
    "       skemata plugin-idl PATH\n"
    "Options (colon-separated directory lists):\n"
    "  --specs-path PATHS      Custom SkML specs (SKEMATA_SPECS_PATH)\n"
    "  --std-path PATHS        Standard SkML specs (SKML_STD_PATH)\n"
    "  --plugin-path PATHS     Native plugins (SKEMATA_PLUGINS_PATH)\n"
    "  --extension-path PATHS  Script extensions (SKEMATA_EXTN1_PATH)\n"
    "  -h, --help              Show this help\n"
    "INPUT defaults to stdin (empty for generate); use - for stdin explicitly.\n";

class UsageError : public std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct Options {
    Paths specs;
    Paths standard;
    Paths plugins;
    Paths extensions;
    std::vector<std::string_view> positional;
    bool help = false;
};

void append_paths(Paths& paths, std::string_view list) {
    const auto directories = skemata::path_list(list);
    paths.insert(paths.end(), directories.begin(), directories.end());
}

void append_environment(Paths& paths, const char* variable) {
    if (const char* value = std::getenv(variable))
        append_paths(paths, value);
}

Options parse_options(int argc, char** argv) {
    Options options;
    bool positional_only = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (positional_only || arg == "-" || !arg.starts_with('-')) {
            options.positional.push_back(arg);
            continue;
        }
        if (arg == "--") {
            positional_only = true;
            continue;
        }
        if (arg == "-h" || arg == "--help") {
            options.help = true;
            continue;
        }

        const auto equals = arg.find('=');
        const auto flag = arg.substr(0, equals);
        Paths* paths;
        if (flag == "--specs-path")
            paths = &options.specs;
        else if (flag == "--std-path")
            paths = &options.standard;
        else if (flag == "--plugin-path")
            paths = &options.plugins;
        else if (flag == "--extension-path")
            paths = &options.extensions;
        else
            throw UsageError("unknown option: " + std::string(flag));

        if (equals != std::string_view::npos)
            append_paths(*paths, arg.substr(equals + 1));
        else if (i + 1 < argc && !std::string_view(argv[i + 1]).starts_with('-'))
            append_paths(*paths, argv[++i]);
        else
            throw UsageError("missing directory list for " + std::string(flag));
    }
    return options;
}

fs::path executable_directory(const char* argv0) {
    std::error_code error;
#if defined(__linux__)
    const auto executable = fs::read_symlink("/proc/self/exe", error);
    if (!error)
        return executable.parent_path();
#elif defined(_WIN32)
    std::wstring executable(32768, L'\0');
    const auto length = GetModuleFileNameW(nullptr, executable.data(),
                                           static_cast<DWORD>(executable.size()));
    if (length && length < executable.size()) {
        executable.resize(length);
        return fs::path(executable).parent_path();
    }
#elif defined(__APPLE__)
    char probe;
    std::uint32_t size = 1;
    if (_NSGetExecutablePath(&probe, &size) == -1) {
        std::string executable(size, '\0');
        if (_NSGetExecutablePath(executable.data(), &size) == 0) {
            const auto resolved = fs::canonical(executable.c_str(), error);
            if (!error)
                return resolved.parent_path();
        }
    }
#endif
    const fs::path invoked(argv0);
    if (invoked.has_parent_path()) {
        const auto resolved = fs::canonical(invoked, error);
        if (!error)
            return resolved.parent_path();
    }
    return {};
}

void append_defaults(Paths& paths, const fs::path& executable_dir,
                     std::string_view relative, std::string_view absolute) {
    if (!executable_dir.empty() && !relative.empty())
        paths.push_back(executable_dir / relative);
    if (!absolute.empty())
        paths.emplace_back(absolute);
}

std::string read_stream(std::istream& stream, const std::string& source) {
    std::string contents;
    char buffer[8192];
    while (stream.read(buffer, sizeof(buffer)))
        contents.append(buffer, sizeof(buffer));
    if (stream.bad() || !stream.eof())
        throw std::runtime_error("cannot read " + source);
    contents.append(buffer, static_cast<std::size_t>(stream.gcount()));
    return contents;
}

std::string read_file(const fs::path& path) {
    const auto source = "'" + path.string() + "'";
    std::ifstream file(path, std::ios::binary);
    if (!file)
        throw std::runtime_error("cannot open " + source);
    return read_stream(file, source);
}

std::string read_input(std::string_view name) {
    if (name != "-")
        return read_file(fs::path(name));
#ifdef _WIN32
    if (_setmode(_fileno(stdin), _O_BINARY) == -1)
        throw std::runtime_error("cannot switch standard input to binary mode");
#endif
    return read_stream(std::cin, "standard input");
}

void write_output(const std::string& data) {
#ifdef _WIN32
    if (_setmode(_fileno(stdout), _O_BINARY) == -1)
        throw std::runtime_error("cannot switch standard output to binary mode");
#endif
    std::cout << data << std::flush;
    if (!std::cout)
        throw std::runtime_error("cannot write standard output");
}

bool native_plugin(const fs::path& path) {
#if defined(_WIN32)
    return path.extension() == ".dll";
#elif defined(__APPLE__)
    return path.extension() == ".dylib" || path.extension() == ".so";
#else
    return path.extension() == ".so";
#endif
}

bool script_extension(const fs::path& path) {
    const auto suffix = path.extension();
    return suffix == ".lua" || suffix == ".ccamr"
        || suffix == ".tcl" || suffix == ".xtl"
        || suffix == ".rb" || suffix == ".lazuli";
}

enum class ModuleKind { native, script };

void load_modules(skemata::Engine& engine, const Paths& directories, ModuleKind kind) {
    const bool scripts = kind == ModuleKind::script;
    const auto matches = scripts ? script_extension : native_plugin;
    std::set<fs::path> loaded_files;
    std::set<fs::path> loaded_names;
    for (const auto& directory : directories) {
        std::error_code error;
        if (!fs::exists(directory, error) && !error)
            continue;

        Paths files;
        for (const auto& entry : fs::directory_iterator(directory)) {
            if (matches(entry.path()) && entry.is_regular_file())
                files.push_back(entry.path());
        }
        std::sort(files.begin(), files.end());
        for (const auto& file : files) {
            const auto name = scripts ? file.stem() : file.filename();
            if (!loaded_names.insert(name).second)
                continue;
            if (scripts)
                skemata::load_script_extension(engine, fs::absolute(file));
            else if (loaded_files.insert(fs::canonical(file)).second)
                skemata::load_plugin(engine, fs::absolute(file));
        }
    }
}

skemata::Action parse_action(std::string_view name) {
    if (name == "serialize")
        return skemata::Action::serialize;
    if (name == "deserialize")
        return skemata::Action::deserialize;
    if (name == "validate")
        return skemata::Action::validate;
    if (name == "generate")
        return skemata::Action::generate;
    throw UsageError("unknown command: " + std::string(name));
}

int run(int argc, char** argv) {
    auto options = parse_options(argc, argv);
    if (options.help) {
        std::cout << usage;
        return 0;
    }
    const auto& args = options.positional;
    if (args.empty())
        throw UsageError("missing command");
    const auto command = args[0];
    if (command == "plugin-idl") {
        if (args.size() != 2)
            throw UsageError("plugin-idl expects a plugin path");
        const auto idl = skemata::plugin_idl(fs::path(args[1]));
        if (!idl)
            throw std::runtime_error("plugin has no embedded IDL: " + std::string(args[1]));
        write_output(*idl);
        return 0;
    }

    const bool spec_only = command == "check" || command == "ir";
    const auto action = spec_only ? std::nullopt : std::optional{parse_action(command)};
    if (args.size() < 2)
        throw UsageError("missing format");
    if (args.size() > (spec_only ? 2u : 3u))
        throw UsageError("too many arguments for " + std::string(command));

    const auto executable_dir = executable_directory(argv[0]);
    append_environment(options.specs, "SKEMATA_SPECS_PATH");
    append_environment(options.standard, "SKML_STD_PATH");
    append_defaults(options.standard, executable_dir,
                    SKEMATA_STD_PATH_FROM_BIN, SKEMATA_DEFAULT_STD_PATH);
    options.specs.insert(options.specs.end(), options.standard.begin(), options.standard.end());

    const auto spec = skemata::find_spec(args[1], options.specs);
    if (!spec)
        throw std::runtime_error("format specification not found: " + std::string(args[1]));
    const auto format = skemata::parse(read_file(*spec));
    skemata::validate_format(format);
    if (!action) {
        if (command == "ir")
            write_output(skemata::lower_ir(format));
        return 0;
    }

    append_environment(options.plugins, "SKEMATA_PLUGINS_PATH");
    append_environment(options.extensions, "SKEMATA_EXTN1_PATH");
    append_defaults(options.plugins, executable_dir,
                    SKEMATA_PLUGINS_PATH_FROM_BIN, SKEMATA_DEFAULT_PLUGINS_PATH);
    skemata::Engine engine;
    load_modules(engine, options.plugins, ModuleKind::native);
    load_modules(engine, options.extensions, ModuleKind::script);
    const auto input = args.size() == 3 ? read_input(args[2])
        : *action == skemata::Action::generate ? std::string{} : read_input("-");
    write_output(engine.run(*action, format, input));
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    try {
        return run(argc, argv);
    } catch (const UsageError& error) {
        std::cerr << "skemata: " << error.what() << '\n' << usage;
        return 2;
    } catch (const std::exception& error) {
        std::cerr << "skemata: " << error.what() << '\n';
        return 1;
    }
}
