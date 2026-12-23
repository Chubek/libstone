/** @file mulib-vcscheckout.h
 * @brief Safe regular-file checkout under a root fd, no symlink traversal or overwrite.
 * Define MULIB_IMPL_VCSCHECKOUT and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSCHECKOUT_H
#define MULIB_VCSCHECKOUT_H
#include "mulib-buffer.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Existing parent directories only; exclusive creation. Supports 100644/100755. */
int mulib_vcscheckout_file(int root_fd,const char *,unsigned mode,const void *,size_t);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSCHECKOUT) && !defined(MULIB_VCSCHECKOUT_IMPLEMENTED)
#define MULIB_VCSCHECKOUT_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-common.h"
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
int mulib_vcscheckout_file(int root,const char *path,unsigned mode,const void *data,size_t n){
    if(!mv_relpath(path)||(!data&&n)||(mode!=0100644&&mode!=0100755))return 0;
    int dir=dup(root);if(dir<0)return 0;const char *s=path,*q;
    while((q=strchr(s,'/'))){size_t k=(size_t)(q-s);char *name=malloc(k+1);if(!name){close(dir);return 0;}memcpy(name,s,k);name[k]=0;
        int next=openat(dir,name,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);free(name);close(dir);if(next<0)return 0;dir=next;s=q+1;}
    int fd=openat(dir,s,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,mode&0777);
    if(fd<0){close(dir);return 0;}
    const unsigned char *p=data;int ok=1;while(n){size_t k=n>(size_t)INT_MAX?INT_MAX:n;ssize_t z=write(fd,p,k);if(z<0&&errno==EINTR)continue;if(z<=0){ok=0;break;}p+=z;n-=(size_t)z;}
    if(close(fd))ok=0;
    if(!ok)unlinkat(dir,s,0);
    close(dir);return ok;
}
#endif
