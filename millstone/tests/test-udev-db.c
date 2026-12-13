#define MULIB_IMPL_VFS
#define MULIB_IMPL_SYSFS
#define MULIB_IMPL_DEVFS
#define MULIB_IMPL_PARSEC
#define MULIB_IMPL_UDEV
#include "mulib-udev.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static mulib_udev_db db, before;

static void runtime_database(void)
{
    const char contents[] = "S:char/1:3\nE:ID_VENDOR=Example\nI:42\nG:seat\nQ:seat\nV:1\nE:EMPTY=\nZ:future\n";
    const char duplicate[] = "E:A=1\nE:A=2\n";
    mulib_vfs vfs;
    mulib_vfs_mem mem;
    mulib_vfs_ops ops = mulib_vfs_mem_ops();
    mulib_sysfs runtime;
    mulib_devfs_device identity = {1, 3, MULIB_DEVFS_CHAR};
    mulib_udev_properties props, saved;
    mulib_udev_runtime_records records, records_saved;
    mulib_udev_span value;
    char buffer[128];
    size_t n;
    assert(mulib_udev_runtime_parse(contents, sizeof(contents)-1, &props) == MULIB_UDEV_OK);
    assert(props.count == 2 && mulib_udev_properties_get(&props, "ID_VENDOR", &value));
    assert(value.length == 7 && !memcmp(value.data, "Example", 7));
    assert(mulib_udev_runtime_records_parse(contents, sizeof(contents)-1, &records) == MULIB_UDEV_OK);
    assert(records.count == 8 && records.entries[0].tag == 'S');
    assert(records.entries[0].value.length == 8 && !memcmp(records.entries[0].value.data, "char/1:3", 8));
    assert(records.entries[7].tag == 'Z' && records.entries[7].value.length == 6);
    records_saved = records;
    assert(mulib_udev_runtime_records_parse("E:ok\nbad\n", 9, &records) == MULIB_UDEV_INVALID);
    assert(!memcmp(&records, &records_saved, sizeof(records)));
    assert(mulib_udev_runtime_records_parse("E:x\0y", 5, &records) == MULIB_UDEV_INVALID);
    assert(mulib_udev_runtime_records_parse(contents, 65537, &records) == MULIB_UDEV_LIMIT);
    {
        char many[516];
        for (size_t i = 0; i < 129; ++i) memcpy(many + i * 4, "G:x\n", 4);
        assert(mulib_udev_runtime_records_parse(many, sizeof(many), &records) == MULIB_UDEV_LIMIT);
        assert(!memcmp(&records, &records_saved, sizeof(records)));
    }
    saved = props;
    assert(mulib_udev_runtime_parse(duplicate, sizeof(duplicate)-1, &props) == MULIB_UDEV_INVALID);
    assert(!memcmp(&saved, &props, sizeof(props)));
    assert(mulib_udev_runtime_parse("E:=x\n", 5, &props) == MULIB_UDEV_INVALID);
    assert(mulib_udev_runtime_parse(contents, 65537, &props) == MULIB_UDEV_LIMIT);
    assert(mulib_vfs_init(&vfs, 1) == 0 && mulib_vfs_mem_init(&mem, 5, 128) == 0);
    assert(mulib_vfs_mem_put(&mem, "/c1:3", contents, sizeof(contents)-1) == 0);
    assert(mulib_vfs_mem_put(&mem, "/n7", contents, sizeof(contents)-1) == 0);
    assert(mulib_vfs_mem_put(&mem, "/+usb:1-1", contents, sizeof(contents)-1) == 0);
    assert(mulib_vfs_mem_put(&mem, "/n8", "E:lower=value\n", 14) == 0);
    assert(mulib_vfs_mount(&vfs, "/data", &ops, &mem) == 0);
    assert(mulib_sysfs_init(&runtime, &vfs, "/data", 128) == 0);
    assert(mulib_udev_runtime_read(&runtime, &identity, buffer, sizeof(buffer), &n, &props) == 0);
    assert(n == sizeof(contents)-1 && mulib_udev_properties_get(&props, "ID_VENDOR", &value));
    assert(value.length == 7 && !memcmp(value.data, "Example", 7));
    assert(mulib_udev_runtime_read_id(&runtime, "n7", buffer, sizeof(buffer), &n, &props) == 0);
    assert(mulib_udev_runtime_records_parse(buffer, n, &records) == MULIB_UDEV_OK && records.count == 8);
    assert(mulib_udev_runtime_read_id(&runtime, "n8", buffer, sizeof(buffer), &n, &props) == MULIB_VFS_EFORMAT);
    assert(mulib_udev_runtime_read_records_id(&runtime, "n8", buffer, sizeof(buffer), &n, &records) == 0);
    assert(records.count == 1 && records.entries[0].value.length == 11);
    assert(mulib_udev_runtime_read_id(&runtime, "+usb:1-1", buffer, sizeof(buffer), &n, &props) == 0);
    saved = props;
    {
        const char *invalid[] = {"../n7", "n7/../c1:3", "n", "n7x", "c1", "c1:", "b:2", "+:x", "+usb:", "other"};
        for (size_t i = 0; i < sizeof(invalid)/sizeof(invalid[0]); ++i) {
            assert(mulib_udev_runtime_read_id(&runtime, invalid[i], buffer, sizeof(buffer), &n, &props) == MULIB_VFS_EINVAL);
            assert(n == 0 && !buffer[0] && !memcmp(&saved, &props, sizeof(props)));
        }
    }
    identity.kind = MULIB_DEVFS_BLOCK;
    assert(mulib_udev_runtime_read(&runtime, &identity, buffer, sizeof(buffer), &n, &props) == MULIB_VFS_ENOENT && !n);
    mulib_vfs_free(&vfs);
    mulib_vfs_mem_free(&mem);
}

static void limits(void)
{
    char packet[2048], large[257];
    size_t n;
    mulib_udev_event_t e;
    mulib_udev_rule rule = {NULL, NULL, NULL, NULL, NULL, 0, "X", large};
    memset(large, 'x', sizeof(large) - 1);
    large[sizeof(large) - 1] = 0;
    n = (size_t)snprintf(packet, sizeof(packet), "add@/limits") + 1;
    for (unsigned i = 0; i < 33; ++i)
        n += (size_t)snprintf(packet + n, sizeof(packet) - n, "K%u=x", i) + 1;
    assert(mulib_udev_parse(packet, n, &e) == MULIB_UDEV_OK);
    before = db;
    assert(mulib_udev_db_apply(&db, &e, NULL, 0) == MULIB_UDEV_LIMIT);
    assert(!memcmp(&db, &before, sizeof(db)));
    assert(mulib_udev_parse("add@/limits\0", 12, &e) == MULIB_UDEV_OK);
    assert(mulib_udev_db_apply(&db, &e, &rule, 1) == MULIB_UDEV_LIMIT);
    assert(!memcmp(&db, &before, sizeof(db)));
}

int main(void)
{
    const char add[] = "add@/devices/event0\0SUBSYSTEM=input\0FOO=old\0";
    const char change[] = "change@/devices/event0\0SUBSYSTEM=input\0";
    const char remove[] = "remove@/devices/event0\0";
    mulib_udev_event_t e;
    mulib_udev_rule rules[] = {
        {"a*", "in?ut", "event?", "FOO", "o*", 0, "FOO", "new"},
        {NULL, NULL, NULL, "FOO", "n?w", 0, "RESULT", "yes"},
        {NULL, NULL, NULL, "MISSING", "*", 1, "BAD", "yes"}
    };
    const mulib_udev_db_record *r;
    char packet[128];
    assert(mulib_udev_parse(add, sizeof(add), &e) == MULIB_UDEV_OK);
    assert(mulib_udev_db_apply(&db, &e, rules, 3) == MULIB_UDEV_OK);
    r = mulib_udev_db_find(&db, "/devices/event0");
    assert(r && !strcmp(mulib_udev_db_get(r, "FOO"), "new"));
    assert(!strcmp(mulib_udev_db_get(r, "RESULT"), "yes"));
    assert(!mulib_udev_db_get(r, "BAD"));
    before = db;
    rules[1].set_key = "bad";
    assert(mulib_udev_db_apply(&db, &e, rules, 3) == MULIB_UDEV_INVALID);
    assert(!memcmp(&db, &before, sizeof(db)));
    rules[1].set_key = "RESULT";
    assert(mulib_udev_db_apply(&db, &e, rules, 33) == MULIB_UDEV_LIMIT);
    assert(!memcmp(&db, &before, sizeof(db)));
    assert(mulib_udev_parse(change, sizeof(change), &e) == MULIB_UDEV_OK);
    assert(mulib_udev_db_apply(&db, &e, NULL, 0) == MULIB_UDEV_OK);
    r = mulib_udev_db_find(&db, "/devices/event0");
    assert(r && !mulib_udev_db_get(r, "FOO"));
    for (unsigned i = 1; i < 32; ++i) {
        int n = snprintf(packet, sizeof(packet), "add@/devices/%u", i);
        assert(n > 0);
        assert(mulib_udev_parse(packet, (size_t)n + 1, &e) == MULIB_UDEV_OK);
        assert(mulib_udev_db_apply(&db, &e, NULL, 0) == MULIB_UDEV_OK);
    }
    before = db;
    assert(mulib_udev_parse("add@/overflow\0", 14, &e) == MULIB_UDEV_OK);
    assert(mulib_udev_db_apply(&db, &e, NULL, 0) == MULIB_UDEV_LIMIT);
    assert(!memcmp(&db, &before, sizeof(db)));
    assert(mulib_udev_parse(remove, sizeof(remove), &e) == MULIB_UDEV_OK);
    assert(mulib_udev_db_apply(&db, &e, NULL, 0) == MULIB_UDEV_OK);
    assert(!mulib_udev_db_find(&db, "/devices/event0") && db.count == 31);
    assert(mulib_udev_db_apply(&db, &e, NULL, 0) == MULIB_UDEV_OK);
    limits();
    runtime_database();
    return 0;
}
