#include "cli/app.hpp"
#include "cli/commands/build.hpp"
#include "compose/compose_engine.hpp"
#include "compose/compose_parser.hpp"
#include "config/config.hpp"
#include "image/distribution.hpp"
#include "image/storage.hpp"
#include "runtime/container.hpp"
#include "runtime/process.hpp"
#include "util/file.hpp"
#include "util/logging.hpp"
#include "util/string.hpp"

#include <mpc.h>

#include <algorithm>
#include <cerrno>
#include <cctype>
#include <csignal>
#include <cstdlib>
#include <initializer_list>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <sys/wait.h>
#include <thread>

#include <nlohmann/json.hpp>

namespace {

struct GlobalOptions {
    bool debug = false;
    bool help = false;
    bool version = false;
    std::string config_path;
    std::string data_root;
    std::size_t command_index = std::string::npos;
};

std::string sanitize_name(std::string value) {
    for (char &ch : value) {
        if (!(std::isalnum(static_cast<unsigned char>(ch)) || ch == '.' || ch == '_' || ch == '-'))
            ch = '-';
    }
    if (value.empty()) value = "dompod-container";
    return value;
}

dompod::config::DompodConfig load_config(const dompod::cli::AppConfig &app_config) {
    auto config = app_config.config_path.empty()
        ? dompod::config::DompodConfig::load_default()
        : dompod::config::DompodConfig::load(app_config.config_path);
    if (!app_config.data_root.empty()) config.data_root = app_config.data_root;
    if (const char *run_root = std::getenv("DOMPOD_RUN_ROOT"); run_root && *run_root)
        config.run_root = run_root;
    if (const char *data_root = std::getenv("DOMPOD_DATA_ROOT"); data_root && *data_root)
        config.data_root = data_root;
    return config;
}

std::string container_dir(const dompod::config::DompodConfig &config, const std::string &id) {
    return config.run_root + "/" + id;
}

std::string container_state_path(const dompod::config::DompodConfig &config, const std::string &id) {
    return container_dir(config, id) + "/state.json";
}

nlohmann::json load_state(const dompod::config::DompodConfig &config, const std::string &id) {
    auto content = dompod::util::read_file(container_state_path(config, id));
    if (content.empty()) return {};
    try {
        return nlohmann::json::parse(content);
    } catch (...) {
        return {};
    }
}

int container_status(const nlohmann::json &state) {
    return state.value("status", static_cast<int>(dompod::runtime::ContainerState::Creating));
}

std::string status_name(int status) {
    switch (static_cast<dompod::runtime::ContainerState>(status)) {
        case dompod::runtime::ContainerState::Creating: return "creating";
        case dompod::runtime::ContainerState::Created: return "created";
        case dompod::runtime::ContainerState::Running: return "running";
        case dompod::runtime::ContainerState::Paused: return "paused";
        case dompod::runtime::ContainerState::Stopped: return "stopped";
        case dompod::runtime::ContainerState::Deleted: return "deleted";
    }
    return "unknown";
}

bool is_known_command(const std::string &token) {
    static const std::vector<std::string> commands = {
        "build", "compose", "exec", "images", "kill", "login", "logout",
        "logs", "ps", "pull", "push", "rm", "rmi", "run", "stop", "system"
    };
    return std::find(commands.begin(), commands.end(), token) != commands.end();
}

bool is_known_compose_subcommand(const std::string &token) {
    return token == "up" || token == "down" || token == "ps" || token == "logs" || token == "build";
}

bool is_option_like(const std::string &token) {
    return !token.empty() && token.front() == '-' && token != "-";
}

std::string join_tokens(const std::vector<std::string> &tokens) {
    std::ostringstream out;
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        if (i != 0) out << '\n';
        out << tokens[i];
    }
    return out.str();
}

bool validate_cli_tokens(const std::vector<std::string> &tokens) {
    if (tokens.empty()) return true;
    mpc_parser_t *Token = mpc_new("token");
    mpc_parser_t *Tokens = mpc_new("tokens");
    auto *err = mpca_lang(
        MPCA_LANG_DEFAULT,
        " token  : /[^ \\t\\r\\n]+/; "
        " tokens : /^/ <token>* /$/; ",
        Token, Tokens, NULL);
    if (err != NULL) {
        char *msg = mpc_err_string(err);
        std::cerr << "dompod: parser setup failed: " << (msg ? msg : "unknown error") << std::endl;
        std::free(msg);
        mpc_err_delete(err);
        mpc_cleanup(2, Token, Tokens);
        return false;
    }

    const auto input = join_tokens(tokens);
    mpc_result_t result;
    const int ok = mpc_parse("<argv>", input.c_str(), Tokens, &result);
    if (!ok) {
        char *msg = mpc_err_string(result.error);
        std::cerr << "dompod: " << (msg ? msg : "invalid command line") << std::endl;
        std::free(msg);
        mpc_err_delete(result.error);
        mpc_cleanup(2, Token, Tokens);
        return false;
    }

    mpc_ast_delete(static_cast<mpc_ast_t *>(result.output));
    mpc_cleanup(2, Token, Tokens);
    return true;
}

bool has_flag(const std::vector<std::string> &tokens, const std::string &flag) {
    return std::find(tokens.begin(), tokens.end(), flag) != tokens.end();
}

bool has_flag(const std::vector<std::string> &tokens,
              std::initializer_list<const char *> flags) {
    for (const auto *flag : flags) {
        if (has_flag(tokens, flag)) return true;
    }
    return false;
}

std::string option_value(const std::vector<std::string> &tokens,
                         const std::vector<std::string> &flags) {
    for (std::size_t i = 0; i + 1 < tokens.size(); ++i) {
        if (std::find(flags.begin(), flags.end(), tokens[i]) != flags.end())
            return tokens[i + 1];
    }
    return {};
}

std::vector<std::string> option_values(const std::vector<std::string> &tokens,
                                       const std::vector<std::string> &flags) {
    std::vector<std::string> out;
    for (std::size_t i = 0; i + 1 < tokens.size(); ++i) {
        if (std::find(flags.begin(), flags.end(), tokens[i]) != flags.end())
            out.push_back(tokens[i + 1]);
    }
    return out;
}

std::vector<std::string> positional_tokens(const std::vector<std::string> &tokens,
                                           const std::vector<std::string> &value_opts = {}) {
    std::vector<std::string> out;
    bool skip_next = false;
    bool positional_mode = false;
    for (const auto &token : tokens) {
        if (skip_next) {
            skip_next = false;
            continue;
        }
        if (!positional_mode && token == "--") {
            positional_mode = true;
            continue;
        }
        if (!positional_mode && std::find(value_opts.begin(), value_opts.end(), token) != value_opts.end()) {
            skip_next = true;
            continue;
        }
        if (!positional_mode && is_option_like(token)) continue;
        out.push_back(token);
    }
    return out;
}

void print_help() {
    std::cout
        << "DomPOD - OCI-compatible container runtime\n"
        << "Usage: dompod [global options] <command> [options]\n\n"
        << "Global options:\n"
        << "  --version\n"
        << "  -D, --debug\n"
        << "  -c, --config <path>\n"
        << "  --data-root <path>\n\n"
        << "Commands:\n"
        << "  build, compose, exec, images, kill, login, logout, logs,\n"
        << "  ps, pull, push, rm, rmi, run, stop, system prune\n";
}

int print_images(const dompod::config::DompodConfig &config, const std::string &format,
                 const std::string &filter, bool quiet, bool all) {
    (void)all;
    dompod::image::Storage storage(config.data_root + "/images");
    auto images = storage.list_images();
    if (!filter.empty()) {
        std::vector<std::string> filtered;
        for (const auto &img : images) {
            if (img.find(filter) != std::string::npos) filtered.push_back(img);
        }
        images = std::move(filtered);
    }
    if (format == "json") {
        nlohmann::json out = nlohmann::json::array();
        for (const auto &img : images) out.push_back(img);
        std::cout << out.dump(2) << std::endl;
        return 0;
    }
    if (quiet) {
        for (const auto &img : images) std::cout << img << '\n';
        return 0;
    }
    std::cout << "IMAGE\n";
    for (const auto &img : images) std::cout << img << '\n';
    return 0;
}

int print_containers(const dompod::config::DompodConfig &config, bool all, const std::string &format,
                     bool quiet) {
    std::error_code ec;
    nlohmann::json rows = nlohmann::json::array();
    if (!std::filesystem::exists(config.run_root, ec)) return 0;
    for (const auto &entry : std::filesystem::directory_iterator(config.run_root, ec)) {
        if (!entry.is_directory()) continue;
        auto state = load_state(config, entry.path().filename().string());
        if (state.empty()) continue;
        const auto status = container_status(state);
        if (!all && status != static_cast<int>(dompod::runtime::ContainerState::Running)) continue;
        if (format == "json") {
            rows.push_back(state);
            continue;
        }
        if (quiet) {
            std::cout << state.value("id", entry.path().filename().string()) << '\n';
            continue;
        }
        std::cout << state.value("id", entry.path().filename().string())
                  << " " << status_name(status)
                  << " " << state.value("pid", 0)
                  << '\n';
    }
    if (format == "json") std::cout << rows.dump(2) << std::endl;
    return 0;
}

int remove_containers(const dompod::config::DompodConfig &config,
                      const std::vector<std::string> &ids, bool force) {
    for (const auto &id : ids) {
        auto state = load_state(config, id);
        if (state.empty()) return -1;
        if (!force && container_status(state) == static_cast<int>(dompod::runtime::ContainerState::Running))
            return -1;
        dompod::runtime::ContainerSpec spec;
        spec.id = id;
        dompod::runtime::Container container(spec);
        if (container.delete_container(force) != 0) return -1;
    }
    return 0;
}

int stop_containers(const dompod::config::DompodConfig &config,
                    const std::vector<std::string> &ids, int signal) {
    (void)config;
    for (const auto &id : ids) {
        dompod::runtime::ContainerSpec spec;
        spec.id = id;
        dompod::runtime::Container container(spec);
        if (container.stop(signal) != 0) return -1;
    }
    return 0;
}

int kill_containers(const dompod::config::DompodConfig &config,
                    const std::vector<std::string> &ids, int signal) {
    (void)config;
    for (const auto &id : ids) {
        dompod::runtime::ContainerSpec spec;
        spec.id = id;
        dompod::runtime::Container container(spec);
        if (container.kill(signal) != 0) return -1;
    }
    return 0;
}

int run_container(const dompod::config::DompodConfig &config,
                  const std::string &image,
                  const std::vector<std::string> &command,
                  const std::string &name,
                  const std::vector<std::string> &env,
                  const std::string &workdir,
                  bool rm,
                  bool detach,
                  bool terminal) {
    auto id = sanitize_name(name.empty() ? image : name);
    if (id.empty()) return -1;

    dompod::runtime::ContainerSpec spec;
    spec.id = id;
    spec.bundle_path = config.data_root + "/images/" + image;
    spec.rootfs_path = config.data_root + "/images/" + image;
    spec.command = command.empty() ? std::vector<std::string>{"/bin/sh"} : command;
    spec.env = env;
    spec.cwd = workdir.empty() ? std::filesystem::current_path().string() : workdir;
    spec.terminal = terminal;
    spec.detached = detach;
    dompod::runtime::Container container(spec);
    if (container.create() != 0) return -1;
    if (container.start() != 0) return -1;

    if (detach) return 0;

    int status = 0;
    while (::waitpid(container.pid(), &status, 0) < 0 && errno == EINTR) {}
    const int rc = WIFEXITED(status) ? WEXITSTATUS(status)
        : (WIFSIGNALED(status) ? 128 + WTERMSIG(status) : -1);
    if (rm) {
        container.delete_container(true);
    } else {
        container.stop(0);
    }
    return rc;
}

int exec_in_container(const dompod::config::DompodConfig &config,
                      const std::string &id,
                      const std::vector<std::string> &command,
                      const std::vector<std::string> &env,
                      const std::string &workdir) {
    auto state = load_state(config, id);
    if (state.empty() || command.empty()) return -1;
    dompod::runtime::ProcessRunner runner(dompod::runtime::ProcessSpec{
        command, env, workdir.empty() ? state.value("cwd", std::string{}) : workdir, false, "", 0, 0
    });
    if (runner.run() != 0) return -1;
    return runner.wait();
}

int compose_action(const std::string &action, const std::string &file,
                   const std::vector<std::string> &services) {
    auto path = file.empty() ? "pod-compose.yaml" : file;
    auto text = dompod::util::read_file(path);
    if (text.empty()) return -1;
    dompod::compose::ComposeParser parser;
    auto compose_file = parser.parse_string(text);
    dompod::compose::ComposeEngine engine(compose_file);
    if (action == "up") return engine.up();
    if (action == "down") return engine.down();
    if (action == "ps") return engine.ps();
    if (action == "logs") return engine.logs(services);
    if (action == "build") return 0;
    return -1;
}

int parse_signal(const std::string &value, int fallback) {
    if (value.empty()) return fallback;
    if (std::all_of(value.begin(), value.end(), [](unsigned char ch) {
            return std::isdigit(static_cast<int>(ch)) != 0;
        })) {
        return std::stoi(value);
    }
    const std::string upper = dompod::util::to_lower(value);
    if (upper == "sigterm" || upper == "term") return SIGTERM;
    if (upper == "sigkill" || upper == "kill") return SIGKILL;
    if (upper == "sigint" || upper == "int") return SIGINT;
    return fallback;
}

int prune_system(const dompod::config::DompodConfig &config, bool all, bool volumes) {
    std::error_code ec;
    if (std::filesystem::exists(config.run_root, ec)) {
        for (const auto &entry : std::filesystem::directory_iterator(config.run_root, ec)) {
            if (!entry.is_directory()) continue;
            auto state = load_state(config, entry.path().filename().string());
            if (state.empty()) continue;
            if (container_status(state) == static_cast<int>(dompod::runtime::ContainerState::Running)) continue;
            std::filesystem::remove_all(entry.path(), ec);
        }
    }
    if (all) {
        dompod::image::Storage storage(config.data_root + "/images");
        for (const auto &image : storage.list_images()) {
            storage.delete_image(image, true);
        }
    }
    if (volumes) {
        std::filesystem::remove_all(config.data_root + "/volumes", ec);
    }
    return 0;
}

GlobalOptions parse_global_options(const std::vector<std::string> &tokens) {
    GlobalOptions opts;
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        const auto &token = tokens[i];
        if (token == "-h" || token == "--help") {
            opts.help = true;
            break;
        }
        if (token == "--version") {
            opts.version = true;
            break;
        }
        if (token == "-D" || token == "--debug") {
            opts.debug = true;
            continue;
        }
        if (token == "-c" || token == "--config") {
            if (i + 1 >= tokens.size()) break;
            opts.config_path = tokens[++i];
            continue;
        }
        if (token == "--data-root") {
            if (i + 1 >= tokens.size()) break;
            opts.data_root = tokens[++i];
            continue;
        }
        if (is_known_command(token)) {
            opts.command_index = i;
            break;
        }
        if (is_option_like(token)) {
            opts.help = true;
            break;
        }
        opts.command_index = i;
        break;
    }
    return opts;
}

} // namespace

namespace dompod {
namespace cli {

App::App(AppConfig config) : config_(std::move(config)) {}

int App::run(int argc, char **argv) {
    std::vector<std::string> tokens;
    tokens.reserve(argc > 1 ? static_cast<std::size_t>(argc - 1) : 0);
    for (int i = 1; i < argc; ++i) tokens.emplace_back(argv[i]);

    if (!validate_cli_tokens(tokens)) return EXIT_FAILURE;

    auto opts = parse_global_options(tokens);
    if (opts.help || tokens.empty()) {
        print_help();
        return 0;
    }
    if (opts.version) {
        std::cout << "DomPOD " << DOMPOD_VERSION << std::endl;
        return 0;
    }

    config_.debug = config_.debug || opts.debug;
    if (!opts.config_path.empty()) config_.config_path = opts.config_path;
    if (!opts.data_root.empty()) config_.data_root = opts.data_root;

    auto logger = util::get_logger("cli");
    dompod::util::init_logging(config_.debug);
    logger->info("DomPOD CLI starting");

    auto config = load_config(config_);
    std::error_code ec;
    std::filesystem::create_directories(config.data_root, ec);
    std::filesystem::create_directories(config.run_root, ec);
    ::setenv("DOMPOD_RUN_ROOT", config.run_root.c_str(), 1);

    if (opts.command_index == std::string::npos) {
        print_help();
        return 0;
    }

    const auto command = tokens[opts.command_index];
    std::vector<std::string> tail(tokens.begin() + static_cast<std::ptrdiff_t>(opts.command_index) + 1, tokens.end());

    if (command == "build") {
        commands::BuildOptions options;
        options.context_dir = {};
        options.podfile_path = option_value(tail, {"-f", "--file"});
        options.output_tag = option_value(tail, {"-t", "--tag"});
        options.no_cache = has_flag(tail, "--no-cache");
        options.squash = has_flag(tail, "--squash");
        auto positionals = positional_tokens(tail, {"-f", "--file", "-t", "--tag"});
        if (!positionals.empty()) options.context_dir = positionals.front();
        if (options.context_dir.empty()) {
            std::cerr << "dompod: build requires a context path" << std::endl;
            return EXIT_FAILURE;
        }
        return commands::build(options);
    }

    if (command == "run") {
        std::string name = option_value(tail, {"--name"});
        std::string workdir = option_value(tail, {"-w", "--workdir"});
        std::vector<std::string> env = option_values(tail, {"-e", "--env"});
        const bool rm = has_flag(tail, "--rm");
        const bool detach = has_flag(tail, {"-d", "--detach"});
        const bool terminal = has_flag(tail, {"-t", "--tty"});
        std::string entrypoint = option_value(tail, {"--entrypoint"});
        auto positionals = positional_tokens(tail, {
            "--name", "-w", "--workdir", "-e", "--env", "-v", "--volume", "-p", "--publish",
            "--cpus", "-m", "--memory", "--cap-add", "--cap-drop", "--user", "--network",
            "--restart", "--entrypoint"
        });
        if (positionals.empty()) {
            std::cerr << "dompod: run requires an image" << std::endl;
            return EXIT_FAILURE;
        }
        const auto image = positionals.front();
        std::vector<std::string> command_args(positionals.begin() + 1, positionals.end());
        if (!entrypoint.empty()) {
            if (command_args.empty()) command_args.push_back(entrypoint);
            else command_args[0] = entrypoint;
        }
        return run_container(config, image, command_args, name, env, workdir, rm, detach, terminal);
    }

    if (command == "pull" || command == "push") {
        dompod::image::Distribution dist;
        auto positionals = positional_tokens(tail, {"--platform"});
        if (positionals.empty()) {
            std::cerr << "dompod: " << command << " requires an image reference" << std::endl;
            return EXIT_FAILURE;
        }
        const auto &image_ref = positionals.front();
        return command == "pull" ? dist.pull(image_ref) : dist.push(image_ref);
    }

    if (command == "images") {
        const bool quiet = has_flag(tail, {"-q", "--quiet"});
        const bool all = has_flag(tail, {"-a", "--all"});
        std::string format = option_value(tail, {"--format"});
        auto positionals = positional_tokens(tail, {"--format"});
        std::string filter = positionals.empty() ? std::string{} : positionals.front();
        if (format.empty()) format = "plain";
        return print_images(config, format, filter, quiet, all);
    }

    if (command == "ps") {
        const bool quiet = has_flag(tail, {"-q", "--quiet"});
        const bool all = has_flag(tail, {"-a", "--all"});
        std::string format = option_value(tail, {"--format"});
        if (format.empty()) format = "plain";
        return print_containers(config, all, format, quiet);
    }

    if (command == "exec") {
        std::string workdir = option_value(tail, {"-w", "--workdir"});
        std::vector<std::string> env = option_values(tail, {"-e", "--env"});
        auto positionals = positional_tokens(tail, {"-w", "--workdir", "-e", "--env"});
        if (positionals.size() < 2) {
            std::cerr << "dompod: exec requires a container and a command" << std::endl;
            return EXIT_FAILURE;
        }
        const std::string container = positionals.front();
        std::vector<std::string> command_args(positionals.begin() + 1, positionals.end());
        return exec_in_container(config, container, command_args, env, workdir);
    }

    if (command == "rm") {
        const bool force = has_flag(tail, {"-f", "--force"});
        auto ids = positional_tokens(tail, {"-f", "--force"});
        if (ids.empty()) {
            std::cerr << "dompod: rm requires at least one container id" << std::endl;
            return EXIT_FAILURE;
        }
        return remove_containers(config, ids, force);
    }

    if (command == "rmi") {
        const bool force = has_flag(tail, {"-f", "--force"});
        auto ids = positional_tokens(tail, {"-f", "--force", "--no-prune"});
        if (ids.empty()) {
            std::cerr << "dompod: rmi requires at least one image reference" << std::endl;
            return EXIT_FAILURE;
        }
        dompod::image::Storage storage(config.data_root + "/images");
        for (const auto &id : ids) storage.delete_image(id, force);
        return 0;
    }

    if (command == "stop") {
        auto ids = positional_tokens(tail, {"-t", "--time"});
        if (ids.empty()) {
            std::cerr << "dompod: stop requires at least one container id" << std::endl;
            return EXIT_FAILURE;
        }
        const auto timeout = option_value(tail, {"-t", "--time"});
        (void)timeout;
        return stop_containers(config, ids, SIGTERM);
    }

    if (command == "kill") {
        auto ids = positional_tokens(tail, {"-s", "--signal"});
        if (ids.empty()) {
            std::cerr << "dompod: kill requires at least one container id" << std::endl;
            return EXIT_FAILURE;
        }
        const auto signal = parse_signal(option_value(tail, {"-s", "--signal"}), SIGKILL);
        return kill_containers(config, ids, signal);
    }

    if (command == "logs") {
        auto services = positional_tokens(tail, {"-f", "--follow", "--tail", "-t", "--timestamps"});
        if (services.empty()) {
            std::cerr << "dompod: logs requires a container id" << std::endl;
            return EXIT_FAILURE;
        }
        auto state = load_state(config, services.front());
        if (state.empty()) return EXIT_FAILURE;
        std::cout << state.dump(2) << std::endl;
        return 0;
    }

    if (command == "login") {
        dompod::image::Distribution dist;
        std::string registry = option_value(tail, {"-r", "--registry"});
        auto positionals = positional_tokens(tail, {"-u", "--username", "-p", "--password", "--password-stdin", "-r", "--registry"});
        if (registry.empty() && !positionals.empty()) registry = positionals.front();
        std::string username = option_value(tail, {"-u", "--username"});
        std::string password = option_value(tail, {"-p", "--password"});
        if (has_flag(tail, "--password-stdin")) {
            std::getline(std::cin, password);
        }
        return dist.login(registry, username, password);
    }

    if (command == "logout") {
        dompod::image::Distribution dist;
        auto positionals = positional_tokens(tail);
        const std::string registry = positionals.empty() ? std::string{} : positionals.front();
        return dist.logout(registry);
    }

    if (command == "compose") {
        if (tail.empty() || !is_known_compose_subcommand(tail.front())) {
            std::cerr << "dompod: compose requires a subcommand" << std::endl;
            return EXIT_FAILURE;
        }
        const std::string subcommand = tail.front();
        std::vector<std::string> compose_tail(tail.begin() + 1, tail.end());
        std::string compose_file = option_value(compose_tail, {"-f", "--file"});
        if (subcommand == "logs") {
            auto services = positional_tokens(compose_tail, {"-f", "--file"});
            return compose_action("logs", compose_file, services);
        }
        return compose_action(subcommand, compose_file, {});
    }

    if (command == "system") {
        if (tail.empty() || tail.front() != "prune") {
            std::cerr << "dompod: system requires the prune subcommand" << std::endl;
            return EXIT_FAILURE;
        }
        std::vector<std::string> prune_tail(tail.begin() + 1, tail.end());
        const bool all = has_flag(prune_tail, {"-a", "--all"});
        const bool volumes = has_flag(prune_tail, "--volumes");
        return prune_system(config, all, volumes);
    }

    std::cerr << "dompod: unknown command '" << command << "'" << std::endl;
    return EXIT_FAILURE;
}

} // namespace cli
} // namespace dompod
