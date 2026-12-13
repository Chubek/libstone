#define _POSIX_C_SOURCE 200809L
#define MULIB_IMPL_VFS
#define MULIB_IMPL_SYSFS
#include "mulib-sysfs.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(__linux__)
#include <sys/stat.h>
#include <unistd.h>
#endif

static int count(void *user, const char *name, const mulib_vfs_stat *info)
{
  size_t *n = (size_t *)user;
  assert(name && *name && !strchr(name, '/'));
  assert(info->kind == MULIB_VFS_FILE || info->kind == MULIB_VFS_DIRECTORY);
  ++*n;
  return 0;
}
static int stop(void *user, const char *name, const mulib_vfs_stat *info)
{
  count(user, name, info);
  return 1;
}
typedef struct race_context { mulib_vfs_mem mem; mulib_vfs_ops ops; } race_context;
static mulib_vfs_result race_stat(void *ctx, const char *path, mulib_vfs_stat *info)
{
  race_context *race = (race_context *)ctx;
  mulib_vfs_result r = race->ops.stat(&race->mem, path, info);
  if (!r) assert(mulib_vfs_mem_remove(&race->mem, path) == 0);
  return r;
}
static mulib_vfs_result race_write(void *ctx, const char *path, size_t offset,
                                   const void *data, size_t length, size_t *n)
{
  race_context *race = (race_context *)ctx;
  return race->ops.write(&race->mem, path, offset, data, length, n);
}
static void vfs_test(void)
{
  mulib_vfs vfs;
  mulib_vfs_mem mem;
  mulib_vfs_ops ops = mulib_vfs_mem_ops();
  mulib_vfs_ops racing = { NULL, race_write, race_stat, NULL };
  race_context race;
  mulib_sysfs sys;
  mulib_vfs_stat info = { MULIB_VFS_FILE, 99 };
  size_t n = 0;
  char out[8];
  assert(mulib_vfs_init(&vfs, 2) == 0);
  assert(mulib_vfs_mem_init(&mem, 4, 16) == 0);
  assert(mulib_vfs_mem_mkdir(&mem, "/dir") == 0);
  assert(mulib_vfs_mem_put(&mem, "/dir/a", "abc", 3) == 0);
  assert(mulib_vfs_mount(&vfs, "/sys", &ops, &mem) == 0);
  assert(mulib_sysfs_init(&sys, &vfs, "/sys", 8) == 0);
  assert(mulib_sysfs_getstat(&sys, NULL, &info) == 0 && info.kind == MULIB_VFS_DIRECTORY);
  assert(mulib_sysfs_getstat(&sys, "dir/a", &info) == 0 && info.size == 3);
  assert(mulib_sysfs_getstat(&sys, "missing", &info) == MULIB_VFS_ENOENT && info.size == 3);
  assert(mulib_sysfs_getstat(&sys, "../a", &info) == MULIB_VFS_EINVAL);
  assert(mulib_sysfs_list(&sys, "", count, &n) == 0 && n == 1);
  n = 0;
  assert(mulib_sysfs_list(&sys, "dir", stop, &n) == MULIB_VFS_ECANCELED && n == 1);
  assert(mulib_sysfs_list(&sys, "dir/a", count, &n) == MULIB_VFS_ENOTDIR);
  assert(mulib_sysfs_list(&sys, NULL, NULL, NULL) == MULIB_VFS_EINVAL);
  assert(mulib_vfs_mem_init(&race.mem, 2, 16) == 0);
  race.ops = ops;
  assert(mulib_vfs_mem_put(&race.mem, "/a", "old", 3) == 0);
  assert(mulib_vfs_mount(&vfs, "/race", &racing, &race) == 0);
  assert(mulib_sysfs_init(&sys, &vfs, "/race", 8) == 0);
  assert(mulib_sysfs_write(&sys, "a", "x", 1) == 0);
  assert(race.ops.read(&race.mem, "/a", 0, out, sizeof(out), &n) == 0 && n == 1 && out[0] == 'x');
  mulib_vfs_free(&vfs);
  mulib_vfs_mem_free(&race.mem);
  mulib_vfs_mem_free(&mem);
}
#if defined(__linux__)
static void native_test(void)
{
  char root[256], path[512], out[8];
  const char *tmp = getenv("TMPDIR");
  mulib_sysfs sys;
  mulib_vfs_stat info = { MULIB_VFS_FILE, 777 };
  FILE *f;
  size_t n = 0;
  if (!tmp || !*tmp) tmp = "/tmp";
  assert(snprintf(root, sizeof(root), "%s/sysfs-XXXXXX", tmp) > 0);
  assert(mkdtemp(root));
  assert(snprintf(path, sizeof(path), "%s/a", root) > 0);
  f = fopen(path, "wb"); assert(f); assert(fwrite("abc", 1, 3, f) == 3); assert(!fclose(f));
  assert(mulib_sysfs_init(&sys, NULL, root, 3) == 0);
  assert(mulib_sysfs_getstat(&sys, NULL, &info) == 0 && info.kind == MULIB_VFS_DIRECTORY);
  assert(mulib_sysfs_getstat(&sys, "a", &info) == 0 && info.kind == MULIB_VFS_FILE && info.size == 3);
  assert(mulib_sysfs_read(&sys, "a", out, 4, &n) == 0 && n == 3 && !strcmp(out, "abc"));
  assert(mulib_sysfs_read(&sys, "a", out, 3, &n) == MULIB_VFS_ELIMIT && n == 0 && !*out);
  assert(mulib_sysfs_write(&sys, "a", "Z", 1) == 0);
  assert(mulib_sysfs_read(&sys, "a", out, sizeof(out), &n) == 0 && !strcmp(out, "Zbc"));
  assert(mulib_sysfs_getstat(&sys, "a/no", &info) == MULIB_VFS_ENOTDIR && info.size == 3);
  assert(snprintf(path, sizeof(path), "%s/link", root) > 0);
  assert(symlink("a", path) == 0);
  assert(mulib_sysfs_getstat(&sys, "link", &info) == 0 && info.kind == MULIB_VFS_FILE);
  assert(mulib_sysfs_read(&sys, "link", out, sizeof(out), &n) == 0 && !strcmp(out, "Zbc"));
  assert(unlink(path) == 0);
  assert(snprintf(path, sizeof(path), "%s/dangling", root) > 0);
  assert(symlink("missing", path) == 0);
  n = 0;
  assert(mulib_sysfs_list(&sys, NULL, count, &n) == 0 && n == 1);
  n = 0;
  assert(mulib_sysfs_list(&sys, NULL, stop, &n) == MULIB_VFS_ECANCELED && n == 1);
  assert(unlink(path) == 0);
  assert(snprintf(path, sizeof(path), "%s/pipe", root) > 0);
  assert(mkfifo(path, 0600) == 0);
  assert(mulib_sysfs_read(&sys, "pipe", out, sizeof(out), &n) == MULIB_VFS_ENOTSUP);
  assert(mulib_sysfs_getstat(&sys, "pipe", &info) == MULIB_VFS_ENOTSUP);
  assert(mulib_sysfs_list(&sys, NULL, count, &n) == MULIB_VFS_ENOTSUP);
  assert(unlink(path) == 0);
  assert(snprintf(path, sizeof(path), "%s/a", root) > 0);
  assert(unlink(path) == 0);
  assert(mulib_sysfs_read(&sys, "a", out, sizeof(out), &n) == MULIB_VFS_ENOENT);
  assert(rmdir(root) == 0);
}
#endif
int main(void)
{
  vfs_test();
#if defined(__linux__)
  native_test();
#endif
  return 0;
}
