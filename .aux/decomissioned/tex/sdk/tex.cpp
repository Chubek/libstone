#ifndef _GNU_SOURCE
#define _GNU_SOURCE // posix_spawn_file_actions_addchdir_np on glibc.
#endif

#include "tex.hpp"

#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <system_error>
#include <utility>

#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

namespace quoinstone::tex {
namespace {

namespace fs = std::filesystem;

constexpr char source_name[] = "document.tex";
constexpr char output_name[] = "document.ps";

void check_system(int error, const std::string& operation)
{
    if (error != 0)
        throw std::system_error(error, std::generic_category(), operation);
}

void check_path(const fs::path& path)
{
    if (path.empty() || path.native().find('\0') != std::string::npos)
        throw std::invalid_argument("expected a nonempty file path without NUL bytes");
}

const char* launcher_name(Workflow workflow)
{
    switch (workflow) {
    case Workflow::plain: return "plain";
    case Workflow::latex: return "latex";
    }
    throw std::invalid_argument("unknown TeX workflow");
}

class Workspace {
public:
    explicit Workspace(const fs::path& parent)
        : name_((parent / ".tex-sdk.XXXXXX").native())
    {
        if (!::mkdtemp(name_.data())) {
            const int error = errno;
            check_system(error, "create TeX workspace in " + parent.string());
        }
    }

    Workspace(const Workspace&) = delete;
    Workspace& operator=(const Workspace&) = delete;

    ~Workspace()
    {
        std::error_code ignored;
        fs::remove_all(name_, ignored);
    }

    fs::path path() const { return name_; }

private:
    std::string name_;
};

class FileActions {
public:
    FileActions()
    {
        check_system(::posix_spawn_file_actions_init(&actions), "initialize launcher file actions");
    }

    FileActions(const FileActions&) = delete;
    FileActions& operator=(const FileActions&) = delete;

    ~FileActions() { ::posix_spawn_file_actions_destroy(&actions); }

    posix_spawn_file_actions_t actions;
};

void run_launcher(const fs::path& launcher, const fs::path& work,
                  const fs::path& transcript, Result& result)
{
    FileActions files;
    // Configure the actions before spawn; only the child changes directory.
    auto* actions = &files.actions;
    check_system(::posix_spawn_file_actions_addchdir_np(actions, work.c_str()),
                 "set launcher working directory");
    check_system(::posix_spawn_file_actions_addopen(actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0),
                 "configure launcher stdin");
    check_system(::posix_spawn_file_actions_addopen(actions, STDOUT_FILENO, transcript.c_str(),
                                                  O_WRONLY | O_CREAT | O_EXCL, 0600),
                 "configure launcher stdout");
    check_system(::posix_spawn_file_actions_adddup2(actions, STDOUT_FILENO, STDERR_FILENO),
                 "configure launcher stderr");

    std::string program = launcher.native();
    std::string source = source_name;
    char* argv[] = {program.data(), source.data(), nullptr};
    pid_t pid;
    const int spawn_error = ::posix_spawn(&pid, program.c_str(), actions, nullptr, argv, environ);
    if (spawn_error != 0)
        check_system(spawn_error, "start " + program);

    int status;
    pid_t waited;
    do {
        waited = ::waitpid(pid, &status, 0);
    } while (waited == -1 && errno == EINTR);
    if (waited == -1) {
        const int error = errno;
        check_system(error, "wait for " + program);
    }

    if (WIFEXITED(status))
        result.exit_code = WEXITSTATUS(status);
    if (WIFSIGNALED(status))
        result.signal = WTERMSIG(status);

    std::ifstream log(transcript, std::ios::binary);
    if (!log)
        throw std::runtime_error("cannot open launcher diagnostics");
    log.exceptions(std::ios::badbit);
    result.diagnostics.assign(std::istreambuf_iterator<char>(log), std::istreambuf_iterator<char>());
}

void check_destination(const fs::path& output, const fs::path& source)
{
    const auto status = fs::symlink_status(output);
    if (!fs::exists(status))
        return;
    if (!fs::is_regular_file(status))
        throw std::runtime_error("output is not a regular file: " + output.string());
    if (fs::equivalent(source, output))
        throw std::runtime_error("output refers to an input file: " + output.string());
}

void stage_support_file(const fs::path& file, const fs::path& source_directory,
                        const fs::path& work, const fs::path& output)
{
    check_path(file);
    if (file.is_absolute() || file.filename().empty() || file.filename() == ".")
        throw std::invalid_argument("support file must be a relative file path: " + file.string());
    for (const auto& component : file) {
        if (component == "..")
            throw std::invalid_argument("support file path contains '..': " + file.string());
    }
    const auto relative = file.lexically_normal();
    const auto top = *relative.begin();
    if (top == source_name || top == output_name || top == "document.log" || top == "plain.fmt")
        throw std::invalid_argument("support file path is reserved: " + file.string());

    const auto source = source_directory / relative;
    if (!fs::is_regular_file(source))
        throw std::runtime_error("support file is not a regular file: " + source.string());
    check_destination(output, source);
    const auto staged = work / relative;
    fs::create_directories(staged.parent_path());
    fs::copy_file(source, staged);
}

bool has_postscript_header(const fs::path& path)
{
    if (!fs::is_regular_file(fs::symlink_status(path)))
        return false;
    std::ifstream input(path, std::ios::binary);
    char signature[4];
    return input.read(signature, sizeof signature) && std::string(signature, sizeof signature) == "%!PS";
}

} // namespace

Compiler::Compiler(const fs::path& launcher_directory)
{
    check_path(launcher_directory);
    launcher_directory_ = fs::absolute(launcher_directory);
}

Result Compiler::compile(const Request& request) const
{
    Result result;
    try {
        const auto launcher = launcher_directory_ / launcher_name(request.workflow);
        check_path(request.input);
        const auto source = fs::absolute(request.input);
        if (source.extension() != ".tex" || !fs::is_regular_file(source))
            throw std::invalid_argument("expected a regular .tex input file: " + source.string());

        auto output = source;
        output.replace_extension(".ps");
        if (!request.output.empty()) {
            check_path(request.output);
            output = fs::absolute(request.output);
        }
        check_destination(output, source);
        const Workspace workspace(output.parent_path());
        const auto work = workspace.path() / "work";
        fs::create_directory(work);
        fs::copy_file(source, work / source_name);
        for (const auto& file : request.support_files)
            stage_support_file(file, source.parent_path(), work, output);

        run_launcher(launcher, work, workspace.path() / "diagnostics", result);
        if (result.signal != 0) {
            result.error = "launcher terminated by signal " + std::to_string(result.signal);
        } else if (result.exit_code != 0) {
            result.error = "launcher exited with status " + std::to_string(result.exit_code);
        } else if (!has_postscript_header(work / output_name)) {
            result.error = "launcher produced no usable PostScript";
        } else {
            check_destination(output, source);
            fs::rename(work / output_name, output);
            result.output = std::move(output);
        }
    } catch (const std::exception& error) {
        result.error = error.what();
    }
    return result;
}

} // namespace quoinstone::tex
