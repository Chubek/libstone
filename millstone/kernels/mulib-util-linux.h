/** @file mulib-util-linux.h
 * @brief Read mount tables and probe filesystem images via runtime libmount and
 * libblkid. See manual/boot-tools.md for linkage and ownership.
 */
#ifndef MULIB_UTIL_LINUX_H
#define MULIB_UTIL_LINUX_H
#include <dlfcn.h>
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif

struct libmnt_table;
struct libmnt_fs;
struct libmnt_iter;
struct blkid_struct_probe;
/* Strings are borrowed for one callback. A nonzero callback stops iteration
 * and is returned unchanged. -1 invalid/backend failure, -2 missing ABI. */
typedef int (*mulib_mount_visit_t)(void *, const char *, const char *,
                                   const char *, const char *);
typedef int (*mulib_blkid_visit_t)(void *, const char *, const char *, size_t);
#define MULIB_UTIL_BIND(symbol)                                                \
  do {                                                                         \
    void *address = dlsym(lib, #symbol);                                       \
    if (!address || sizeof(address) != sizeof(symbol)) {                       \
      dlclose(lib);                                                            \
      return -2;                                                               \
    }                                                                          \
    memcpy(&symbol, &address, sizeof(address));                                \
  } while (0)
static inline int mulib_mount_walk(const char *file, mulib_mount_visit_t visit,
                                   void *ctx) {
  if (!file || !visit)
    return -1;
  void *lib = dlopen("libmount.so.1", RTLD_NOW | RTLD_LOCAL);
  if (!lib)
    return -2;
  struct libmnt_table *(*mnt_new_table_from_file)(const char *);
  void (*mnt_unref_table)(struct libmnt_table *);
  struct libmnt_iter *(*mnt_new_iter)(int);
  void (*mnt_free_iter)(struct libmnt_iter *);
  int (*mnt_table_next_fs)(struct libmnt_table *, struct libmnt_iter *,
                           struct libmnt_fs **);
  const char *(*mnt_fs_get_source)(struct libmnt_fs *),
      *(*mnt_fs_get_target)(struct libmnt_fs *),
      *(*mnt_fs_get_fstype)(struct libmnt_fs *),
      *(*mnt_fs_get_options)(struct libmnt_fs *);
  MULIB_UTIL_BIND(mnt_new_table_from_file);
  MULIB_UTIL_BIND(mnt_unref_table);
  MULIB_UTIL_BIND(mnt_new_iter);
  MULIB_UTIL_BIND(mnt_free_iter);
  MULIB_UTIL_BIND(mnt_table_next_fs);
  MULIB_UTIL_BIND(mnt_fs_get_source);
  MULIB_UTIL_BIND(mnt_fs_get_target);
  MULIB_UTIL_BIND(mnt_fs_get_fstype);
  MULIB_UTIL_BIND(mnt_fs_get_options);
  struct libmnt_table *table = mnt_new_table_from_file(file);
  struct libmnt_iter *it = mnt_new_iter(0);
  int rc = -1;
  if (table && it) {
    struct libmnt_fs *fs;
    for (;;) {
      rc = mnt_table_next_fs(table, it, &fs);
      if (rc) {
        if (rc == 1)
          rc = 0;
        break;
      }
      int stop = visit(ctx, mnt_fs_get_source(fs), mnt_fs_get_target(fs),
                       mnt_fs_get_fstype(fs), mnt_fs_get_options(fs));
      if (stop) {
        rc = stop;
        break;
      }
    }
  }
  if (it)
    mnt_free_iter(it);
  if (table)
    mnt_unref_table(table);
  dlclose(lib);
  return rc;
}
/* Read-only safe probe. 1 unrecognized, -3 ambiguous signatures. */
static inline int mulib_blkid_probe(const char *file, mulib_blkid_visit_t visit,
                                    void *ctx) {
  if (!file || !visit)
    return -1;
  void *lib = dlopen("libblkid.so.1", RTLD_NOW | RTLD_LOCAL);
  if (!lib)
    return -2;
  typedef struct blkid_struct_probe *probe_t;
  probe_t (*blkid_new_probe_from_filename)(const char *);
  void (*blkid_free_probe)(probe_t);
  int (*blkid_do_safeprobe)(probe_t), (*blkid_probe_numof_values)(probe_t);
  int (*blkid_probe_get_value)(probe_t, int, const char **, const char **,
                               size_t *);
  MULIB_UTIL_BIND(blkid_new_probe_from_filename);
  MULIB_UTIL_BIND(blkid_free_probe);
  MULIB_UTIL_BIND(blkid_do_safeprobe);
  MULIB_UTIL_BIND(blkid_probe_numof_values);
  MULIB_UTIL_BIND(blkid_probe_get_value);
  probe_t p = blkid_new_probe_from_filename(file);
  int rc = -1;
  if (p) {
    rc = blkid_do_safeprobe(p);
    if (rc == -2)
      rc = -3;
    if (!rc) {
      int n = blkid_probe_numof_values(p);
      if (n < 0)
        rc = -1;
      for (int i = 0; i < n && !rc; i++) {
        const char *name, *data;
        size_t len;
        rc = blkid_probe_get_value(p, i, &name, &data, &len);
        if (!rc)
          rc = visit(ctx, name, data, len);
      }
    }
    blkid_free_probe(p);
  }
  dlclose(lib);
  return rc;
}
#undef MULIB_UTIL_BIND
#ifdef __cplusplus
}
#endif
#endif
