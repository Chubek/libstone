#define MULIB_IMPL_PARSEC
#define MULIB_IMPL_VFS
#define MULIB_IMPL_DEVFS
#define MULIB_IMPL_SYSFS
#define MULIB_IMPL_UDEV
#include "mulib-udev.h"
#include <assert.h>
#include <string.h>
int main(void) {
    const char packet[] = "add@/devices/example\0ACTION=add\0SUBSYSTEM=input\0DEVNAME=input/event0\0";
    mulib_udev_event_t event;
    mulib_devfs dev;
    mulib_udev_properties properties;
    mulib_udev_runtime_records records;
    mulib_udev_span value;
    mulib_udev_filter filter = {"add", "input", NULL, "example", NULL, NULL};
    static mulib_udev_db db;
    mulib_udev_rule rule = {"add", "input", "exam*", NULL, NULL, 0,
                            "CLASS", "keyboard"};
    const char sysfs_uevent[] = "MAJOR=13\nMINOR=64\nDEVNAME=input/event0\n";
    const char runtime_data[] = "S:input/by-id/example\nG:seat\nE:ID_INPUT=1\n";
    char path[64];
    assert(mulib_udev_parse(packet,sizeof(packet),&event) == MULIB_UDEV_OK);
    assert(!strcmp(mulib_udev_get(&event,"SUBSYSTEM"),"input"));
    assert(mulib_udev_match(&event, &filter) == 1);
    assert(mulib_udev_db_apply(&db, &event, &rule, 1) == MULIB_UDEV_OK);
    assert(!strcmp(mulib_udev_db_get(mulib_udev_db_find(&db, event.path),
                                     "CLASS"), "keyboard"));
    assert(mulib_udev_properties_parse(sysfs_uevent, sizeof(sysfs_uevent)-1, &properties) == MULIB_UDEV_OK);
    assert(mulib_udev_properties_get(&properties, "DEVNAME", &value) && value.length == 12);
    assert(mulib_udev_runtime_records_parse(runtime_data, sizeof(runtime_data)-1, &records) == MULIB_UDEV_OK);
    assert(records.count == 3 && records.entries[1].tag == 'G');
    assert(mulib_devfs_init(&dev, NULL) == MULIB_VFS_OK);
    assert(mulib_udev_devnode_path(&event, &dev, path, sizeof(path)) == MULIB_VFS_OK);
    assert(!strcmp(path, "/dev/input/event0"));
    return 0;
}
