#pragma once

#include "xtlsh_startup.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace xtlsh {

// Keep native Tcl channel semantics. An anonymous file can accept synchronous
// writes without blocking on the REPL thread to drain a pipe.
class Capture {
public:
    explicit Capture(std::size_t limit) : limit_(limit), file_(std::tmpfile()) {
        xtlsh_flush_standard_output();
        if (!file_) throw std::runtime_error("cannot open an output capture file");
        const int fd = fileno(file_.get());
        if (fcntl(fd, F_SETFD, FD_CLOEXEC) < 0 ||
            (out_ = fcntl(STDOUT_FILENO, F_DUPFD_CLOEXEC, 3)) < 0 ||
            (err_ = fcntl(STDERR_FILENO, F_DUPFD_CLOEXEC, 3)) < 0 ||
            replace(fd, STDOUT_FILENO) < 0 || replace(fd, STDERR_FILENO) < 0) {
            restore();
            throw std::runtime_error("cannot redirect terminal output");
        }
    }

    ~Capture() { restore(); }
    Capture(const Capture&) = delete;
    Capture& operator=(const Capture&) = delete;

    std::string finish() {
        restore();
        const int fd = fileno(file_.get());
        struct stat st {};
        if (fstat(fd, &st) < 0 || !st.st_size) return {};
        std::string output(static_cast<std::size_t>(std::min<off_t>(st.st_size, limit_)), '\0');
        std::size_t used = 0;
        while (used < output.size()) {
            const auto count = pread(fd, output.data() + used, output.size() - used, static_cast<off_t>(used));
            if (count < 0 && errno == EINTR) continue;
            if (count <= 0) break;
            used += static_cast<std::size_t>(count);
        }
        output.resize(used);
        if (st.st_size > static_cast<off_t>(used))
            output += "\n[output truncated]\n";
        return output;
    }

private:
    static int replace(int from, int to) {
        int rc;
        do { rc = dup2(from, to); } while (rc < 0 && errno == EINTR);
        return rc;
    }

    void restore() noexcept {
        if (out_ < 0 && err_ < 0) return;
        xtlsh_flush_standard_output();
        if (out_ >= 0) {
            (void)replace(out_, STDOUT_FILENO);
            close(std::exchange(out_, -1));
            std::clearerr(stdout);
        }
        if (err_ >= 0) {
            (void)replace(err_, STDERR_FILENO);
            close(std::exchange(err_, -1));
            std::clearerr(stderr);
        }
    }

    struct CloseFile { void operator()(FILE* file) const { std::fclose(file); } };
    std::size_t limit_;
    std::unique_ptr<FILE, CloseFile> file_;
    int out_{-1};
    int err_{-1};
};

} // namespace xtlsh
