#pragma once

#include "archbox.h"

#include <array>
#include <filesystem>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace archbox {

class Error : public std::runtime_error {
public:
    Error(archbox_error code, const char *message)
        : std::runtime_error(message), code_(code) {}

    [[nodiscard]] archbox_error code() const noexcept { return code_; }

private:
    archbox_error code_;
};

using Exit = archbox_exit_status;

inline Exit run(std::span<const std::string> arguments,
                const std::filesystem::path &project_directory = {},
                bool allow_addons = true)
{
    archbox_options options = ARCHBOX_OPTIONS_INIT;
    options.flags = allow_addons ? 0u : static_cast<uint32_t>(ARCHBOX_DISABLE_ADDONS);
    if (project_directory.native().find('\0') != std::string::npos)
        throw Error(ARCHBOX_INVALID_ARGUMENT, "project directory contains NUL");
    if (!project_directory.empty())
        options.project_directory = project_directory.c_str();

    std::vector<const char *> argv;
    argv.reserve(arguments.size() + 1);
    for (const auto &argument : arguments) {
        if (argument.find('\0') != std::string::npos)
            throw Error(ARCHBOX_INVALID_ARGUMENT, "command argument contains NUL");
        argv.push_back(argument.c_str());
    }
    argv.push_back(nullptr);

    Exit status{};
    std::array<char, 1024> diagnostic{};
    auto result = archbox_run(&options, argv.data(), &status, diagnostic.data(), diagnostic.size());
    if (result != ARCHBOX_OK)
        throw Error(result, diagnostic.data());
    return status;
}

inline void initialize_local(const std::filesystem::path &project_directory = {})
{
    if (project_directory.native().find('\0') != std::string::npos)
        throw Error(ARCHBOX_INVALID_ARGUMENT, "project directory contains NUL");
    std::array<char, 1024> diagnostic{};
    auto result = archbox_init_local(project_directory.empty() ? nullptr : project_directory.c_str(),
                                     diagnostic.data(), diagnostic.size());
    if (result != ARCHBOX_OK)
        throw Error(result, diagnostic.data());
}

} // namespace archbox
