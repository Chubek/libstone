#define MULIB_IMPL_PARSEC
#define MULIB_IMPL_VFS
#define MULIB_IMPL_DEVFS
#define MULIB_IMPL_SYSFS
#define MULIB_IMPL_UDEV
#include "mulib-udev.h"
#include <assert.h>
#include <string.h>
static int attr(void *user, int parent, const char *name, char *value,
                size_t capacity, size_t *length) {
    const char *text;
    size_t n;
    (void)user;
    text = !parent && !strcmp(name, "vendor") ? "ACME\n"
           : parent && !strcmp(name, "serial") ? "1234\n" : NULL;
    if (!text) return 0;
    n = strlen(text);
    if (n >= capacity) return -1;
    memcpy(value, text, n + 1);
    if (length) *length = n;
    return 1;
}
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
    const char rule_text[] =
        "# synthetic rules file\n"
        "KERNEL==\"example\", SUBSYSTEM==\"input\", ATTR{vendor}==\"ACME\", \\\n"
        "  ENV{CLASS}=\"keyboard\", TAG+=\"seat\", SYMLINK+=\"input/by-id/example\"\n"
        "KERNEL==\"example\", RUN+=\"/bin/true\", MODE=\"0600\"\n";
    mulib_udev_rules parsed;
    mulib_udev_rules_error error;
    mulib_udev_rules_result evaluated;
    mulib_udev_rules_context context;
    mulib_udev_rules_variable environment = {"DEVTYPE", "keyboard"};
    mulib_udev_db_record generated;
    char path[64];
    assert(mulib_udev_parse(packet,sizeof(packet),&event) == MULIB_UDEV_OK);
    assert(!strcmp(mulib_udev_get(&event,"SUBSYSTEM"),"input"));
    assert(mulib_udev_match(&event, &filter) == 1);
    assert(mulib_udev_db_apply(&db, &event, &rule, 1) == MULIB_UDEV_OK);
    assert(!strcmp(mulib_udev_db_get(mulib_udev_db_find(&db, event.path),
                                     "CLASS"), "keyboard"));
    memset(&context, 0, sizeof(context));
    context.sysname = "example";
    context.subsystem = "input";
    context.action = "add";
    context.env = &environment;
    context.env_count = 1;
    context.attr = attr;
    assert(mulib_udev_rules_parse(rule_text, sizeof(rule_text)-1, &parsed,
                                  &error) == MULIB_UDEV_OK);
    assert(parsed.count == 2 && error.code == MULIB_UDEV_RULES_ERROR_NONE);
    assert(mulib_udev_rules_eval(&parsed, &context, &evaluated) == MULIB_UDEV_OK);
    assert(evaluated.matched_lines == 2 && evaluated.applied == 3
           && evaluated.inert == 2);
    memset(&generated, 0, sizeof(generated));
    memcpy(generated.path, "/devices/example", sizeof("/devices/example"));
    assert(mulib_udev_rules_store(&evaluated, &generated) == MULIB_UDEV_OK);
    assert(!strcmp(mulib_udev_db_get(&generated, "CLASS"), "keyboard"));
    assert(!strcmp(mulib_udev_db_get(&generated, "TAG"), "seat"));
    assert(!strcmp(mulib_udev_db_get(&generated, "SYMLINK"),
                   "input/by-id/example"));
    assert(!mulib_udev_db_get(&generated, "MODE"));
    assert(mulib_udev_properties_parse(sysfs_uevent, sizeof(sysfs_uevent)-1, &properties) == MULIB_UDEV_OK);
    assert(mulib_udev_properties_get(&properties, "DEVNAME", &value) && value.length == 12);
    assert(mulib_udev_runtime_records_parse(runtime_data, sizeof(runtime_data)-1, &records) == MULIB_UDEV_OK);
    assert(records.count == 3 && records.entries[1].tag == 'G');
    assert(mulib_devfs_init(&dev, NULL) == MULIB_VFS_OK);
    assert(mulib_udev_devnode_path(&event, &dev, path, sizeof(path)) == MULIB_VFS_OK);
    assert(!strcmp(path, "/dev/input/event0"));
    return 0;
}
