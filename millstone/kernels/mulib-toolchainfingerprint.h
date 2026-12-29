/** @file mulib-toolchainfingerprint.h
 * @brief Canonical toolchain manifest fingerprints with streaming SHA-256 file hashing.
 * Define MULIB_IMPL_TOOLCHAINFINGERPRINT in exactly one C translation unit.
 * See manual/remotecc-kernels.md for contracts and composition.
 */
#ifndef MULIB_TOOLCHAINFINGERPRINT_H
#define MULIB_TOOLCHAINFINGERPRINT_H
#include <stddef.h>
#include <stdint.h>
#include "mulib-sha.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_toolchain_file { const char *path; unsigned char digest[32]; } mulib_toolchain_file;
int mulib_toolchain_hash_file(const char *path,uint64_t max_bytes,unsigned char digest[32]);
int mulib_toolchain_fingerprint(const char *target,const char *version,const mulib_toolchain_file *files,size_t count,unsigned char digest[32]);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_TOOLCHAINFINGERPRINT) && !defined(MULIB_TOOLCHAINFINGERPRINT_IMPLEMENTED)
#define MULIB_TOOLCHAINFINGERPRINT_IMPLEMENTED
#include <errno.h>
#include <string.h>
#include "detail/mulib-remote-core.h"
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <stdlib.h>
int mulib_toolchain_hash_file(const char *path,uint64_t max,unsigned char out[32]){
    if(!path||!out||!max)return -EINVAL;
    int fd=open(path,O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK);if(fd<0)return -errno;
    struct stat a,b;if(fstat(fd,&a)){int e=-errno;close(fd);return e;}
    if(!S_ISREG(a.st_mode)||a.st_size<0||(uint64_t)a.st_size>max){close(fd);return -EFBIG;}
    mulib_sha_ctx ctx;mulib_sha_init(&ctx,MULIB_SHA256);uint64_t total=0;unsigned char buf[16384],digest[32];int rc=0;
    for(;;){ssize_t n=read(fd,buf,sizeof buf);if(n<0&&errno==EINTR)continue;if(n<0){rc=-errno;break;}if(!n)break;
        if((uint64_t)n>max-total){rc=-EFBIG;break;}total+=(uint64_t)n;if(!mulib_sha_update(&ctx,buf,(size_t)n)){rc=-EOVERFLOW;break;}}
    if(!rc&&(fstat(fd,&b)||a.st_size!=b.st_size||a.st_mtim.tv_sec!=b.st_mtim.tv_sec||a.st_mtim.tv_nsec!=b.st_mtim.tv_nsec||
        a.st_ctim.tv_sec!=b.st_ctim.tv_sec||a.st_ctim.tv_nsec!=b.st_ctim.tv_nsec||total!=(uint64_t)a.st_size))rc=-ESTALE;
    if(close(fd)&&!rc)rc=-errno;
    if(!rc&&!mulib_sha_final(&ctx,digest,32))rc=-EIO;
    if(!rc)memcpy(out,digest,32);
    return rc;
}
static int mulib_toolchain_compare_(const void *a,const void *b){
    const mulib_toolchain_file *x=*(const mulib_toolchain_file *const *)a,*y=*(const mulib_toolchain_file *const *)b;return strcmp(x->path,y->path);
}
int mulib_toolchain_fingerprint(const char *target,const char *version,const mulib_toolchain_file *f,size_t n,unsigned char out[32]){
    if(!target||!*target||!version||!*version||!out||!f||!n||n>65536)return -EINVAL;
    const mulib_toolchain_file **sorted=malloc(n*sizeof *sorted);if(!sorted)return -ENOMEM;
    for(size_t i=0;i<n;++i){if(!mulib_rc_path_(f[i].path)){free(sorted);return -EINVAL;}sorted[i]=f+i;}
    qsort(sorted,n,sizeof *sorted,mulib_toolchain_compare_);mulib_sha_ctx ctx;mulib_sha_init(&ctx,MULIB_SHA256);
    int ok=mulib_rc_hash_field_(&ctx,"mulib-toolchain-v1",18)&&mulib_rc_hash_field_(&ctx,target,strlen(target))&&mulib_rc_hash_field_(&ctx,version,strlen(version));
    for(size_t i=0;i<n&&ok;++i){if(i&&!strcmp(sorted[i-1]->path,sorted[i]->path)){free(sorted);return -EEXIST;}
        ok=mulib_rc_hash_field_(&ctx,sorted[i]->path,strlen(sorted[i]->path))&&mulib_rc_hash_field_(&ctx,sorted[i]->digest,32);}
    free(sorted);return ok&&mulib_sha_final(&ctx,out,32)?0:-EIO;
}
#endif
