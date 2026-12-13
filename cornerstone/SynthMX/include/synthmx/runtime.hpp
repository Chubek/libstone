#ifndef SYNTHMX_RUNTIME_HPP
#define SYNTHMX_RUNTIME_HPP

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace smx
{
using Bytes = std::string;
using Names = std::vector<std::string>;
using Count = std::uint64_t;
struct Input
{
    Bytes bytes;
    Names names;
    bool all = false;
};
enum class Source { stdin_bytes, directory };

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

inline Input read_input(Source source, int argc, char** argv)
{
    Input input;
    if (source == Source::stdin_bytes)
    {
        if (argc != 1)
            throw std::runtime_error("expected no arguments");
        char block[8192];
        while (const auto count = std::fread(block, 1, sizeof block, stdin))
            input.bytes.append(block, count);
        if (std::ferror(stdin))
            throw std::runtime_error("could not read stdin");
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
