/** @file mulib-lockfile.h
 * @brief POSIX exclusive .lock creation and rename. Trusted parent directory; caller owns durability policy.
 * Define MULIB_IMPL_LOCKFILE and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_LOCKFILE_H
#define MULIB_LOCKFILE_H
#include "mulib-buffer.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { int fd; char *target,*path; } mulib_lockfile_t;
int mulib_lockfile_acquire(const char *,mulib_lockfile_t *);
int mulib_lockfile_write(mulib_lockfile_t *,const void *,size_t);
int mulib_lockfile_commit(mulib_lockfile_t *);
void mulib_lockfile_rollback(mulib_lockfile_t *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_LOCKFILE) && !defined(MULIB_LOCKFILE_IMPLEMENTED)
#define MULIB_LOCKFILE_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
void mulib_lockfile_rollback(mulib_lockfile_t *l) {
    if(!l||!l->path)return;
    if(l->fd>=0)close(l->fd);
    unlink(l->path);free(l->path);free(l->target);memset(l,0,sizeof *l);l->fd=-1;
}
int mulib_lockfile_acquire(const char *path,mulib_lockfile_t *out) {
    mulib_lockfile_t l={-1,NULL,NULL};if(!path||!*path||!out)return 0;size_t n=strlen(path);
    if(n>SIZE_MAX-6)return 0;
    l.target=malloc(n+1);l.path=malloc(n+6);
    if(!l.path||!l.target){free(l.path);free(l.target);return 0;}
    memcpy(l.target,path,n+1);memcpy(l.path,path,n);memcpy(l.path+n,".lock",6);
    l.fd=open(l.path,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0666);
    if(l.fd<0){free(l.path);free(l.target);return 0;}*out=l;return 1;
}
int mulib_lockfile_write(mulib_lockfile_t *l,const void *data,size_t n) {
    const unsigned char *p=data;if(!l||!l->path||l->fd<0||(!p&&n))return 0;
    while(n){size_t k=n>(size_t)INT_MAX?INT_MAX:n;ssize_t v=write(l->fd,p,k);if(v<0&&errno==EINTR)continue;if(v<=0)return 0;p+=v;n-=(size_t)v;}return 1;
}
int mulib_lockfile_commit(mulib_lockfile_t *l) {
    if(!l||!l->path||l->fd<0)return 0;
    int ok=fsync(l->fd)==0; if(close(l->fd))ok=0;l->fd=-1;
    if(ok)ok=rename(l->path,l->target)==0;
    if(!ok){mulib_lockfile_rollback(l);return 0;}
    free(l->path);free(l->target);memset(l,0,sizeof *l);l->fd=-1;return 1;
}
#endif
