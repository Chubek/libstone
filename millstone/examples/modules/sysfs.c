#define MULIB_IMPL_VFS
#define MULIB_IMPL_SYSFS
#include "mulib-sysfs.h"
#include <assert.h>
#include <string.h>
static int count_child(void *user, const char *name, const mulib_vfs_stat *info) {
    size_t *count = (size_t *)user;
    assert(name && info && info->kind == MULIB_VFS_FILE);
    ++*count;
    return 0;
}
int main(void) {
    mulib_vfs vfs; mulib_vfs_mem mem; mulib_vfs_ops ops = mulib_vfs_mem_ops();
    mulib_sysfs sys; uint64_t speed, vendor; uint32_t major_id, minor_id; int enabled;
    char path[64]; size_t count = 0; mulib_vfs_stat info;
    assert(mulib_vfs_init(&vfs, 1) == MULIB_VFS_OK);
    assert(mulib_vfs_mem_init(&mem, 5, 128) == MULIB_VFS_OK);
    assert(mulib_vfs_mem_mkdir(&mem, "/device") == MULIB_VFS_OK);
    assert(mulib_vfs_mem_put(&mem, "/device/speed", "1000\n", 5) == MULIB_VFS_OK);
    assert(mulib_vfs_mem_put(&mem, "/device/enabled", "0\n", 2) == MULIB_VFS_OK);
    assert(mulib_vfs_mem_put(&mem, "/device/vendor", "0x8086\n", 7) == MULIB_VFS_OK);
    assert(mulib_vfs_mem_put(&mem, "/device/dev", "226:0\n", 6) == MULIB_VFS_OK);
    assert(mulib_vfs_mount(&vfs, "/sys", &ops, &mem) == MULIB_VFS_OK);
    assert(mulib_sysfs_init(&sys, &vfs, "/sys", 128) == MULIB_VFS_OK);
    assert(mulib_sysfs_getstat(&sys, NULL, &info) == MULIB_VFS_OK && info.kind == MULIB_VFS_DIRECTORY);
    assert(mulib_sysfs_list(&sys, "device", count_child, &count) == MULIB_VFS_OK && count == 4);
    assert(mulib_sysfs_resolve(&sys, "device/dev", path, sizeof(path)) == MULIB_VFS_OK);
    assert(strcmp(path, "/sys/device/dev") == 0);
    assert(mulib_sysfs_read_devnum(&sys, "device/dev", &major_id, &minor_id) == MULIB_VFS_OK);
    assert(major_id == 226 && minor_id == 0);
    assert(mulib_sysfs_read_hex_u64(&sys, "device/vendor", &vendor) == MULIB_VFS_OK);
    assert(vendor == 0x8086);
    assert(mulib_sysfs_read_u64(&sys, "device/speed", &speed) == MULIB_VFS_OK && speed == 1000);
    assert(mulib_sysfs_write_bool(&sys, "device/enabled", 1) == MULIB_VFS_OK);
    assert(mulib_sysfs_read_bool(&sys, "device/enabled", &enabled) == MULIB_VFS_OK && enabled == 1);
    assert(mulib_sysfs_write_bool(&sys, "../escape", 1) == MULIB_VFS_EINVAL);
    mulib_vfs_free(&vfs); mulib_vfs_mem_free(&mem);
    return 0;
}
