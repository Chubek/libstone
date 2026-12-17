#include "xtl_project.hpp"
#include "cli_io.hpp"

#include <cerrno>
#include <algorithm>
#include <sstream>

#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#ifdef __linux__
#include <sys/syscall.h>
#include <unistd.h>
#endif

extern char **environ;

namespace mlvm_cli {
namespace {
constexpr char manifest_name[] = "mlvm.xtl";
constexpr char manifest_version[] = "mlvm-xtl-project 1";

bool valid_components(std::string_view text, std::string_view separator, auto valid_component) {
    while (true) {
        const auto boundary = text.find(separator);
        const auto component = text.substr(0, boundary);
        if (component.empty() || !valid_component(component)) {
            return false;
        }
        if (boundary == std::string_view::npos) {
            return true;
        }
        text.remove_prefix(boundary + separator.size());
    }
}

struct Project {
    std::string name;
    std::string version;

    void validate() const {
        const auto digit = [](char ch) { return ch >= '0' && ch <= '9'; };
        const auto identifier_start = [](char ch) {
            return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch == '_';
        };
        const auto identifier = [&](std::string_view part) {
            return identifier_start(part.front()) &&
                   std::all_of(part.begin() + 1, part.end(),
                               [&](char ch) { return identifier_start(ch) || digit(ch); });
        };
        const auto version_component = [&](std::string_view part) {
            return std::all_of(part.begin(), part.end(), digit);
        };
        if (!valid_components(name, "::", identifier) || !valid_components(version, ".", version_component)) {
            throw std::runtime_error("expected a Tcl package identifier and a numeric dotted version");
        }
    }
};

Project read_project(const fs::path &root) {
    std::istringstream input(read_text(root / manifest_name));
    std::string header, extra;
    Project project;
    if (!std::getline(input, header) || header != manifest_version ||
        !(input >> project.name >> project.version) || input >> extra) {
        throw std::runtime_error("invalid Xtl project manifest: " + (root / manifest_name).string());
    }
    project.validate();
    return project;
}

fs::path directory_path(fs::path path) {
    if (!path.has_filename() && path.has_relative_path()) {
        return path.parent_path();
    }
    return path;
}

void publish_directory(const fs::path &staged, const fs::path &destination) {
#ifdef __linux__
    if (syscall(SYS_renameat2, AT_FDCWD, staged.c_str(), AT_FDCWD, destination.c_str(),
                RENAME_NOREPLACE) == 0) {
        return;
    }
    throw std::system_error(errno, std::generic_category(), "publishing " + destination.string());
#else
    // POSIX rename refuses a nonempty destination directory. Also reject an
    // already existing empty directory or dangling symlink before renaming.
    if (fs::symlink_status(destination).type() != fs::file_type::not_found) {
        throw std::runtime_error("destination already exists: " + destination.string());
    }
    fs::rename(staged, destination);
#endif
}

void init(const fs::path &root, const Project &project) {
    project.validate();
    StagingDirectory staging(root);
    const auto directory = staging.path / "project";
    fs::create_directory(directory);
    write_text(directory / manifest_name, std::string(manifest_version) + "\n" +
               project.name + "\n" + project.version + "\n");
    write_text(directory / "main.tcl", "puts [expr {20 + 22}]\n");
    write_text(directory / "package.tcl", "package provide " + project.name + " " +
               project.version + "\n");
    publish_directory(directory, root);
}

struct SpawnActions {
    posix_spawn_file_actions_t actions;

    SpawnActions() {
        check(posix_spawn_file_actions_init(&actions));
    }

    ~SpawnActions() {
        posix_spawn_file_actions_destroy(&actions);
    }

    void open(int fd, const fs::path &path, int flags) {
        check(posix_spawn_file_actions_addopen(&actions, fd, path.c_str(), flags, 0644));
    }

    static void check(int result) {
        if (result != 0) {
            throw std::system_error(result, std::generic_category(), "preparing Xtl tool process");
        }
    }
};

std::string provider(const char *variable, const char *tool) {
    const char *override_path = std::getenv(variable);
    return override_path && *override_path ? override_path : tool;
}

int invoke(std::vector<std::string> command, const SpawnActions *actions = nullptr) {
    std::vector<char *> argv;
    for (auto &arg : command) {
        argv.push_back(arg.data());
    }
    argv.push_back(nullptr);
    pid_t pid;
    const int code = posix_spawnp(&pid, argv.front(), actions ? &actions->actions : nullptr,
                                  nullptr, argv.data(), environ);
    if (code != 0) {
        throw std::system_error(code, std::generic_category(), "cannot start Xtl tool " + command.front());
    }
    int status;
    while (waitpid(pid, &status, 0) == -1) {
        if (errno != EINTR) {
            throw std::system_error(errno, std::generic_category(), "waiting for " + command.front());
        }
    }
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    if (WIFSIGNALED(status)) {
        return 128 + WTERMSIG(status);
    }
    throw std::runtime_error("unexpected exit status from " + command.front());
}

void compile(const fs::path &source, const fs::path &listing) {
    SpawnActions actions;
    actions.open(0, source, O_RDONLY);
    actions.open(1, listing, O_WRONLY | O_CREAT | O_EXCL);
    if (invoke({provider("MLVM_ILDUMP", "ildump")}, &actions) != 0) {
        throw std::runtime_error("Xtl IL compilation failed");
    }
    if (fs::file_size(listing) == 0) {
        throw std::runtime_error("Xtl IL compiler produced an empty listing");
    }
}

void build(const fs::path &root, const fs::path &output) {
    read_project(root);
    const auto main = root / "main.tcl";
    const auto source = read_text(main);
    check_distinct(main, output);
    check_distinct(root / manifest_name, output);
    const auto package = root / "package.tcl";
    if (fs::exists(package)) {
        check_distinct(package, output);
    }
    StagingDirectory staging(output);
    write_text(staging.path / "main.tcl", source);
    const auto listing = staging.path / "listing";
    compile(staging.path / "main.tcl", listing);
    publish_file(listing, output);
}

int run(const fs::path &root, std::span<char *> args) {
    read_project(root);
    const auto main = fs::absolute(root / "main.tcl");
    if (!fs::is_regular_file(main)) {
        throw std::runtime_error("expected a regular file: " + main.string());
    }
    std::vector<std::string> command{provider("MLVM_XTLSH", "xtlsh"), "--", main.string()};
    command.insert(command.end(), args.begin(), args.end());
    return invoke(std::move(command));
}

void package(const fs::path &root, const fs::path &output) {
    const auto project = read_project(root);
    const auto source = read_text(root / "package.tcl");
    StagingDirectory staging(output);
    const auto directory = staging.path / "package";
    fs::create_directory(directory);
    const auto script = directory / "package.tcl";
    write_text(script, source);
    compile(script, staging.path / "listing");
    write_text(directory / "pkgIndex.tcl", "package ifneeded " + project.name + " " +
               project.version + " [list source [file join $dir package.tcl]]\n");
    publish_directory(directory, output);
}
}

int xtl_project(std::span<char *> args) {
    if (args.empty()) {
        throw UsageError("expected an Xtl project command");
    }
    const std::string_view operation(args[0]);
    if (operation == "init" && args.size() == 4) {
        init(directory_path(args[1]), {args[2], args[3]});
    } else if (operation == "run" && args.size() == 2) {
        return run(args[1], {});
    } else if (operation == "run" && args.size() >= 3 && std::string_view(args[2]) == "--") {
        return run(args[1], args.subspan(3));
    } else if ((operation == "build" || operation == "package") &&
               args.size() == 4 && std::string_view(args[2]) == "-o") {
        if (operation == "build") {
            build(args[1], args[3]);
        } else {
            package(args[1], directory_path(args[3]));
        }
    } else {
        throw UsageError("unsupported Xtl project command or invalid arguments");
    }
    return 0;
}
}
