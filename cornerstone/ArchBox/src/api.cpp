#include "archbox/archbox.h"
#include "runtime.hpp"

#include <algorithm>
#include <cstring>
#include <stdexcept>

#include <unistd.h>

namespace {

archbox_error report(archbox_error code, const char *message, char *out, size_t capacity) noexcept
{
    if (out && capacity != 0) {
        size_t length = std::min(capacity - 1, std::strlen(message));
        std::memmove(out, message, length);
        out[length] = '\0';
    }
    return code;
}

archbox::fs::path project_path(const char *project)
{
    if (project && !*project)
        throw std::invalid_argument("project directory must not be empty");
    auto path = project ? archbox::fs::path(project) : archbox::fs::current_path();
    if (!archbox::fs::is_directory(path))
        throw std::invalid_argument("project directory does not exist: " + path.string());
    return archbox::fs::absolute(path);
}

void validate(const archbox::Settings &settings)
{
    if (settings.backend != "namespace" && settings.backend != "ebpf")
        throw std::invalid_argument("backend must be namespace or ebpf");
    if (settings.network != "none" && settings.network != "host" && settings.network != "filter")
        throw std::invalid_argument("network mode must be none, host, or filter");
    if (settings.network == "filter" && settings.backend != "ebpf")
        throw std::invalid_argument("filtered networking requires the ebpf backend");
    if (settings.network != "filter" && (!settings.whitelist.empty() || !settings.blacklist.empty()))
        throw std::invalid_argument("network address lists require filtered networking");
    if (settings.backend != "ebpf" && !settings.bpf_plugins.empty())
        throw std::invalid_argument("eBPF plugins require the ebpf backend");
    if (!settings.proxy.empty() && settings.network == "none")
        throw std::invalid_argument("proxy requires network access");
    for (const auto &entry : settings.environment) {
        auto separator = entry.find('=');
        if (separator == 0 || separator == std::string::npos || entry.find('\0') != std::string::npos)
            throw std::invalid_argument("environment entries must use NAME=VALUE");
    }
}

} // namespace

unsigned archbox_abi_version(void)
{
    return ARCHBOX_ABI_VERSION;
}

archbox_error archbox_run(const archbox_options *options, const char *const *argv,
                          archbox_exit_status *status, char *diagnostic, size_t capacity)
{
    if (!argv || !argv[0] || !argv[0][0] || !status)
        return report(ARCHBOX_INVALID_ARGUMENT, "expected a command and an exit status output",
                      diagnostic, capacity);
    if (options && (options->size < sizeof(archbox_options) ||
                    (options->flags & ~static_cast<uint32_t>(ARCHBOX_DISABLE_ADDONS))))
        return report(ARCHBOX_INVALID_ARGUMENT, "invalid options size or flags", diagnostic, capacity);
    if (getuid() != geteuid() || getgid() != getegid())
        return report(ARCHBOX_LAUNCH_ERROR, "set-ID launchers are not supported", diagnostic, capacity);

    archbox_error stage = ARCHBOX_CONFIG_ERROR;
    try {
        auto paths = archbox::resolve_paths(project_path(options ? options->project_directory : nullptr));
        auto settings = archbox::load_settings(paths);
        if (options && (options->flags & ARCHBOX_DISABLE_ADDONS)) {
            if (!settings.script.empty() || !settings.extensions.empty() ||
                !settings.plugins.empty() || !settings.bpf_plugins.empty())
                throw std::invalid_argument("configuration requests disabled add-ons");
        } else {
            archbox::apply_scripts(settings, paths);
            archbox::apply_native_plugins(settings, paths);
        }
        validate(settings);
        stage = ARCHBOX_LAUNCH_ERROR;
        auto exit = archbox::launch(settings, paths, argv);
        *status = {exit.exit_code, exit.signal};
        return report(ARCHBOX_OK, "", diagnostic, capacity);
    } catch (const std::system_error &error) {
        if (archbox::is_exec_error(error.code())) {
            stage = error.code() == std::errc::no_such_file_or_directory
                ? ARCHBOX_COMMAND_NOT_FOUND : ARCHBOX_COMMAND_NOT_EXECUTABLE;
        }
        return report(stage, error.what(), diagnostic, capacity);
    } catch (const std::exception &error) {
        return report(stage, error.what(), diagnostic, capacity);
    } catch (...) {
        return report(stage, "unknown ArchBox error", diagnostic, capacity);
    }
}

archbox_error archbox_init_local(const char *project_directory, char *diagnostic, size_t capacity)
{
    try {
        archbox::init_local(project_path(project_directory));
        return report(ARCHBOX_OK, "", diagnostic, capacity);
    } catch (const std::exception &error) {
        return report(ARCHBOX_CONFIG_ERROR, error.what(), diagnostic, capacity);
    } catch (...) {
        return report(ARCHBOX_CONFIG_ERROR, "unknown ArchBox error", diagnostic, capacity);
    }
}
