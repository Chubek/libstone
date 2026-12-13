#define MULIB_IMPL_VFS
#define MULIB_IMPL_SYSFS
#define MULIB_IMPL_DEVFS
#define MULIB_IMPL_PARSEC
#define MULIB_IMPL_UDEV
#include "mulib-udev.h"
#include <assert.h>
#include <string.h>

static void
properties(void)
{
    const char text[] = "MAJOR=1\nMINOR=3\nDEVNAME=path=foo\nEMPTY=\n";
    const char dup[] = "A=x\nA=y\n";
    const char embedded[] = {'A', '=', 'x', '\0', 'y'};
    char many[1024];
    mulib_udev_properties p, before;
    mulib_udev_span value = {"old", 3};
    size_t n = 0;
    assert(mulib_udev_properties_parse(text, sizeof(text) - 1, &p) == MULIB_UDEV_OK);
    assert(p.count == 4);
    assert(mulib_udev_properties_get(&p, "DEVNAME", &value) && value.length == 8);
    assert(!memcmp(value.data, "path=foo", 8));
    assert(mulib_udev_properties_get(&p, "EMPTY", &value) && !value.length);
    before = p;
    assert(!mulib_udev_properties_get(&p, "ABSENT", &value) && !value.length);
    assert(mulib_udev_properties_parse(dup, sizeof(dup) - 1, &p) == MULIB_UDEV_INVALID);
    assert(!memcmp(&before, &p, sizeof(p)));
    assert(mulib_udev_properties_parse(embedded, sizeof(embedded), &p) == MULIB_UDEV_INVALID);
    assert(mulib_udev_properties_parse("A=x\n\n", 5, &p) == MULIB_UDEV_INVALID);
    assert(mulib_udev_properties_parse("a=x", 3, &p) == MULIB_UDEV_INVALID);
    assert(mulib_udev_properties_parse(NULL, 0, &p) == MULIB_UDEV_OK && !p.count);
    for (unsigned i = 0; i < 65; ++i)
        n += (size_t)snprintf(many + n, sizeof(many) - n, "K%u=v\n", i);
    assert(mulib_udev_properties_parse(many, n, &p) == MULIB_UDEV_LIMIT);
    assert(mulib_udev_properties_parse(text, 65537, &p) == MULIB_UDEV_LIMIT);
}

static void
filters(void)
{
    const char packet[] = "add@/devices/example/event0\0ACTION=add\0SUBSYSTEM=input\0DEVTYPE=foo\0SEQNUM=18446744073709551615\0";
    const char overflow[] = "add@/a\0SEQNUM=18446744073709551616\0";
    const char bad[] = "add@/a\0SEQNUM=1x\0";
    const char missing[] = "add@/a\0";
    mulib_udev_event_t e;
    mulib_udev_filter filter = {"add", "input", "foo", "event0", "DEVTYPE", "foo"};
    uint64_t seq = 7;
    assert(mulib_udev_parse(packet, sizeof(packet), &e) == MULIB_UDEV_OK);
    assert(mulib_udev_match(&e, &filter) == 1);
    assert(mulib_udev_seqnum(&e, &seq) == MULIB_VFS_OK && seq == UINT64_MAX);
    filter.sysname = "event1";
    assert(!mulib_udev_match(&e, &filter));
    filter.property_value = NULL;
    assert(mulib_udev_match(&e, &filter) == MULIB_UDEV_INVALID);
    assert(mulib_udev_parse(overflow, sizeof(overflow), &e) == MULIB_UDEV_OK);
    assert(mulib_udev_seqnum(&e, &seq) == MULIB_VFS_ELIMIT && seq == UINT64_MAX);
    assert(mulib_udev_parse(bad, sizeof(bad), &e) == MULIB_UDEV_OK);
    assert(mulib_udev_seqnum(&e, &seq) == MULIB_VFS_EFORMAT && seq == UINT64_MAX);
    assert(mulib_udev_parse(missing, sizeof(missing), &e) == MULIB_UDEV_OK);
    assert(mulib_udev_seqnum(&e, &seq) == MULIB_VFS_ENOENT && seq == UINT64_MAX);
}

static int
visit_item(void *user, const char *name, const char *relative)
{
    unsigned *count = (unsigned *)user;
    assert(!strcmp(name, "item"));
    assert(!strcmp(relative, "class/input/item"));
    ++*count;
    return 0;
}

static int
stop_item(void *user, const char *name, const char *relative)
{
    visit_item(user, name, relative);
    return 1;
}

static void
read_properties(void)
{
    mulib_vfs vfs;
    mulib_vfs_mem mem;
    mulib_vfs_ops ops = mulib_vfs_mem_ops();
    mulib_sysfs sys;
    mulib_udev_properties p, before;
    mulib_udev_span v;
    char text[64];
    size_t n;
    unsigned count = 0;
    assert(mulib_vfs_init(&vfs, 1) == 0);
    assert(mulib_vfs_mem_init(&mem, 8, 64) == 0);
    assert(mulib_vfs_mem_mkdir(&mem, "/class") == 0);
    assert(mulib_vfs_mem_mkdir(&mem, "/class/item") == 0);
    assert(mulib_vfs_mem_mkdir(&mem, "/class/input") == 0);
    assert(mulib_vfs_mem_mkdir(&mem, "/class/input/item") == 0);
    assert(mulib_vfs_mem_put(&mem, "/class/input/not-device", "x", 1) == 0);
    assert(mulib_vfs_mem_put(&mem, "/class/item/uevent", "DEVNAME=null\nMAJOR=1\n", 21) == 0);
    assert(mulib_vfs_mount(&vfs, "/sys", &ops, &mem) == 0);
    assert(mulib_sysfs_init(&sys, &vfs, "/sys", 64) == 0);
    assert(mulib_udev_enumerate_class(&sys, "input", visit_item, &count) == 0 && count == 1);
    assert(mulib_udev_enumerate_class(&sys, "input", stop_item, &count) == MULIB_VFS_ECANCELED && count == 2);
    assert(mulib_udev_enumerate_class(&sys, "../input", visit_item, &count) == MULIB_VFS_EINVAL);
    assert(mulib_udev_enumerate_class(&sys, "missing", visit_item, &count) == MULIB_VFS_ENOENT);
    assert(mulib_udev_read_properties(&sys, "class/item", text, sizeof(text), &n, &p) == 0);
    assert(n == 21 && mulib_udev_properties_get(&p, "DEVNAME", &v));
    assert(v.length == 4 && !memcmp(v.data, "null", 4));
    before = p;
    assert(mulib_vfs_mem_put(&mem, "/class/item/uevent", "INVALID\n", 8) == 0);
    assert(mulib_udev_read_properties(&sys, "class/item", text, sizeof(text), &n, &p) == MULIB_VFS_EFORMAT);
    assert(!n && !text[0] && !memcmp(&p, &before, sizeof(p)));
    assert(mulib_udev_read_properties(&sys, "../escape", text, sizeof(text), &n, &p) == MULIB_VFS_EINVAL);
    mulib_vfs_free(&vfs);
    mulib_vfs_mem_free(&mem);
}

int main(void)
{
    properties();
    filters();
    read_properties();
    return 0;
}
