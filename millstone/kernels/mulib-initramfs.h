/** @file mulib-initramfs.h
 * @brief Preflight and build deterministic Linux newc images with executable
 * init. See manual/boot-tools.md for linkage and ownership.
 */
#ifndef MULIB_INITRAMFS_H
#define MULIB_INITRAMFS_H
#include "mulib-cpio.h"
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Ordered, unique paths, parents before children. No implicit directories or
 * hard links. Input entries are borrowed. Inodes, link counts and timestamps
 * are assigned here. NULL output measures without emitting. */
static inline int mulib_initramfs_build(const mulib_cpio_entry_t *files,
                                        size_t count, uint32_t epoch, void *out,
                                        size_t cap, size_t *needed) {
  size_t total = 124; /* padded TRAILER!!! */
  int init = 0;
  if (!files || !needed || count >= UINT32_MAX)
    return -1;
  for (size_t i = 0; i < count; i++) {
    const mulib_cpio_entry_t *f = files + i;
    const char *name = f->name;
    unsigned type = f->mode & MULIB_CPIO_TYPE_MASK;
    size_t bytes;
    if (!name || !strcmp(name, "TRAILER!!!") || (f->size && !f->data) ||
        mulib_cpio_record_size(strlen(name), f->size, &bytes) ||
        bytes > SIZE_MAX - total)
      return -1;
    total += bytes;
    if (type == MULIB_CPIO_SYMLINK) {
      if (!f->size || memchr(f->data, 0, f->size))
        return -1;
    } else if (type != MULIB_CPIO_REGULAR &&
               (f->size ||
                (type != MULIB_CPIO_DIRECTORY && type != MULIB_CPIO_CHAR &&
                 type != MULIB_CPIO_BLOCK && type != MULIB_CPIO_FIFO)))
      return -1;
    if (!strcmp(name, "init"))
      init = type == MULIB_CPIO_REGULAR && (f->mode & 0111) && f->size;
    const char *part = name;
    for (;;) {
      size_t n = strcspn(part, "/");
      if (!n || (n == 1 && *part == '.') || (n == 2 && !memcmp(part, "..", 2)))
        return -1;
      if (!part[n])
        break;
      part += n + 1;
    }
    size_t parent = (size_t)(part - name);
    int found = !parent;
    for (size_t j = 0; j < i; j++) {
      if (!strcmp(files[j].name, name))
        return -1;
      if (parent && strlen(files[j].name) == parent - 1 &&
          !memcmp(files[j].name, name, parent - 1))
        found = (files[j].mode & MULIB_CPIO_TYPE_MASK) == MULIB_CPIO_DIRECTORY;
    }
    if (!found)
      return -1;
  }
  if (!init)
    return -1;
  *needed = total;
  if (!out)
    return 0;
  if (cap < total)
    return MULIB_CPIO_BOUNDS;
  mulib_cpio_writer_t w;
  if (mulib_cpio_writer_init(&w, out, cap, MULIB_CPIO_NEWC))
    return -1;
  for (size_t i = 0; i < count; i++) {
    mulib_cpio_entry_t e = files[i];
    e.name_bytes = strlen(e.name);
    e.ino = (uint32_t)i + 1;
    e.mtime = epoch;
    e.nlink = 1;
    int rc = mulib_cpio_add(&w, &e);
    if (rc)
      return rc;
  }
  return mulib_cpio_finish(&w, 4);
}
#ifdef __cplusplus
}
#endif
#endif

/* Additive distribution SDK extensions. */
#ifndef MULIB_INITRAMFS_DISTRO_EXT
#define MULIB_INITRAMFS_DISTRO_EXT
#ifdef __cplusplus
extern "C" {
#endif
/* Emit a complete member preserving supplied inode and device identities.
 * Caller supplies already validated relative paths and link groups.
 * Zero padding aligns the next member. No host filesystem access. */
static inline int mulib_initramfs_member(const mulib_cpio_entry_t *a,size_t n,
 void *out,size_t cap,size_t *written){
 size_t bad; if(!written||!out||mulib_cpio_validate_links(a,n,&bad)) return -1;
 size_t need=124;
 for(size_t i=0;i<n;i++){size_t z;
  if(!a[i].name||mulib_cpio_record_size(a[i].name_bytes,a[i].size,&z)||z>SIZE_MAX-need) return -1;
  need+=z;
 }
 if(need>cap) return MULIB_CPIO_BOUNDS;
 mulib_cpio_writer_t w; int rc=mulib_cpio_writer_init(&w,out,cap,MULIB_CPIO_NEWC);
 for(size_t i=0;!rc&&i<n;i++) rc=mulib_cpio_add(&w,a+i);
 if(!rc) rc=mulib_cpio_finish(&w,4);
 if(!rc) *written=w.size;
 return rc;
}
/* Compression is explicitly injected; callback writes a complete frame. */
typedef int (*mulib_initramfs_compressor)(void *,const void *,size_t);
static inline int mulib_initramfs_emit_member(const void *p,size_t n,
 mulib_initramfs_compressor emit,void *ctx){
 if(!emit||(!p&&n)||n%4) return -1;
 return emit(ctx,p,n);
}
#ifdef __cplusplus
}
#endif
#endif
