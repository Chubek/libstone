#include <archcompute/compute.hpp>
#include <archcompute/kdev.h>
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <random>
#include <stdexcept>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace {
using namespace archcompute;
constexpr const char* path = "/dev/archcompute-demo";

void check(bool okay, const char* message) {
    if (!okay) throw std::runtime_error(message);
}

void test_device() {
    Resource resource;
    resource.id = "guest.acdemo";
    resource.domain = "guest.cpu";
    const auto kernel = kernel_device(resource, path);
    check(kernel.resource.kind == AC_VIRTUAL && kernel.resource.access == AC_KERNEL_DRIVER &&
          kernel.resource.max_words == AC_KDEV_MAX_WORDS, "unexpected kernel-demo capabilities");
    const auto scalar = scalar_cpu();
    std::mt19937 rng(4193);
    for (auto count : {1u, 17u, AC_KDEV_MAX_WORDS}) {
        Words a(count), b(count), expected(count), output(count);
        for (auto& value : a) value = rng();
        for (auto& value : b) value = rng();
        for (auto op : {AC_ADD, AC_SUB, AC_MUL, AC_AND, AC_OR, AC_XOR, AC_MIN, AC_MAX}) {
            scalar.execute(AC_U32, op, a, b, expected);
            kernel.execute(AC_U32, op, a, b, output);
            check(output == expected, "elementwise result differs from the scalar oracle");
        }
        Word sum{}, actual{};
        scalar.execute(AC_U32, AC_SUM, a, {}, std::span<Word>(&sum, 1));
        kernel.execute(AC_U32, AC_SUM, a, {}, std::span<Word>(&actual, 1));
        check(actual == sum, "sum differs from the scalar oracle");
    }

    const int fd = open(path, O_RDWR | O_CLOEXEC);
    check(fd >= 0, "could not open guest device for UAPI validation");
    ac_kdev_request request{};
    request.version = AC_KDEV_VERSION + 1;
    request.operation = AC_ADD;
    request.count = 1;
    const bool version_rejected = ioctl(fd, AC_KDEV_EXEC, &request) == -1 && errno == EINVAL;
    request.version = AC_KDEV_VERSION;
    request.count = AC_KDEV_MAX_WORDS + 1;
    const bool count_rejected = ioctl(fd, AC_KDEV_EXEC, &request) == -1 && errno == EINVAL;
    close(fd);
    check(version_rejected && count_rejected, "invalid version or extent accepted by the guest module");
}
}

int main() {
    if (getpid() != 1) return 2; // Only run as init in the disposable guest.
    int status = 1;
    try {
        if (mount("devtmpfs", "/dev", "devtmpfs", 0, "") != 0) throw std::runtime_error("devtmpfs mount failed");
        const int module = open("/acdemo.ko", O_RDONLY | O_CLOEXEC);
        check(module >= 0, "missing guest module");
        const auto loaded = syscall(SYS_finit_module, module, "", 0);
        if (loaded != 0) std::perror("guest finit_module");
        close(module);
        check(loaded == 0, "guest module load failed");
        test_device();
        check(syscall(SYS_delete_module, "acdemo", O_NONBLOCK) == 0, "guest module unload failed");
        std::puts("ARCHCOMPUTE_KDEV_PASS: 27 differential dispatches and invalid UAPI requests");
        status = 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "ARCHCOMPUTE_KDEV_FAIL: %s\n", error.what());
    }
    std::fflush(nullptr);
    reboot(RB_POWER_OFF);
    return status;
}
