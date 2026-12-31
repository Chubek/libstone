/** @file mulib-contentstore.h
 * @brief Persistent SHA-256 blob store, bounded reads, immutable atomic publication.
 * Define MULIB_IMPL_CONTENTSTORE in exactly one C translation unit.
 * See manual/remotecc-kernels.md for contracts and composition.
 */
#ifndef MULIB_CONTENTSTORE_H
#define MULIB_CONTENTSTORE_H
#include <stddef.h>
#include <stdint.h>
#include "mulib-sha.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_contentstore { int dirfd; size_t max_blob; } mulib_contentstore;
#define MULIB_CONTENTSTORE_INIT {-1,0}
int mulib_contentstore_open(mulib_contentstore *,const char *directory,size_t max_blob);
void mulib_contentstore_close(mulib_contentstore *);
int mulib_contentstore_put(const mulib_contentstore *,const void *,size_t,unsigned char digest[32]);
int mulib_contentstore_get(const mulib_contentstore *,const unsigned char digest[32],void **bytes,size_t *length);
int mulib_contentstore_has(const mulib_contentstore *,const unsigned char digest[32]);
/* Blob removal is explicit; callers coordinate GC with live builds. */
int mulib_contentstore_remove(const mulib_contentstore *,const unsigned char digest[32]);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_CONTENTSTORE) && !defined(MULIB_CONTENTSTORE_IMPLEMENTED)
#define MULIB_CONTENTSTORE_IMPLEMENTED
#include <errno.h>
#include <string.h>
#include "detail/mulib-remote-core.h"
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>
static int mulib_contentstore_read_(int dir,const char *name,size_t max,void **out,size_t *len){
    int fd=openat(dir,name,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);if(fd<0)return -errno;
    struct stat s;
    if(fstat(fd,&s)){int rc=-errno;close(fd);return rc;}
    if(!S_ISREG(s.st_mode)||s.st_size<0||(uintmax_t)s.st_size>max){close(fd);return -EFBIG;}
    size_t n=(size_t)s.st_size;unsigned char *p=malloc(n?n:1);if(!p){close(fd);return -ENOMEM;}
    size_t i=0;int rc=0;
    while(i<n){size_t want=n-i;if(want>65536)want=65536;ssize_t k=read(fd,p+i,want);
        if(k<0&&errno==EINTR)continue;
        if(k<=0){rc=k<0?-errno:-EBADMSG;break;}i+=(size_t)k;}
    if(!rc){unsigned char extra;ssize_t k;do{k=read(fd,&extra,1);}while(k<0&&errno==EINTR);if(k!=0)rc=k<0?-errno:-EBADMSG;}
    if(close(fd)&&!rc)rc=-errno;
    if(rc){free(p);return rc;}*out=p;*len=n;return 0;
}
/* Publish immutable named bytes; return EEXIST if already published. A unique
 * temporary file is generated with openat(O_EXCL); never follows symlinks. */
static int mulib_contentstore_publish_(int dir,const char *name,const void *data,size_t n){
    char tmp[80];int fd=-1;unsigned serial=0;
    for(;serial<1024;++serial){int k=snprintf(tmp,sizeof tmp,".tmp-%ld-%u",(long)getpid(),serial);
        if(k<0||(size_t)k>=sizeof tmp)return -EOVERFLOW;
        fd=openat(dir,tmp,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
        if(fd>=0)break;
        if(errno!=EEXIST)return -errno;
    }
    if(fd<0)return -EBUSY;
    int rc=0;size_t i=0;const unsigned char *p=data;
    while(i<n){size_t want=n-i;if(want>65536)want=65536;ssize_t k=write(fd,p+i,want);
        if(k<0&&errno==EINTR)continue;
        if(k<=0){rc=k<0?-errno:-EIO;break;}i+=(size_t)k;}
    if(!rc&&fsync(fd))rc=-errno;
    if(close(fd)&&!rc)rc=-errno;
    if(!rc&&linkat(dir,tmp,dir,name,0))rc=-errno;
    if(unlinkat(dir,tmp,0)&&!rc)rc=-errno;
    if(!rc&&fsync(dir))rc=-errno;
    return rc;
}
int mulib_contentstore_open(mulib_contentstore *s,const char *path,size_t max){
    if(!s||s->dirfd!=-1||!path||!*path||!max||max>PTRDIFF_MAX)return -EINVAL;
    if(mkdir(path,0700)&&errno!=EEXIST)return -errno;
    int fd=open(path,O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);if(fd<0)return -errno;
    struct stat st;if(fstat(fd,&st)){int rc=-errno;close(fd);return rc;}
    if(st.st_uid!=geteuid()||(st.st_mode&0022)){close(fd);return -EACCES;}
    s->dirfd=fd;s->max_blob=max;return 0;
}
void mulib_contentstore_close(mulib_contentstore *s){if(s&&s->dirfd>=0){close(s->dirfd);s->dirfd=-1;s->max_blob=0;}}
int mulib_contentstore_get(const mulib_contentstore *s,const unsigned char digest[32],void **out,size_t *n){
    if(!s||s->dirfd<0||!digest||!out||!n)return -EINVAL;
    char name[65];mulib_rc_hex_(digest,name);void *p=NULL;size_t k=0;
    int rc=mulib_contentstore_read_(s->dirfd,name,s->max_blob,&p,&k);if(rc)return rc;
    unsigned char hash[32];if(!mulib_sha256(p,k,hash)||memcmp(hash,digest,32)){free(p);return -EBADMSG;}
    *out=p;*n=k;return 0;
}
int mulib_contentstore_put(const mulib_contentstore *s,const void *p,size_t n,unsigned char out[32]){
    if(!s||s->dirfd<0||(!p&&n)||!out||n>s->max_blob)return -EINVAL;
    unsigned char digest[32];if(!mulib_sha256(p,n,digest))return -EIO;
    char name[65];mulib_rc_hex_(digest,name);int rc=mulib_contentstore_publish_(s->dirfd,name,p,n);
    if(rc==-EEXIST){void *old=NULL;size_t k=0;rc=mulib_contentstore_get(s,digest,&old,&k);free(old);if(!rc&&k!=n)rc=-EBADMSG;}
    if(!rc)memcpy(out,digest,32);
    return rc;
}
int mulib_contentstore_has(const mulib_contentstore *s,const unsigned char digest[32]){
    void *p=NULL;size_t n=0;int rc=mulib_contentstore_get(s,digest,&p,&n);free(p);return rc==0?1:rc==-ENOENT?0:rc;
}
int mulib_contentstore_remove(const mulib_contentstore *s,const unsigned char digest[32]){
    if(!s||s->dirfd<0||!digest)return -EINVAL;
    char name[65];mulib_rc_hex_(digest,name);if(unlinkat(s->dirfd,name,0))return -errno;
    return fsync(s->dirfd)?-errno:0;
}
#endif

/* Additive distribution SDK extensions. */
#ifndef MULIB_CONTENTSTORE_DISTRO_EXT
#define MULIB_CONTENTSTORE_DISTRO_EXT
#ifdef __cplusplus
extern "C" {
#endif
#include <stdlib.h>
#include <errno.h>
/* Verify a stored object and its declared length without transferring ownership. */
static inline int mulib_contentstore_verify(const mulib_contentstore *s,const unsigned char digest[32],size_t expected){
 void *p=NULL;size_t n=0;int rc=mulib_contentstore_get(s,digest,&p,&n);free(p);
 return rc?rc:n==expected?0:-EBADMSG;
}
#ifdef __cplusplus
}
#endif
#endif
