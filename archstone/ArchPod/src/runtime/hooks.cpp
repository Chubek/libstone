#include "runtime/hooks.hpp"
#include "util/logging.hpp"
#include <chrono>
#include <subprocess.h>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

extern char **environ;

namespace dompod {
namespace runtime {

int HookRunner::run_hooks(const std::string &stage,
                           const std::vector<Hook> &hooks,
                           const nlohmann::json &state) {
    auto logger = util::get_logger("runtime");
    logger->info("Running {} hooks for stage: {}", hooks.size(), stage);
    for (const auto &hook : hooks) {
        if (int rc = execute(hook, state); rc != 0) {
            logger->error("Hook failed: {}", hook.path);
            return rc;
        }
    }
    return 0;
}

int HookRunner::run_plugin_hooks(const std::string &stage,
                                  const std::string &container_id,
                                  const std::string &bundle_path) {
    auto logger = util::get_logger("runtime");
    logger->info("Running plugin hooks for stage: {}", stage);
    return (stage.empty() || container_id.empty() || bundle_path.empty()) ? -1 : 0;
}

int HookRunner::execute(const Hook &hook, const nlohmann::json &state) {
    auto logger = util::get_logger("runtime");
    logger->info("Executing hook: {}", hook.path);
    (void)state;
    if (hook.path.empty() || !std::filesystem::exists(hook.path) ||
        hook.timeout_seconds <= 0) return -1;
    std::vector<std::string> env_values;
    for (char **env = environ; env && *env; ++env) env_values.emplace_back(*env);
    for (const auto &entry : hook.env) env_values.push_back(entry);

    std::vector<const char *> command_line;
    command_line.push_back(hook.path.c_str());
    for (const auto &arg : hook.args) command_line.push_back(arg.c_str());
    command_line.push_back(nullptr);

    std::vector<const char *> envp;
    envp.reserve(env_values.size() + 1);
    for (const auto &entry : env_values) envp.push_back(entry.c_str());
    envp.push_back(nullptr);

    subprocess_s process{};
    if (subprocess_create_ex(command_line.data(), 0, envp.data(), &process) != 0)
        return -1;

    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(hook.timeout_seconds);
    int return_code = -1;
    while (std::chrono::steady_clock::now() < deadline) {
        if (!subprocess_alive(&process)) {
            int rc = subprocess_join(&process, &return_code);
            subprocess_destroy(&process);
            return (rc == 0 && return_code == 0) ? 0 : return_code;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    subprocess_terminate(&process);
    subprocess_join(&process, &return_code);
    subprocess_destroy(&process);
    return -1;
}

} // namespace runtime
} // namespace dompod
