#ifndef SYNTHMX_RUNTIME_HPP
#define SYNTHMX_RUNTIME_HPP

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace smx
{
using Bytes = std::string;
using Names = std::vector<std::string>;
using Count = std::uint64_t;
namespace detail { class Platform; }

struct Input
{
    Bytes bytes;
    Names names;
    bool all = false;
    // The platform is borrowed for the duration of a declared CLI invocation.
    const detail::Platform* platform = nullptr;
    std::optional<Bytes> directory = std::nullopt;
};
enum class Source { stdin_bytes, directory };

struct DirectoryArgument
{
    std::string name;
    std::optional<Bytes> default_path;
};

struct Cli
{
    std::string name;
    bool stdin_enabled = false;
    std::optional<DirectoryArgument> directory;
    Names all_options;
};

struct Result
{
    Bytes stdout_bytes;
    Bytes stderr_bytes;
    int status = 0;
    bool operator==(const Result&) const = default;
};

struct Invocation
{
    Names args;
    Bytes stdin_bytes;
    std::map<Bytes, Names> directories;
    std::map<Bytes, Count> files = {};
    std::set<Bytes> symlinks = {};
};

inline Count size(const Bytes& bytes) { return bytes.size(); }

inline Count lines(const Bytes& bytes)
{
    return static_cast<Count>(std::count(bytes.begin(), bytes.end(), '\n'));
}

inline Count words(const Bytes& bytes)
{
    Count count = 0;
    bool inside = false;
    for (unsigned char byte : bytes)
    {
        const bool space = byte == ' ' || (byte >= 9 && byte <= 13);
        if (!space && !inside)
            ++count;
        inside = !space;
    }
    return count;
}

inline Names visible(Names names, bool all)
{
    if (!all)
        std::erase_if(names, [](const auto& name) { return name.starts_with('.'); });
    return names;
}

inline Names sort(Names names)
{
    std::sort(names.begin(), names.end());
    return names;
}

inline Names reverse(Names names)
{
    std::reverse(names.begin(), names.end());
    return names;
}

inline Bytes decimal(Count count) { return std::to_string(count); }

inline Bytes newline(Bytes bytes)
{
    bytes.push_back('\n');
    return bytes;
}

inline Bytes listing(const Names& names)
{
    Bytes out;
    for (const auto& name : names)
    {
        out += name;
        out += '\n';
    }
    return out;
}

namespace detail
{
inline Bytes read_stdin()
{
    Bytes bytes;
    char block[8192];
    while (const auto count = std::fread(block, 1, sizeof block, stdin))
        bytes.append(block, count);
    if (std::ferror(stdin))
        throw std::runtime_error("could not read stdin");
    return bytes;
}

inline Bytes child_path(const Bytes& parent, const Bytes& child)
{
    return parent + (parent.ends_with('/') ? "" : "/") + child;
}

class Platform
{
public:
    virtual ~Platform() = default;
    virtual Bytes stdin_bytes() const = 0;
    virtual std::error_code read_directory(const Bytes& path, Names& names,
                                         std::optional<std::size_t> limit = std::nullopt) const = 0;
    virtual std::filesystem::file_type kind(const Bytes& parent, const Bytes& child,
                                            std::error_code& error) const = 0;
    virtual Count file_size(const Bytes& path, std::error_code& error) const = 0;
};

class HostPlatform final : public Platform
{
public:
    Bytes stdin_bytes() const override { return read_stdin(); }

    std::error_code read_directory(const Bytes& path, Names& names,
                                   std::optional<std::size_t> limit) const override
    {
        std::error_code error;
        std::filesystem::directory_iterator entry(std::filesystem::path(path), error);
        const std::filesystem::directory_iterator end;
        while (!error && entry != end)
        {
            if (limit && names.size() == *limit)
                return std::make_error_code(std::errc::value_too_large);
            names.push_back(entry->path().filename().string());
            entry.increment(error);
        }
        return error;
    }

    std::filesystem::file_type kind(const Bytes& parent, const Bytes& child,
                                    std::error_code& error) const override
    {
        return std::filesystem::symlink_status(child_path(parent, child), error).type();
    }

    Count file_size(const Bytes& path, std::error_code& error) const override
    {
        const auto size = std::filesystem::file_size(path, error);
        if (!error && size > std::numeric_limits<Count>::max())
            error = std::make_error_code(std::errc::value_too_large);
        return static_cast<Count>(size);
    }
};

class FixturePlatform final : public Platform
{
public:
    explicit FixturePlatform(const Invocation& invocation) : invocation_(invocation) {}

    Bytes stdin_bytes() const override { return invocation_.stdin_bytes; }

    std::error_code read_directory(const Bytes& path, Names& names,
                                   std::optional<std::size_t> limit) const override
    {
        const auto entries = invocation_.directories.find(path);
        if (entries == invocation_.directories.end())
            return std::make_error_code(std::errc::no_such_file_or_directory);
        for (const auto& name : entries->second)
        {
            if (limit && (name == "." || name == ".."))
                continue;
            if (limit && names.size() == *limit)
                return std::make_error_code(std::errc::value_too_large);
            names.push_back(name);
        }
        return {};
    }

    std::filesystem::file_type kind(const Bytes& parent, const Bytes& child,
                                    std::error_code&) const override
    {
        using Type = std::filesystem::file_type;
        const auto entries = invocation_.directories.find(parent);
        if (entries == invocation_.directories.end() ||
            std::find(entries->second.begin(), entries->second.end(), child) == entries->second.end())
            return Type::not_found;
        const auto path = child_path(parent, child);
        if (invocation_.directories.contains(path))
            return Type::directory;
        if (invocation_.files.contains(path))
            return Type::regular;
        if (invocation_.symlinks.contains(path))
            return Type::symlink;
        return Type::not_found;
    }

    Count file_size(const Bytes& path, std::error_code&) const override
    {
        return invocation_.files.at(path);
    }

private:
    const Invocation& invocation_;
};

inline const Platform& directory_platform(const Input& input)
{
    if (!input.platform || !input.directory)
        throw std::runtime_error("no directory selected");
    return *input.platform;
}

inline bool path_missing(const std::error_code& error)
{
    return error == std::errc::no_such_file_or_directory || error == std::errc::not_a_directory;
}

inline bool valid_child(std::string_view child)
{
    return !child.empty() && child != "." && child != ".." &&
           child.find('/') == child.npos && child.find('\0') == child.npos;
}

inline void validate_relative_path(std::string_view relative)
{
    for (;;)
    {
        const auto slash = relative.find('/');
        if (!valid_child(relative.substr(0, slash)))
            throw std::runtime_error("invalid relative path");
        if (slash == relative.npos)
            return;
        relative.remove_prefix(slash + 1);
    }
}

inline std::filesystem::file_type checked_kind(const Platform& platform, const Bytes& parent,
                                               const Bytes& child, const Bytes& relative)
{
    std::error_code error;
    const auto kind = platform.kind(parent, child, error);
    if (path_missing(error) || kind == std::filesystem::file_type::not_found)
        throw std::runtime_error("path not found: " + relative);
    if (error)
        throw std::runtime_error("could not read file kind: " + relative);
    return kind;
}

// The selected root follows the ordinary directory binding. Descendants are
// checked one component at a time without following symlinks in a stable tree.
// Host operations do not provide an atomic snapshot or protect against changes
// between these checks and later path-based reads.
inline std::filesystem::file_type relative_kind(const Input& input, const Bytes& relative)
{
    using Type = std::filesystem::file_type;
    validate_relative_path(relative);
    const auto& platform = directory_platform(input);
    auto parent = *input.directory;
    std::size_t start = 0;
    for (;;)
    {
        const auto slash = relative.find('/', start);
        const auto child = relative.substr(start, slash - start);
        const auto kind = checked_kind(platform, parent, child, relative);
        if (slash == relative.npos)
            return kind;
        if (kind == Type::symlink)
            throw std::runtime_error("symlink ancestor: " + relative.substr(0, slash));
        if (kind != Type::directory)
            throw std::runtime_error("path not found: " + relative);
        parent = child_path(parent, child);
        start = slash + 1;
    }
}

inline void walk_directory(const Platform& platform, const Bytes& path, const Bytes& prefix,
                           std::size_t depth, std::size_t& remaining, Names& result)
{
    constexpr std::size_t depth_limit = 64;
    Names children;
    const auto error = platform.read_directory(path, children, depth == depth_limit ? 0 : remaining);
    if (error == std::errc::value_too_large)
        throw std::runtime_error(depth == depth_limit ? "walk depth limit exceeded (64)" :
                                                        "walk entry limit exceeded (4096)");
    if (path_missing(error))
        throw std::runtime_error("path not found: " + prefix);
    if (error)
        throw std::runtime_error("could not read directory: " + prefix);
    // Reserve room for these children before descending into any one of them.
    remaining -= children.size();
    std::sort(children.begin(), children.end());
    for (const auto& child : children)
    {
        if (!valid_child(child))
            throw std::runtime_error("invalid relative path");
        const auto relative = prefix.empty() ? child : child_path(prefix, child);
        const auto kind = checked_kind(platform, path, child, relative);
        result.push_back(relative);
        if (kind == std::filesystem::file_type::directory)
            walk_directory(platform, child_path(path, child), relative, depth + 1, remaining, result);
    }
}

inline Result failure(const Cli& config, int status, const Bytes& message)
{
    return {{}, config.name + ": " + message + '\n', status};
}

template<class Args, class Run>
Result invoke(const Cli& config, const Args& args, const Platform& platform, Run& run)
{
    try
    {
        Input input;
        input.platform = &platform;
        std::optional<std::string_view> path;
        bool options = true;
        for (const std::string_view arg : args)
        {
            if (options && arg == "--")
                options = false;
            else if (options && arg.size() > 1 && arg.starts_with('-'))
            {
                if (std::find(config.all_options.begin(), config.all_options.end(), arg) ==
                    config.all_options.end())
                    return failure(config, 2, "unknown option " + Bytes(arg));
                input.all = true;
            }
            else
            {
                if (!config.directory || path)
                    return failure(config, 2, "unexpected argument " + Bytes(arg));
                path = arg;
            }
        }

        if (config.directory)
        {
            if (!path)
            {
                if (!config.directory->default_path)
                    return failure(config, 2, "missing argument " + config.directory->name);
                path = *config.directory->default_path;
            }
            input.directory = *path;
            input.names = {".", ".."};
            const auto error = platform.read_directory(*input.directory, input.names);
            if (path_missing(error))
                return failure(config, 1, "directory not found: " + *input.directory);
            if (error)
                return failure(config, 1, "could not read directory: " + *input.directory);
        }
        if (config.stdin_enabled)
            input.bytes = platform.stdin_bytes();

        return {run(input), {}, 0};
    }
    catch (const std::exception& error)
    {
        return failure(config, 1, error.what());
    }
}

inline bool write_bytes(const Bytes& bytes, std::FILE* stream)
{
    if (bytes.empty())
        return true;
    const auto written = std::fwrite(bytes.data(), 1, bytes.size(), stream);
    const auto flush = std::fflush(stream);
    return written == bytes.size() && flush == 0;
}
}

inline Names walk(const Input& input)
{
    const auto& platform = detail::directory_platform(input);
    Names result;
    std::size_t remaining = 4096;
    detail::walk_directory(platform, *input.directory, {}, 0, remaining, result);
    return sort(std::move(result));
}

inline Bytes file_kind(const Input& input, const Bytes& relative)
{
    using Type = std::filesystem::file_type;
    switch (detail::relative_kind(input, relative))
    {
        case Type::regular: return "file";
        case Type::directory: return "directory";
        case Type::symlink: return "symlink";
        default: return "other";
    }
}

inline Count file_size(const Input& input, const Bytes& relative)
{
    if (detail::relative_kind(input, relative) != std::filesystem::file_type::regular)
        throw std::runtime_error("not a regular file: " + relative);
    std::error_code error;
    const auto size = input.platform->file_size(detail::child_path(*input.directory, relative), error);
    if (detail::path_missing(error))
        throw std::runtime_error("path not found: " + relative);
    if (error)
        throw std::runtime_error("could not read file size: " + relative);
    return size;
}

template<class Run>
Result simulate(const Cli& config, const Invocation& invocation, Run run)
{
    const detail::FixturePlatform platform(invocation);
    return detail::invoke(config, invocation.args, platform, run);
}

template<class Run>
int cli(const Cli& config, int argc, char** argv, Run run)
{
    std::span<char*> args;
    if (argc > 1)
        args = {argv + 1, static_cast<std::size_t>(argc - 1)};
    const detail::HostPlatform platform;
    const auto result = detail::invoke(config, args, platform, run);
    if (!detail::write_bytes(result.stdout_bytes, stdout))
    {
        detail::write_bytes(detail::failure(config, 1, "could not write stdout").stderr_bytes, stderr);
        return 1;
    }
    if (!detail::write_bytes(result.stderr_bytes, stderr))
        return 1;
    return result.status;
}

inline Input read_input(Source source, int argc, char** argv)
{
    Input input;
    if (source == Source::stdin_bytes)
    {
        if (argc != 1)
            throw std::runtime_error("expected no arguments");
        input.bytes = detail::read_stdin();
        return input;
    }
    std::filesystem::path path = ".";
    bool positional = false;
    bool options = true;
    for (int i = 1; i < argc; ++i)
    {
        const std::string_view arg = argv[i];
        if (options && arg == "--")
            options = false;
        else if (options && (arg == "-a" || arg == "--all"))
            input.all = true;
        else if ((options && arg.starts_with('-')) || positional)
            throw std::runtime_error("expected [-a|--all] [--] [directory]");
        else
        {
            path = argv[i];
            positional = true;
        }
    }
    input.names = {".", ".."};
    for (const auto& entry : std::filesystem::directory_iterator(path))
        input.names.push_back(entry.path().filename().string());
    return input;
}

template<class Run>
int cli(Source source, int argc, char** argv, Run run)
{
    try
    {
        const auto output = run(read_input(source, argc, argv));
        const auto written = std::fwrite(output.data(), 1, output.size(), stdout);
        const auto flush = std::fflush(stdout);
        if (written != output.size() || flush != 0)
            throw std::runtime_error("could not write stdout");
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << argv[0] << ": " << error.what() << '\n';
        return 1;
    }
}
}
#endif
