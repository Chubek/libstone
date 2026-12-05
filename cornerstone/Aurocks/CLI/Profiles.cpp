#include "Profiles.hpp"

#include <iostream>

#if defined(__unix__) || defined(__APPLE__)
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;
#endif

namespace aurocks::cli {

bool expandProfile(const std::string& profile, const std::string& directory,
                   std::string_view input, std::string& output) {
#if defined(__unix__) || defined(__APPLE__)
    const auto path = (std::filesystem::path(directory) / (profile + ".m4")).string();
    const auto fail = [&](std::string_view message) {
        std::cerr << path << ": error: " << message << '\n';
        return false;
    };
    auto closeFile = [](std::FILE* file) { std::fclose(file); };
    using File = std::unique_ptr<std::FILE, decltype(closeFile)>;
    File data(std::tmpfile(), closeFile);
    File generated(std::tmpfile(), closeFile);
    if (!data || !generated)
        return fail("cannot open temporary streams for m4");
    if (std::fwrite(input.data(), 1, input.size(), data.get()) != input.size() ||
        std::fflush(data.get()) != 0 || std::fseek(data.get(), 0, SEEK_SET) != 0)
        return fail("cannot stage input for m4");

    posix_spawn_file_actions_t actions;
    int status = posix_spawn_file_actions_init(&actions);
    if (status != 0)
        return fail(std::strerror(status));
    const int dataFd = fileno(data.get());
    const int outputFd = fileno(generated.get());
    status = posix_spawn_file_actions_adddup2(&actions, dataFd, STDIN_FILENO);
    if (status == 0)
        status = posix_spawn_file_actions_adddup2(&actions, outputFd, STDOUT_FILENO);
    if (status == 0 && dataFd >= STDERR_FILENO)
        status = posix_spawn_file_actions_addclose(&actions, dataFd);
    if (status == 0 && outputFd >= STDERR_FILENO)
        status = posix_spawn_file_actions_addclose(&actions, outputFd);
    std::string argv[] = {"m4", "-P", "--fatal-warnings", "-I", directory, "--", path, "-"};
    char* args[] = {argv[0].data(), argv[1].data(), argv[2].data(), argv[3].data(),
                    argv[4].data(), argv[5].data(), argv[6].data(), argv[7].data(), nullptr};
    pid_t pid;
    if (status == 0)
        status = posix_spawnp(&pid, args[0], &actions, nullptr, args, environ);
    posix_spawn_file_actions_destroy(&actions);
    if (status != 0)
        return fail("cannot start GNU m4: " + std::string(std::strerror(status)));

    pid_t waited;
    do {
        waited = waitpid(pid, &status, 0);
    } while (waited == -1 && errno == EINTR);
    if (waited == -1 || !WIFEXITED(status) || WEXITSTATUS(status) != 0)
        return fail("m4 profile expansion failed");
    if (std::fseek(generated.get(), 0, SEEK_SET) != 0)
        return fail("cannot read expanded profile");
    char buffer[8192];
    while (const auto count = std::fread(buffer, 1, sizeof buffer, generated.get()))
        output.append(buffer, count);
    return std::ferror(generated.get()) == 0 || fail("cannot read expanded profile");
#else
    (void)profile;
    (void)directory;
    (void)input;
    (void)output;
    std::cerr << "error: use --emit-m4 and run GNU m4 separately on this platform\n";
    return false;
#endif
}

} // namespace aurocks::cli
