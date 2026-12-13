#define _POSIX_C_SOURCE 200809L
#define MULIB_IMPL_VFS
#define MULIB_IMPL_DEVFS
#include "mulib-devfs.h"
#include <assert.h>
#include <string.h>

static void paths(void)
{
    mulib_devfs dev;
    mulib_devfs_device id = {UINT32_MAX, UINT32_MAX, MULIB_DEVFS_BLOCK};
    char out[128] = "sentinel";
    const char *bad[] = {"", "/x", ".", "..", "a/../b", "a//b", "a/", "a\\b", "a\nb"};
    size_t i;
    assert(mulib_devfs_init(&dev, "/dev/./") == MULIB_VFS_OK);
    for (i = 0; i < sizeof(bad) / sizeof(*bad); ++i) {
        assert(mulib_devfs_resolve(&dev, bad[i], out, sizeof(out)) == MULIB_VFS_EINVAL);
        assert(!strcmp(out, "sentinel"));
    }
    assert(mulib_devfs_resolve(&dev, "null", out, 9) == MULIB_VFS_ELIMIT);
    assert(!strcmp(out, "sentinel"));
    assert(mulib_devfs_resolve(&dev, "null", out, 10) == MULIB_VFS_OK);
    assert(!strcmp(out, "/dev/null"));
    assert(mulib_devfs_init(&dev, "/") == MULIB_VFS_OK);
    assert(mulib_devfs_resolve(&dev, "x", out, sizeof(out)) == MULIB_VFS_OK);
    assert(!strcmp(out, "/x"));
    assert(mulib_devfs_sysfs_path(&id, out, sizeof(out)) == MULIB_VFS_OK);
    assert(!strcmp(out, "dev/block/4294967295:4294967295"));
    strcpy(out, "sentinel");
    assert(mulib_devfs_sysfs_path(&id, out, 5) == MULIB_VFS_ELIMIT);
    assert(!strcmp(out, "sentinel"));
    id.kind = MULIB_DEVFS_ANY;
    assert(mulib_devfs_sysfs_path(&id, out, sizeof(out)) == MULIB_VFS_EINVAL);
    assert(!strcmp(out, "sentinel"));
}

#ifdef __linux__
#include <fcntl.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

struct counts { int aliases; int stop; };
static int visit(void *user, const char *name, const mulib_devfs_device *id)
{
    struct counts *counts = (struct counts *)user;
    assert(!strcmp(name, "alias"));
    assert(id->kind == MULIB_DEVFS_CHAR);
    ++counts->aliases;
    return counts->stop;
}

static void native(void)
{
    char root[] = "/tmp/devfs-test-XXXXXX";
    char path[256];
    mulib_devfs dev;
    mulib_devfs_device id, actual, wrong;
    struct counts counts = {0, 0};
    int fd = -99, file;
    assert(mkdtemp(root));
    assert(mulib_devfs_init(&dev, root) == MULIB_VFS_OK);
    assert(snprintf(path, sizeof(path), "%s/alias", root) > 0);
    assert(symlink("/dev/null", path) == 0);
    assert(snprintf(path, sizeof(path), "%s/dangling", root) > 0);
    assert(symlink("missing", path) == 0);
    assert(snprintf(path, sizeof(path), "%s/file", root) > 0);
    file = open(path, O_CREAT | O_WRONLY | O_EXCL, 0600);
    assert(file >= 0 && close(file) == 0);
    assert(snprintf(path, sizeof(path), "%s/sub", root) > 0);
    assert(mkdir(path, 0700) == 0);
    assert(snprintf(path, sizeof(path), "%s/fifo", root) > 0);
    assert(mkfifo(path, 0600) == 0);

    assert(mulib_devfs_stat(&dev, "alias", &id) == MULIB_VFS_OK);
    assert(id.kind == MULIB_DEVFS_CHAR);
    actual = id;
    assert(mulib_devfs_stat(&dev, "file", &actual) == MULIB_VFS_EFORMAT);
    assert(actual.kind == id.kind && actual.major_id == id.major_id && actual.minor_id == id.minor_id);
    assert(mulib_devfs_stat(&dev, "sub", &actual) == MULIB_VFS_EISDIR);
    assert(mulib_devfs_stat(&dev, "dangling", &actual) == MULIB_VFS_ENOENT);
    assert(mulib_devfs_open(&dev, "fifo", MULIB_DEVFS_ANY, &fd) == MULIB_VFS_EFORMAT);
    assert(fd == -99);
    wrong = id;
    wrong.kind = MULIB_DEVFS_BLOCK;
    assert(mulib_devfs_open_device(&dev, "alias", &wrong, &fd) == MULIB_VFS_EFORMAT);
    assert(fd == -99);
    assert(mulib_devfs_open_device(&dev, "alias", &id, &fd) == MULIB_VFS_OK);
    assert((fcntl(fd, F_GETFD) & FD_CLOEXEC) != 0);
    assert((fcntl(fd, F_GETFL) & O_NONBLOCK) != 0);
    assert(mulib_devfs_fstat(fd, &actual) == MULIB_VFS_OK);
    assert(actual.kind == id.kind && actual.major_id == id.major_id && actual.minor_id == id.minor_id);
    assert(close(fd) == 0);
    assert(mulib_devfs_list(&dev, NULL, MULIB_DEVFS_ANY, visit, &counts) == MULIB_VFS_OK);
    assert(counts.aliases == 1);
    counts.stop = 1;
    assert(mulib_devfs_list(&dev, NULL, MULIB_DEVFS_CHAR, visit, &counts) == MULIB_VFS_ECANCELED);
    assert(counts.aliases == 2);
    assert(mulib_devfs_list(&dev, NULL, MULIB_DEVFS_BLOCK, visit, &counts) == MULIB_VFS_OK);
    assert(counts.aliases == 2);

    assert(snprintf(path, sizeof(path), "%s/alias", root) > 0 && unlink(path) == 0);
    assert(snprintf(path, sizeof(path), "%s/dangling", root) > 0 && unlink(path) == 0);
    assert(snprintf(path, sizeof(path), "%s/file", root) > 0 && unlink(path) == 0);
    assert(snprintf(path, sizeof(path), "%s/fifo", root) > 0 && unlink(path) == 0);
    assert(snprintf(path, sizeof(path), "%s/sub", root) > 0 && rmdir(path) == 0);
    assert(rmdir(root) == 0);
}
#endif

int main(void)
{
    paths();
#ifdef __linux__
    native();
#endif
    return 0;
}
