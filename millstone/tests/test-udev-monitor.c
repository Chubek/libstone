#ifdef __linux__
#include <sys/socket.h>
#include <linux/netlink.h>
#include <errno.h>
#include <string.h>
#include <assert.h>
#include <stdint.h>

static ssize_t fake_recvmsg(int, struct msghdr *, int);
#define recvmsg fake_recvmsg
#define MULIB_IMPL_VFS
#define MULIB_IMPL_DEVFS
#define MULIB_IMPL_SYSFS
#define MULIB_IMPL_PARSEC
#define MULIB_IMPL_UDEV
#include "mulib-udev.h"
#undef recvmsg

static int mode, calls;
static ssize_t fake_recvmsg(int fd, struct msghdr *msg, int flags)
{
    const char packet[] = "add@/x\0SUBSYSTEM=input\0";
    struct sockaddr_nl *sender = (struct sockaddr_nl *)msg->msg_name;
    (void)fd; (void)flags;
    ++calls;
    if (mode == 0) { errno = EAGAIN; return -1; }
    if (mode == 1) { errno = ENOBUFS; return -1; }
    if (mode == 2 && calls == 1) { errno = EINTR; return -1; }
    assert(msg->msg_iovlen == 1 && msg->msg_iov[0].iov_len >= sizeof(packet));
    memcpy(msg->msg_iov[0].iov_base, packet, sizeof(packet));
    memset(sender, 0, sizeof(*sender));
    sender->nl_family = AF_NETLINK;
    if (mode == 3) sender->nl_pid = 1234;
    if (mode == 4) msg->msg_flags = MSG_TRUNC;
    if (mode == 5) msg->msg_namelen = sizeof(*sender) - 1;
    return sizeof(packet);
}

int main(void)
{
    mulib_udev_monitor_t monitor = { 5 };
    mulib_udev_event_t event, old;
    char buffer[128];
    size_t n;
    memset(&event, 0, sizeof(event));
    old = event;
    mode = 0; n = 9;
    assert(mulib_udev_monitor_read(&monitor, buffer, sizeof(buffer), &n, &event) == MULIB_UDEV_AGAIN && !n);
    mode = 1; n = 9;
    assert(mulib_udev_monitor_read(&monitor, buffer, sizeof(buffer), &n, &event) == MULIB_UDEV_LOST && !n);
    mode = 3;
    assert(mulib_udev_monitor_read(&monitor, buffer, sizeof(buffer), &n, &event) == MULIB_UDEV_INVALID && !n);
    mode = 4;
    assert(mulib_udev_monitor_read(&monitor, buffer, sizeof(buffer), &n, &event) == MULIB_UDEV_LIMIT && !n);
    mode = 5;
    assert(mulib_udev_monitor_read(&monitor, buffer, sizeof(buffer), &n, &event) == MULIB_UDEV_INVALID && !n);
    assert(!memcmp(&event, &old, sizeof(event)));
    mode = 2; calls = 0;
    assert(mulib_udev_monitor_read(&monitor, buffer, sizeof(buffer), &n, &event) == MULIB_UDEV_OK);
    assert(calls == 2 && n && !strcmp(mulib_udev_get(&event, "SUBSYSTEM"), "input"));
    return 0;
}
#else
int main(void) { return 0; }
#endif
