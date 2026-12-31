// SPDX-License-Identifier: GPL-2.0-only
/* Explicit opt-in Linux miscdevice demonstrating the ArchCompute kernel UAPI.
 * It implements bounded pure operations, never arbitrary code, DMA or MMIO. */
#include <linux/module.h>
#include <linux/fs.h>
#include <linux/miscdevice.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include "archcompute/kdev.h"

static long ac_ioctl(struct file *file, unsigned int command, unsigned long arg)
{
    void __user *user = (void __user *)arg;
    struct ac_kdev_request *r;
    unsigned int i;
    __u32 sum = 0;
    long err = 0;
    (void)file;
    if (command == AC_KDEV_CAPS) {
        struct ac_kdev_caps caps = { AC_KDEV_VERSION, AC_KDEV_MAX_WORDS, AC_KDEV_OPS, 0 };
        return copy_to_user(user, &caps, sizeof(caps)) ? -EFAULT : 0;
    }
    if (command != AC_KDEV_EXEC)
        return -ENOTTY;
    r = memdup_user(user, sizeof(*r));
    if (IS_ERR(r))
        return PTR_ERR(r);
    if (r->version != AC_KDEV_VERSION || !r->count || r->count > AC_KDEV_MAX_WORDS ||
        !r->operation || r->operation > 9 || r->output_count) {
        err = -EINVAL;
        goto out;
    }
    memset(r->out, 0, sizeof(r->out));
    for (i = 0; i < r->count; ++i) {
        __u32 a = r->a[i], b = r->b[i], v = 0;
        switch (r->operation) {
        case 1: v = a + b; break;
        case 2: v = a - b; break;
        case 3: v = a * b; break;
        case 4: v = a & b; break;
        case 5: v = a | b; break;
        case 6: v = a ^ b; break;
        case 7: v = min(a, b); break;
        case 8: v = max(a, b); break;
        case 9: sum += a; break;
        }
        if (r->operation != 9)
            r->out[i] = v;
    }
    if (r->operation == 9) {
        r->out[0] = sum;
        r->output_count = 1;
    } else {
        r->output_count = r->count;
    }
    if (copy_to_user(user, r, sizeof(*r)))
        err = -EFAULT;
out:
    kfree(r);
    return err;
}
static const struct file_operations ac_ops = {
    .owner = THIS_MODULE,
    .unlocked_ioctl = ac_ioctl,
#ifdef CONFIG_COMPAT
    .compat_ioctl = compat_ptr_ioctl,
#endif
};
static struct miscdevice ac_device = {
    .minor = MISC_DYNAMIC_MINOR,
    .name = "archcompute-demo",
    .fops = &ac_ops,
    .mode = 0600,
};
module_misc_device(ac_device);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("ArchCompute bounded virtual compute driver demonstrator");
