#define MULIB_IMPL_VFS
#define MULIB_IMPL_DEVFS
#include "mulib-devfs.h"
#include <assert.h>
#include <string.h>

int main(void)
{
    mulib_devfs dev;
    mulib_devfs_device device = {1, 3, MULIB_DEVFS_CHAR};
    char path[64];

    assert(mulib_devfs_init(&dev, NULL) == MULIB_VFS_OK);
    assert(mulib_devfs_resolve(&dev, "null", path, sizeof(path)) == MULIB_VFS_OK);
    assert(!strcmp(path, "/dev/null"));
#ifdef __linux__
    assert(mulib_devfs_stat(&dev, "null", &device) == MULIB_VFS_OK);
    assert(device.kind == MULIB_DEVFS_CHAR && device.major_id == 1 && device.minor_id == 3);
#endif
    assert(mulib_devfs_sysfs_path(&device, path, sizeof(path)) == MULIB_VFS_OK);
    assert(!strcmp(path, "dev/char/1:3"));
    return 0;
}
