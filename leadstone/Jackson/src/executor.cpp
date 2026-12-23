#include "dombuild/executor.h"
#include "dombuild/project.h"
#include "dombuild/dep_graph.h"
#include "dombuild/diagnostics.h"
#include "dombuild/bindlet_bridge.h"
#include "dombuild/cache.h"
#include "dombuild/fingerprint.h"
#include "dombuild/hermetic.h"
#include <iostream>
#include <filesystem>
#include <chrono>
#include <thread>
#include <unordered_set>
#include <sys/stat.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
#include <spawn.h>
#include <future>
#include <unordered_map>
#include <cerrno>
#include <cstring>
#include <sstream>
#include <iomanip>
#include <algorithm>
#include <fstream>

extern char **environ;

namespace dombuild {

namespace fs = std::filesystem;

static bool is_absolute_path(const std::string &path) {
    if (path.empty()) return false;
    return path[0] == '/' || (path.size() > 1 && path[1] == ':');
}

static fs::path resolve_path(const std::string &root, const std::string &path) {
    if (path.empty()) return fs::path(root);
    if (is_absolute_path(path)) return fs::path(path);
    return fs::path(root) / fs::path(path);
}

static void ensure_parent_dir(const fs::path &path) {
    std::error_code ec;
    if (path.has_parent_path()) {
        fs::create_directories(path.parent_path(), ec);
    }
}

static StringMap copy_current_environment() {
    StringMap env;
    if (!environ) return env;
    for (char **p = environ; *p; ++p) {
        std::string kv = *p;
        auto eq = kv.find('=');
        if (eq == std::string::npos) continue;
        env[kv.substr(0, eq)] = kv.substr(eq + 1);
    }
    return env;
}

static fs::path resolve_tool(const BuildAction &action, const std::string &root, const StringMap &env) {
    if (action.argv.empty()) return {};
    const fs::path cwd = fs::absolute(action.cwd.empty() ? fs::path(root) : resolve_path(root, action.cwd));
    fs::path tool = action.argv.front();
    if (tool.has_parent_path()) {
        fs::path candidate = tool.is_absolute() ? tool : (cwd / tool);
        return candidate.lexically_normal();
    }
    auto it = env.find("PATH");
    std::istringstream paths(it == env.end() ? "/usr/bin:/bin" : it->second);
    std::string dir;
    while (std::getline(paths, dir, ':')) {
        if (dir.empty()) continue;
        fs::path candidate = fs::path(dir).is_absolute() ? (fs::path(dir) / tool).lexically_normal()
                                                         : (cwd / fs::path(dir) / tool).lexically_normal();
        if (::access(candidate.c_str(), X_OK) == 0) return candidate;
    }
    return cwd / tool;
}

static std::string cache_key_for_action(const BuildAction &action, const std::string &root, const StringMap &env) {
    FingerprintEngine fp;
    std::string data = action.fingerprint();
    for (const auto &input : action.inputs) {
        fs::path ip = resolve_path(root, input);
        data += "|" + ip.string() + ":" + fp.file_fingerprint(ip.string());
    }
    if (!action.depfile.empty()) {
        std::ifstream in(resolve_path(root, action.depfile));
        std::string dependencies((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        auto colon = dependencies.find(':');
        StringList paths;
        std::string token;
        if (colon != std::string::npos) {
            for (size_t i = colon + 1; i < dependencies.size(); ++i) {
                char c = dependencies[i];
                if (c == '\\' && i + 1 < dependencies.size()) {
                    c = dependencies[++i];
                    if (c != '\n' && c != '\r') token += c;
                } else if (std::isspace(static_cast<unsigned char>(c))) {
                    if (!token.empty()) { paths.push_back(token); token.clear(); }
                } else token += c;
            }
            if (!token.empty()) paths.push_back(token);
        }
        std::sort(paths.begin(), paths.end());
        paths.erase(std::unique(paths.begin(), paths.end()), paths.end());
        const auto cwd = action.cwd.empty() ? fs::path(root) : resolve_path(root, action.cwd);
        for (const auto &path : paths) {
            auto input = (cwd / path).lexically_normal();
            data += "|header:" + input.string() + ":" + fp.file_fingerprint(input.string());
        }
    }
    std::vector<std::pair<std::string, std::string>> sorted(env.begin(), env.end());
    std::sort(sorted.begin(), sorted.end());
    for (const auto &kv : sorted) data += "|" + std::to_string(kv.first.size()) + ":" + kv.first + std::to_string(kv.second.size()) + ":" + kv.second;
    if (!action.argv.empty()) {
        const auto tool = resolve_tool(action, root, env);
        data += tool.string() + fp.file_fingerprint(tool.string());
    }
    return fp.string_fingerprint(data);
}

static int run_process(const BuildAction &action,
                       const std::string &project_root,
                       const StringMap &env,
                       bool verbose,
                       DiagnosticEngine &diag) {
    if (action.argv.empty()) {
        diag.error("DBLD-E400", "action has empty argv");
        return -1;
    }

    fs::path cwd = action.cwd.empty() ? fs::path(project_root) : resolve_path(project_root, action.cwd);

    std::vector<char *> argv;
    argv.reserve(action.argv.size() + 1);
    for (const auto &arg : action.argv) {
        argv.push_back(const_cast<char *>(arg.c_str()));
    }
    argv.push_back(nullptr);

    std::vector<std::string> env_storage;
    env_storage.reserve(env.size());
    std::vector<char *> envp;
    envp.reserve(env.size() + 1);
    for (const auto &kv : env) {
        env_storage.push_back(kv.first + "=" + kv.second);
    }
    for (auto &s : env_storage) {
        envp.push_back(const_cast<char *>(s.c_str()));
    }
    envp.push_back(nullptr);

    if (verbose) {
        std::cerr << "[dombuild] cwd=" << cwd.string() << " argv:";
        for (const auto &a : action.argv) std::cerr << " " << a;
        std::cerr << "\n";
    }

    posix_spawn_file_actions_t file_actions;
    posix_spawn_file_actions_init(&file_actions);
    posix_spawn_file_actions_addchdir_np(&file_actions, cwd.c_str());
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&attributes, 0);
    pid_t pid;
    const auto tool = resolve_tool(action, project_root, env);
    int spawn_status = posix_spawn(&pid, tool.c_str(), &file_actions, &attributes, argv.data(), envp.data());
    posix_spawn_file_actions_destroy(&file_actions);
    posix_spawnattr_destroy(&attributes);
    if (spawn_status) {
        diag.error("DBLD-E401", "cannot start action: " + std::string(std::strerror(spawn_status)));
        return -1;
    }

    const auto timeout_ms = action.timeout > 0.0
                                 ? std::chrono::milliseconds(static_cast<int64_t>(action.timeout * 1000.0))
                                 : std::chrono::milliseconds(0);

    int status = 0;
    if (timeout_ms.count() <= 0) {
        if (::waitpid(pid, &status, 0) == -1) {
            diag.error("DBLD-E402", "waitpid() failed");
            return -1;
        }
    } else {
        const auto deadline = std::chrono::steady_clock::now() + timeout_ms;
        while (true) {
            pid_t rc = ::waitpid(pid, &status, WNOHANG);
            if (rc == pid) break;
            if (rc == -1) {
                diag.error("DBLD-E402", "waitpid() failed");
                return -1;
            }
            if (std::chrono::steady_clock::now() >= deadline) {
                ::kill(-pid, SIGKILL);
                ::waitpid(pid, &status, 0);
                diag.error("DBLD-E403", "action timed out");
                return -1;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }

    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    if (WIFSIGNALED(status)) {
        return 128 + WTERMSIG(status);
    }
    return -1;
}

Executor::Executor(Project &project, BindletBridge &bridge, DiagnosticEngine &diag)
    : project_(project), bridge_(bridge), diag_(diag) {}

Executor::~Executor() = default;

bool Executor::build(const StringList &target_names) {
    project_.materialize_targets();

    if (!resolve_dependencies(target_names)) {
        diag_.error("DBLD-E001", "failed to resolve dependencies");
        return false;
    }

    auto order = dep_graph_->topological_sort();

    std::unordered_set<std::string> needed;
    {
        std::vector<std::string> stack;
        if (target_names.empty()) {
            for (const auto &t : project_.targets()) stack.push_back(t.name);
        } else {
            stack.assign(target_names.begin(), target_names.end());
        }

        while (!stack.empty()) {
            auto cur = stack.back();
            stack.pop_back();
            if (needed.insert(cur).second) {
                auto *node = dep_graph_->find_node(cur);
                if (!node) continue;
                for (const auto &dep : node->dependencies) {
                    stack.push_back(dep);
                }
            }
        }
    }

    if (dry_run_) {
        std::unordered_set<std::string> generated;
        for (const auto &name : order) {
            if (!needed.count(name)) continue;
            std::cout << "[dry-run] target " << name << "\n";
            diag_.set_target(name);
            for (const auto &action : dep_graph_->find_node(name)->target.actions) {
                HermeticChecker hermetic;
                hermetic.set_policy(project_.hermetic_policy());
                StringMap env = hermetic.is_clean_environment() ? hermetic.build_clean_environment() : copy_current_environment();
                for (const auto &kv : action.env) env[kv.first] = kv.second;
                if (!hermetic.validate_environment(env)) {
                    diag_.error("DBLD-E407", "invalid action environment");
                    return false;
                }
                if (action.argv.empty()) {
                    diag_.error("DBLD-E400", "action has empty argv");
                    return false;
                }
                for (const auto &input : action.inputs) {
                    auto path = resolve_path(project_.effective_root(), input).lexically_normal().string();
                    if (!generated.count(path) && !fs::is_regular_file(path)) {
                        diag_.error("DBLD-E405", "declared input is missing: " + input);
                        return false;
                    }
                }
                std::cout << "  cwd=" << std::quoted(resolve_path(project_.effective_root(), action.cwd).string()) << " argv:";
                for (const auto &arg : action.argv) std::cout << " " << std::quoted(arg);
                std::cout << "\n";
                std::vector<std::pair<std::string, std::string>> overrides(action.env.begin(), action.env.end());
                std::sort(overrides.begin(), overrides.end());
                for (const auto &kv : overrides)
                    std::cout << "  env " << kv.first << "=" << std::quoted(kv.second) << "\n";
                for (const auto &output : action.outputs)
                    generated.insert(resolve_path(project_.effective_root(), output).lexically_normal().string());
            }
        }
        return true;
    }

    std::unordered_map<std::string, bool> finished;
    bool success = true;
    while (finished.size() < needed.size()) {
        StringList ready;
        for (const auto &name : order) {
            if (!needed.count(name) || finished.count(name)) continue;
            auto *node = dep_graph_->find_node(name);
            bool waiting = false, blocked = false;
            for (const auto &dep : node->dependencies) {
                if (!finished.count(dep)) waiting = true;
                else if (!finished[dep]) blocked = true;
            }
            if (waiting) continue;
            if (blocked) { finished[name] = false; success = false; continue; }
            ready.push_back(name);
            if (ready.size() >= static_cast<size_t>(std::max(1, jobs_))) break;
        }
        if (ready.empty()) {
            if (finished.size() == needed.size()) break;
            diag_.error("DBLD-E002", "no schedulable targets"); return false;
        }
        using Result = std::pair<bool, std::unique_ptr<DiagnosticEngine>>;
        std::vector<std::future<Result>> tasks;
        for (const auto &name : ready) {
            tasks.push_back(std::async(std::launch::async, [&, name]() -> Result {
                auto local = std::make_unique<DiagnosticEngine>();
                local->set_target(name);
                Executor worker(project_, bridge_, *local);
                worker.set_cache(cache_); worker.set_verbose(verbose_);
                bool ok = worker.execute_actions(dep_graph_->find_node(name)->target.actions);
                if (!ok) local->error("DBLD-E002", "build failed for target '" + name + "'");
                return {ok, std::move(local)};
            }));
        }
        for (size_t i = 0; i < tasks.size(); ++i) {
            auto result = tasks[i].get();
            finished[ready[i]] = result.first;
            success = success && result.first;
            diag_.append(*result.second);
        }
        if (!success && !keep_going_) return false;
    }
    return success;
}

bool Executor::build_default() {
    if (project_.default_targets().empty()) {
        StringList all;
        for (const auto &t : project_.targets()) all.push_back(t.name);
        return build(all);
    }
    return build(project_.default_targets());
}

bool Executor::resolve_dependencies(const StringList &target_names) {
    dep_graph_ = std::make_unique<DependencyGraph>();

    for (const auto &target : project_.targets()) {
        dep_graph_->add_node(target);
    }

    // Validate that all dependencies refer to known targets.
    for (const auto &kv : dep_graph_->nodes()) {
        for (const auto &dep : kv.second.dependencies) {
            if (!dep_graph_->find_node(dep)) {
                diag_.set_target(kv.first);
                diag_.error("DBLD-E003", "unknown dependency target '" + dep + "'");
                return false;
            }
        }
    }

    // Validate requested targets.
    for (const auto &t : target_names) {
        if (!t.empty() && !dep_graph_->find_node(t)) {
            diag_.error("DBLD-E003", "unknown target '" + t + "'");
            return false;
        }
    }

    if (dep_graph_->has_cycle()) {
        diag_.error("DBLD-E003", "dependency cycle detected");
        return false;
    }

    return true;
}

bool Executor::execute_actions(const std::vector<BuildAction> &actions) {
    for (const auto &action : actions) {
        if (!execute_action(action)) {
            return false;
        }
    }
    return true;
}

bool Executor::execute_action(const BuildAction &action) {
    const std::string root = project_.effective_root();

    diag_.set_action(action.kind);

    HermeticChecker hermetic;
    hermetic.set_policy(project_.hermetic_policy());
    StringMap env = hermetic.is_clean_environment() ? hermetic.build_clean_environment() : copy_current_environment();
    for (const auto &kv : action.env) env[kv.first] = kv.second;
    if (!hermetic.validate_environment(env)) { diag_.error("DBLD-E407", "invalid action environment"); return false; }
    for (const auto &input : action.inputs) {
        if (!fs::is_regular_file(resolve_path(root, input))) {
            diag_.error("DBLD-E405", "declared input is missing: " + input); return false;
        }
    }

    for (const auto &out : action.outputs) {
        ensure_parent_dir(resolve_path(root, out));
    }

    if (cache_ && cache_->is_enabled() && !action.outputs.empty()) {
        const std::string key = cache_key_for_action(action, root, env);
        dombuild_fingerprint_t fp{};
        fp.hash = const_cast<char *>(key.c_str());
        bool found = false;
        if (cache_->lookup(fp, found) && found) {
            if (verbose_) {
                std::cerr << "[dombuild] cache hit for action\n";
            }
            return true;
        }
    }

    int rc = run_process(action, root, env, verbose_, diag_);
    if (rc != 0) {
        diag_.error("DBLD-E004", "action failed with exit code " + std::to_string(rc));
        return false;
    }
    for (const auto &output : action.outputs) {
        if (!fs::is_regular_file(resolve_path(root, output))) {
            diag_.error("DBLD-E406", "action did not produce declared output: " + output); return false;
        }
    }

    if (cache_ && cache_->is_enabled()) {
        const std::string key = cache_key_for_action(action, root, env);
        dombuild_fingerprint_t fp{};
        fp.hash = const_cast<char *>(key.c_str());
        std::vector<std::string> outputs;
        outputs.reserve(action.outputs.size());
        for (const auto &out : action.outputs) {
            outputs.push_back(resolve_path(root, out).string());
        }
        cache_->store(fp, outputs);
    }
    return true;
}

bool Executor::is_stale(const BuildTarget &target) {
    const std::string root = project_.effective_root();

    if (target.outputs.empty() && target.actions.empty()) {
        return true;
    }

    auto mtime = [](const fs::path &p, bool &ok) -> std::chrono::nanoseconds {
        std::error_code ec;
        auto t = fs::last_write_time(p, ec);
        if (ec) {
            ok = false;
            return {};
        }
        ok = true;
        return t.time_since_epoch();
    };

    for (const auto &action : target.actions) {
        std::chrono::nanoseconds oldest_output{};
        bool output_set = false;

        const auto &outputs = !action.outputs.empty() ? action.outputs : target.outputs;
        if (outputs.empty()) {
            return true;
        }

        for (const auto &out : outputs) {
            bool ok = true;
            auto t = mtime(resolve_path(root, out), ok);
            if (!ok) return true;
            if (!output_set || t < oldest_output) {
                oldest_output = t;
                output_set = true;
            }
        }

        std::chrono::nanoseconds newest_input{};
        bool input_set = false;
        for (const auto &in : action.inputs) {
            bool ok = true;
            auto t = mtime(resolve_path(root, in), ok);
            if (!ok) return true;
            if (!input_set || t > newest_input) {
                newest_input = t;
                input_set = true;
            }
        }

        if (input_set && output_set && newest_input > oldest_output) {
            return true;
        }

    }

    for (const auto &out : target.outputs) {
        if (!fs::exists(resolve_path(root, out))) return true;
    }

    return false;
}

const std::vector<dombuild_diagnostic_t> &Executor::diagnostics() const {
    return diag_.diagnostics();
}

} // namespace dombuild
