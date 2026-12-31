#ifndef ARCHCOMPUTE_KDEV_H
#define ARCHCOMPUTE_KDEV_H
/* Linux kernel/userspace fixed-layout UAPI, no pointers or native size_t.
 * Device owners explicitly grant access. This demonstrator is a CPU service
 * in kernel space, NOT a hardware accelerator or raw device-access mechanism. */
#include <linux/types.h>
#include <linux/ioctl.h>
#define AC_KDEV_VERSION 1u
#define AC_KDEV_MAX_WORDS 256u
#define AC_KDEV_OPS 0x3feu
struct ac_kdev_caps {
    __u32 version, max_words, operations, reserved;
};
struct ac_kdev_request {
    __u32 version, operation, count, output_count;
    __u32 a[AC_KDEV_MAX_WORDS], b[AC_KDEV_MAX_WORDS], out[AC_KDEV_MAX_WORDS];
};
#define AC_KDEV_CAPS _IOR('A',0x71,struct ac_kdev_caps)
#define AC_KDEV_EXEC _IOWR('A',0x72,struct ac_kdev_request)
#endif
