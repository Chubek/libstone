/* Opt-in live integration. Only reads the explicitly selected input device;
 * no grab, writes, or logging of input-event contents. */
#define MULIB_IMPL_VFS
#define MULIB_IMPL_DEVFS
#define MULIB_IMPL_SYSFS
#define MULIB_IMPL_EVDEV
#include "mulib-evdev.h"
#include <errno.h>
#include <stdio.h>
#ifdef __linux__
#include <poll.h>
#include <unistd.h>
#endif

int main(int argc, char **argv)
{
#ifdef __linux__
    mulib_devfs dev;
    mulib_evdev_info info;
    mulib_input_event_t event;
    struct pollfd ready;
    mulib_vfs_result rc;
    size_t count;
    int fd, status;
    if (argc != 2) {
        fputs("Expected a /dev-relative device name\n", stderr);
        return 1;
    }
    rc = mulib_devfs_init(&dev, NULL);
    if (rc) return 1;
    rc = mulib_evdev_open(&dev, argv[1], &fd);
    if (rc) {
        if (errno == EACCES || errno == EPERM || rc == MULIB_VFS_ENOENT) {
            fputs("SKIP: input device unavailable or permission denied\n", stderr);
            return 77;
        }
        fprintf(stderr, "evdev open failed: %d\n", (int)rc);
        return 1;
    }
    rc = mulib_evdev_get_info(fd, &info);
    if (rc) {
        close(fd);
        fprintf(stderr, "evdev info failed: %d\n", (int)rc);
        return 1;
    }
    ready.fd = fd;
    ready.events = POLLIN;
    do { status = poll(&ready, 1, 2000); } while (status < 0 && errno == EINTR);
    if (status < 0) { close(fd); return 1; }
    if (!status) {
        close(fd);
        fputs("SKIP: no event arrived during two-second window\n", stderr);
        return 77;
    }
    rc = mulib_evdev_read(fd, &event, 1, &count);
    close(fd);
    if (rc) {
        fprintf(stderr, "evdev read failed: %d\n", (int)rc);
        return 1;
    }
    if (!count) {
        fputs("SKIP: readiness without an input event\n", stderr);
        return 77;
    }
    puts("Read a live evdev record");
    return 0;
#else
    (void)argc;
    (void)argv;
    return 77;
#endif
}
