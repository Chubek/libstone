#include <cstdio>
#include <cstdlib>
#include <cerrno>
#include <cstring>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include "engine.hpp"

char postscript_path[filenamesize + 2];

// Run the driver without a shell. Its standard input must support seeking.
static bool convert(FILE *input, int output) {
    const pid_t child = fork();
    if (child < 0) {
        perror("tex82ps: fork");
        return false;
    }
    if (child == 0) {
        if (dup2(fileno(input), STDIN_FILENO) < 0 ||
            dup2(output, STDOUT_FILENO) < 0) {
            perror("tex82ps: dup2");
            _exit(126);
        }
        execlp("dvips", "dvips", "-R2", "-q", "-f", (char *)nullptr);
        perror("tex82ps: dvips");
        _exit(127);
    }
    int status;
    while (waitpid(child, &status, 0) < 0) {
        if (errno == EINTR) continue;
        perror("tex82ps: waitpid");
        return false;
    }
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0) return true;
    fprintf(stderr, "tex82ps: dvips failed (status %d)\n",
            WIFEXITED(status) ? WEXITSTATUS(status) : -WTERMSIG(status));
    return false;
}

// Only replace an existing document after the driver has finished successfully.
long long emit_postscript(FILE *input, const char *path) {
    if (ferror(input) || fflush(input) || fseek(input, 0, SEEK_SET)) {
        fprintf(stderr, "tex82ps: cannot prepare temporary DVI stream\n");
        return -1;
    }
    std::string temp = std::string(path) + ".XXXXXX";
    const int fd = mkstemp(temp.data());
    if (fd < 0) {
        perror(path);
        return -1;
    }
    bool ok = convert(input, fd);
    const auto size = lseek(fd, 0, SEEK_END);
    char magic[4];
    if (ok && (pread(fd, magic, 4, 0) != 4 || memcmp(magic, "%!PS", 4) || size < 4)) {
        fprintf(stderr, "tex82ps: missing PostScript header\n");
        ok = false;
    }
    if (close(fd)) {
        perror(path);
        ok = false;
    }
    if (ok && rename(temp.c_str(), path) == 0) return size;
    if (ok) perror(path);
    unlink(temp.c_str());
    return -1;
}
