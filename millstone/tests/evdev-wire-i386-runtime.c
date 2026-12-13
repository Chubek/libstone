/* Freestanding i386 runtime test: no 32-bit libc or device permissions.
 * The linked kernel implementation is real; the input stream is a pipe. */
#define MULIB_IMPL_EVDEV
#include "mulib-evdev.h"

static int local_errno;
int *__errno_location(void) { return &local_errno; }

void *memcpy(void *restrict dst, const void *restrict src, size_t count)
{
    unsigned char *d = dst;
    const unsigned char *s = src;
    for (size_t i = 0; i < count; ++i) d[i] = s[i];
    return dst;
}

static long call3(long nr, long a, long b, long c)
{
    long result;
    __asm__ volatile ("int $0x80" : "=a"(result) : "a"(nr), "b"(a), "c"(b), "d"(c) : "memory", "cc");
    return result;
}

ssize_t read(int fd, void *buffer, size_t count)
{
    long result = call3(3, fd, (long)buffer, (long)count);
    if (result < 0 && result >= -4095) {
        local_errno = (int)-result;
        return -1;
    }
    return (ssize_t)result;
}

static int test(void)
{
    int fds[2];
    struct input_event native = {0};
    mulib_input_event_t out;
    size_t count = 0;
    if (call3(42, (long)fds, 0, 0) != 0) return 1; /* pipe */
    native.input_event_sec = 123;
    native.input_event_usec = 456;
    native.type = 2;
    native.code = 0;
    native.value = -37;
    if (call3(4, fds[1], (long)&native, sizeof(native)) != sizeof(native))
        return 2;
    if (mulib_evdev_read(fds[0], &out, 1, &count) != MULIB_VFS_OK
        || count != 1 || out.time_us != 123000456 || out.type != 2
        || out.code != 0 || out.value != -37)
        return 3;
    call3(6, fds[0], 0, 0);
    call3(6, fds[1], 0, 0);
    return 0;
}

void _start(void)
{
    int status = test();
    call3(1, status, 0, 0);
    __builtin_unreachable();
}
