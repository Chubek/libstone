/* Unprivileged stream integration and Linux UAPI layout check.
 * Native: cc -std=c11 -D_GNU_SOURCE -I millstone/kernels
 *           millstone/tests/evdev-wire-integration.c -o /tmp/opencode/evdev-wire
 *         /tmp/opencode/evdev-wire
 * For compile-only i386 checks, see evdev-wire-i386.sh. No input device is used.
 */
#include <assert.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stddef.h>
#include <string.h>
#include <unistd.h>

#define MULIB_IMPL_VFS
#define MULIB_IMPL_DEVFS
#define MULIB_IMPL_SYSFS
#define MULIB_IMPL_EVDEV
#include "mulib-evdev.h"

_Static_assert(sizeof(mulib_evdev_native_event_) == sizeof(struct input_event),
               "evdev record size differs from Linux UAPI");
_Static_assert(offsetof(mulib_evdev_native_event_, seconds)
               == offsetof(struct input_event, input_event_sec),
               "evdev seconds offset differs from Linux UAPI");
_Static_assert(offsetof(mulib_evdev_native_event_, microseconds)
               == offsetof(struct input_event, input_event_usec),
               "evdev microseconds offset differs from Linux UAPI");
_Static_assert(offsetof(mulib_evdev_native_event_, type) == offsetof(struct input_event, type),
               "evdev type offset differs from Linux UAPI");
_Static_assert(offsetof(mulib_evdev_native_event_, code) == offsetof(struct input_event, code),
               "evdev code offset differs from Linux UAPI");
_Static_assert(offsetof(mulib_evdev_native_event_, value) == offsetof(struct input_event, value),
               "evdev value offset differs from Linux UAPI");
#if defined(__i386__)
_Static_assert(sizeof(struct input_event) == 16, "i386 input event must be 16 bytes");
#endif

int main(void)
{
    int p[2];
    struct input_event wire[3] = { 0 };
    mulib_input_event_t out[2], saved[2];
    size_t count;
    assert(pipe(p) == 0);
    assert(fcntl(p[0], F_SETFL, O_NONBLOCK) == 0);
    wire[0].input_event_sec = 42;
    wire[0].input_event_usec = 999999;
    wire[0].type = EV_REL; wire[0].code = REL_X; wire[0].value = -27;
    wire[1].type = EV_KEY; wire[1].code = KEY_A; wire[1].value = 1;
    wire[2].type = EV_SYN; wire[2].code = SYN_REPORT;
    assert(write(p[1], wire, sizeof wire) == (ssize_t)sizeof wire);
    assert(mulib_evdev_read(p[0], out, 2, &count) == MULIB_VFS_OK && count == 2);
    assert(out[0].time_us == 42999999 && out[0].type == EV_REL);
    assert(out[0].code == REL_X && out[0].value == -27);
    assert(out[1].type == EV_KEY && out[1].code == KEY_A && out[1].value == 1);
    assert(mulib_evdev_read(p[0], out, 2, &count) == MULIB_VFS_OK && count == 1);
    assert(out[0].type == EV_SYN && out[0].code == SYN_REPORT);
    memcpy(saved, out, sizeof out);
    assert(mulib_evdev_read(p[0], out, 2, &count) == MULIB_VFS_OK && count == 0);
    assert(memcmp(saved, out, sizeof out) == 0);
    assert(close(p[1]) == 0);
    assert(mulib_evdev_read(p[0], out, 2, &count) == MULIB_VFS_ENOENT && count == 0);
    assert(memcmp(saved, out, sizeof out) == 0);
    assert(close(p[0]) == 0);
    return 0;
}
