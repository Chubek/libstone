#include "shiba30_app.h"
#include <cstdio>

namespace {
int readStdio(void *user, void *data, size_t capacity, size_t *size) {
    auto *stream = static_cast<std::FILE *>(user);
    *size = std::fread(data, 1, capacity, stream);
    return std::ferror(stream) == 0;
}

int writeStdio(void *user, const void *data, size_t size) {
    auto *stream = static_cast<std::FILE *>(user);
    return std::fwrite(data, 1, size, stream) == size && std::fflush(stream) == 0;
}
} // namespace

int main(int argc, char **argv) {
    const sh_app_io io{readStdio, stdin, writeStdio, stdout, writeStdio, stderr};
    return sh_app_run(argc, argv, &io);
}
