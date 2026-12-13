#include "mulib-udev.h"
#include "mulib-evdev.h"
#include <cassert>
#include <cstring>

int main()
{
    const char packet[] = "add@/devices/test\0DEVNAME=null\0SUBSYSTEM=mem\0";
    mulib_udev_event_t event = {};
    mulib_devfs dev;
    mulib_devfs_device identity = {1, 3, MULIB_DEVFS_CHAR};
    mulib_evdev_bits bits = {};
    char path[64];
    bits.bytes[0] = 4;
    assert(mulib_evdev_has_bit(&bits, 2));
    assert(mulib_udev_parse(packet, sizeof(packet), &event) == MULIB_UDEV_OK);
    assert(mulib_devfs_init(&dev, nullptr) == MULIB_VFS_OK);
    assert(mulib_udev_devnode_path(&event, &dev, path, sizeof(path)) == MULIB_VFS_OK);
    assert(std::strcmp(path, "/dev/null") == 0);
    assert(mulib_devfs_sysfs_path(&identity, path, sizeof(path)) == MULIB_VFS_OK);
    assert(std::strcmp(path, "dev/char/1:3") == 0);
    return 0;
}
