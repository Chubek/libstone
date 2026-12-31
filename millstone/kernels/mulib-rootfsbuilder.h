/** @file mulib-rootfsbuilder.h
 * @brief Deterministic USTAR export from the bounded memory root filesystem.
 * Define MULIB_IMPL_ROOTFSBUILDER plus ROOTFS, VFS, ARCHIVE and BUFFER. */
#ifndef MULIB_ROOTFSBUILDER_H
#define MULIB_ROOTFSBUILDER_H
#include "mulib-buffer.h"
#include "mulib-rootfs.h"
#ifdef __cplusplus
extern "C"
{
#endif
  /** @brief Append complete archive atomically, insertion-order entries,
   * uid/gid/mtime=0, modes 0755 directories/0644 files. Returns 0 success,
   * negative error. Long paths outside USTAR writer profile are rejected. Does
   * not consume root. */
  int mulib_rootfsbuilder_export (const mulib_rootfs_t *root,
                                  mulib_buffer_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_ROOTFSBUILDER)                                         \
    && !defined(MULIB_ROOTFSBUILDER_IMPLEMENTED)
#define MULIB_ROOTFSBUILDER_IMPLEMENTED
#include "mulib-archive.h"
int
mulib_rootfsbuilder_export (const mulib_rootfs_t *r, mulib_buffer_t *out)
{
  mulib_archive_writer_t w;
  size_t i;
  int rc = 0;
  if (!r || !out || !r->storage.max_nodes)
    return -1;
  mulib_archive_writer_init (&w);
  for (i = 0; i < r->storage.count && !rc; ++i)
    {
      const mulib_vfs_mem_node *n = r->storage.nodes + i;
      rc = n->kind == MULIB_VFS_DIRECTORY
               ? mulib_archive_add_directory (&w, n->path + 1, 0755, 0)
               : mulib_archive_add (&w, n->path + 1, n->data, n->length, 0644,
                                    0);
    }
  if (!rc)
    rc = mulib_archive_finish (&w);
  if (!rc && !mulib_buffer_append (out, w.bytes.data, w.bytes.length))
    rc = MULIB_ARCHIVE_ENOMEM;
  mulib_archive_writer_free (&w);
  return rc;
}
#endif

/* Additive distribution SDK extensions. */
#ifndef MULIB_ROOTFSBUILDER_DISTRO_EXT
#define MULIB_ROOTFSBUILDER_DISTRO_EXT
#ifdef __cplusplus
extern "C" {
#endif
/* An explicitly registered image backend owns format-specific policy.
 * On failure restore the caller buffer's logical length. */
typedef int (*mulib_rootfsbuilder_backend)(void *,const mulib_rootfs_t *,mulib_buffer_t *);
static inline int mulib_rootfsbuilder_export_with(const mulib_rootfs_t *root,mulib_buffer_t *out,
 mulib_rootfsbuilder_backend backend,void *ctx){
 if(!root||!out||!backend) return -1;
 size_t old=out->length;int rc=backend(ctx,root,out);if(rc) out->length=old;
 return rc;
}

#include "mulib-ext4.h"
#include "mulib-erofs.h"
#include "mulib-squashfs.h"
typedef enum {MULIB_ROOTFS_IMAGE_EXT4,MULIB_ROOTFS_IMAGE_EROFS,MULIB_ROOTFS_IMAGE_SQUASHFS} mulib_rootfs_image_format;
static inline int mulib_rootfsbuilder_native(const mulib_image_node *nodes,size_t n,
 mulib_rootfs_image_format format,const unsigned char uuid[16],mulib_buffer_t *out){
 if(!out)return -1;
 size_t z=0;int ok=0;
 switch(format){
  case MULIB_ROOTFS_IMAGE_EXT4:ok=mulib_ext4_write(nodes,n,NULL,0,&z,uuid);break;
  case MULIB_ROOTFS_IMAGE_EROFS:ok=mulib_erofs_write(nodes,n,NULL,0,&z,uuid);break;
  case MULIB_ROOTFS_IMAGE_SQUASHFS:ok=mulib_squashfs_write(nodes,n,NULL,0,&z);break;
  default:return -1;
 }
 if(!ok)return -1;
 unsigned char *p=(unsigned char *)malloc(z);if(!p)return -2;
 switch(format){
  case MULIB_ROOTFS_IMAGE_EXT4:ok=mulib_ext4_write(nodes,n,p,z,&z,uuid);break;
  case MULIB_ROOTFS_IMAGE_EROFS:ok=mulib_erofs_write(nodes,n,p,z,&z,uuid);break;
  case MULIB_ROOTFS_IMAGE_SQUASHFS:ok=mulib_squashfs_write(nodes,n,p,z,&z);break;
  default:break;
 }
 int rc=ok&&mulib_buffer_append(out,p,z)?0:-2;free(p);return rc;
}
#ifdef __cplusplus
}
#endif
#endif
