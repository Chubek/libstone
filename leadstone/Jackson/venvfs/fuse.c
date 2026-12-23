#include "dombuild/service_internal.h"
#ifdef DOMBUILD_HAVE_FUSE
#define FUSE_USE_VERSION 31
#include <fuse3/fuse.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <dirent.h>
#include <errno.h>
#include <unistd.h>
#include <string.h>
#include <stdlib.h>

static int path_for(const char *path, char out[4096]) {
    const char *root = fuse_get_context()->private_data;
    if (snprintf(out, 4096, "%s%s", root, path) >= 4096) return -ENAMETOOLONG;
    return 0;
}
static int fs_stat(const char *path, struct stat *st, struct fuse_file_info *fi) {
    (void)fi; char p[4096]; int rc = path_for(path, p);
    if (rc) return rc;
    return lstat(p, st) ? -errno : 0;
}
static int fs_link(const char *path, char *buf, size_t size) {
    char p[4096]; int rc = path_for(path, p); if (rc) return rc;
    ssize_t n = readlink(p, buf, size - 1); if (n < 0) return -errno;
    buf[n] = 0; return 0;
}
static int fs_dir(const char *path, void *buf, fuse_fill_dir_t fill, off_t off,
                  struct fuse_file_info *fi, enum fuse_readdir_flags flags) {
    (void)off; (void)fi; (void)flags; char p[4096]; int rc = path_for(path, p); if (rc) return rc;
    DIR *dir = opendir(p); if (!dir) return -errno;
    struct dirent *e;
    while ((e = readdir(dir))) if (fill(buf, e->d_name, NULL, 0, 0)) break;
    closedir(dir); return 0;
}
static int fs_open(const char *path, struct fuse_file_info *fi) {
    if ((fi->flags & O_ACCMODE) != O_RDONLY) return -EROFS;
    char p[4096]; int rc = path_for(path, p); if (rc) return rc;
    int fd = open(p, O_RDONLY); if (fd < 0) return -errno;
    fi->fh = (uint64_t)fd; return 0;
}
static int fs_read(const char *path, char *buf, size_t size, off_t off, struct fuse_file_info *fi) {
    (void)path; ssize_t n = pread((int)fi->fh, buf, size, off); return n < 0 ? -errno : (int)n;
}
static int fs_release(const char *path, struct fuse_file_info *fi) { (void)path; close((int)fi->fh); return 0; }
int dbld_fuse_mount(dbld_store *s, const char *root, const char *mountpoint) {
    if (dbld_mkdirs(mountpoint)) return dbld_fail(s, "cannot create mountpoint");
    struct fuse_operations ops = { .getattr = fs_stat, .readlink = fs_link, .readdir = fs_dir,
        .open = fs_open, .read = fs_read, .release = fs_release };
    char *argv[] = {"DOMBuild-VenvFS", (char *)mountpoint, "-f", "-o", "ro,default_permissions", NULL};
    int rc = fuse_main(5, argv, &ops, (void *)root);
    return rc ? dbld_fail(s, "FUSE mount failed (%d)", rc) : 0;
}
#else
int dbld_fuse_mount(dbld_store *s, const char *root, const char *mountpoint) {
    (void)root; (void)mountpoint;
    return dbld_fail(s, "FUSE support was disabled at build time");
}
#endif
