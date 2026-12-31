/* Bounded descriptor-based source snapshots and header/body access. */
#ifndef MULIB_SHEBANG_SOURCE_H
#define MULIB_SHEBANG_SOURCE_H
#include "mulib-shebang-header.h"
#ifdef __cplusplus
extern "C" {
#endif
static inline int mulib_shebang_body(const void *src,size_t n,const mulib_shebang_header *h,mulib_shebang_span *out){
 if(!src||!h||!out||h->body_offset>n)return MULIB_SBANG_INVALID;
 mulib_shebang_span body={(const char *)src+h->body_offset,n-h->body_offset};*out=body;return 0;
}
#if defined(MULIB_SHEBANG_SOURCE_POSIX)
#include <unistd.h>
#include <sys/stat.h>
#include <errno.h>
/* Read a regular file exactly once into caller buffer using pread. Reject
 * observed size/timestamp changes, but this is not an immutable snapshot
 * guarantee against concurrent writers. Callers must protect script identity. */
static inline int mulib_shebang_read_fd(int fd,void *buf,size_t cap,size_t *n){
 struct stat a,b;if(fd<0||!buf||!n||fstat(fd,&a)||!S_ISREG(a.st_mode)||a.st_size<0)return MULIB_SBANG_IO;
 if((uintmax_t)a.st_size>cap)return MULIB_SBANG_LIMIT;
 size_t wanted=(size_t)a.st_size,at=0;
 while(at<wanted){
  size_t z=wanted-at;if(z>65536)z=65536;
  ssize_t got=pread(fd,(unsigned char *)buf+at,z,(off_t)at);
  if(got<0&&errno==EINTR)continue;
  if(got<=0)return MULIB_SBANG_IO;
  at+=(size_t)got;
 }
 if(fstat(fd,&b)||a.st_size!=b.st_size||a.st_mtime!=b.st_mtime||a.st_ctime!=b.st_ctime||
  
#if defined(__APPLE__)
  a.st_mtimespec.tv_nsec!=b.st_mtimespec.tv_nsec||a.st_ctimespec.tv_nsec!=b.st_ctimespec.tv_nsec
#else
  a.st_mtim.tv_nsec!=b.st_mtim.tv_nsec||a.st_ctim.tv_nsec!=b.st_ctim.tv_nsec
#endif
  )return MULIB_SBANG_IO;
 *n=wanted;return 0;
}
#endif
#ifdef __cplusplus
}
#endif
#endif
