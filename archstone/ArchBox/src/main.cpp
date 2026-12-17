#include "archbox/archbox.h"

#include <cstdio>
#include <cstring>

namespace {

void usage(FILE *stream)
{
    std::fputs("Usage: archbox [--] PROGRAM [ARG ...]\n"
               "       archbox init --local\n"
               "       archbox --help | --version\n", stream);
}

} // namespace

int main(int argc, char **argv)
{
    if (argc == 1) {
        usage(stderr);
        return 2;
    }
    if (std::strcmp(argv[1], "--help") == 0 && argc == 2) {
        usage(stdout);
        return 0;
    }
    if (std::strcmp(argv[1], "--version") == 0 && argc == 2) {
        std::printf("ArchBox %s (ABI %u)\n", ARCHBOX_VERSION, archbox_abi_version());
        return 0;
    }
    char diagnostic[1024];
    if (std::strcmp(argv[1], "init") == 0) {
        if (argc != 3 || std::strcmp(argv[2], "--local") != 0) {
            usage(stderr);
            return 2;
        }
        if (archbox_init_local(nullptr, diagnostic, sizeof(diagnostic)) != ARCHBOX_OK) {
            std::fprintf(stderr, "archbox: %s\n", diagnostic);
            return 125;
        }
        return 0;
    }

    const int first = std::strcmp(argv[1], "--") == 0 ? 2 : 1;
    if (first == argc) {
        usage(stderr);
        return 2;
    }
    archbox_exit_status status{};
    const auto error = archbox_run(nullptr, argv + first, &status, diagnostic, sizeof(diagnostic));
    if (error != ARCHBOX_OK) {
        std::fprintf(stderr, "archbox: %s\n", diagnostic);
        if (error == ARCHBOX_COMMAND_NOT_FOUND)
            return 127;
        if (error == ARCHBOX_COMMAND_NOT_EXECUTABLE)
            return 126;
        return 125;
    }
    return status.signal_number ? 128 + status.signal_number : status.exit_code;
}
