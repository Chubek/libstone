/** @file mulib-vcsloose.h
 * @brief Read and write checksum-verified loose objects in a trusted object directory.
 * Define MULIB_IMPL_VCSLOOSE and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSLOOSE_H
#define MULIB_VCSLOOSE_H
#include "mulib-vcsobject.h"
#include "mulib-zlib.h"
#include "mulib-atomicfile.h"
#include "mulib-fs.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
int mulib_vcsloose_path(const char *,const mulib_vcsoid_t *,char **);
int mulib_vcsloose_read(const char *,const mulib_vcsoid_t *,size_t compressed_limit,size_t object_limit,unsigned *type,mulib_buffer_t *);
int mulib_vcsloose_write(const char *,unsigned width,unsigned type,const void *,size_t,mulib_vcsoid_t *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSLOOSE) && !defined(MULIB_VCSLOOSE_IMPLEMENTED)
#define MULIB_VCSLOOSE_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-common.h"
#include <sys/stat.h>
int mulib_vcsloose_path(const char *dir,const mulib_vcsoid_t *id,char **out){
    char hex[66];if(!dir||!out||!mulib_vcsoid_format(id,hex))return 0;
    memmove(hex+3,hex+2,strlen(hex+2)+1);hex[2]='/';
    char *p=mv_join(dir,hex);if(!p)return 0;*out=p;return 1;
}
int mulib_vcsloose_read(const char *dir,const mulib_vcsoid_t *id,size_t compressed_limit,size_t max,unsigned *type,mulib_buffer_t *out){
    char *path;size_t n;mulib_buffer_t b={0};mulib_vcsobject_view v;mulib_vcsoid_t actual;
    if(!type||!out||max>SIZE_MAX-64||!mulib_vcsloose_path(dir,id,&path))return 0;
    unsigned char *p=mulib_fs_read_bounded(path,compressed_limit,&n);free(path);if(!p)return 0;
    int ok=mulib_zlib_decode(p,n,max+64,&b)&&mulib_vcsobject_parse(b.data,b.length,&v)&&v.length<=max&&mulib_vcsoid_hash(id->length,b.data,b.length,&actual)&&mulib_vcsoid_equal(id,&actual)&&mulib_buffer_append(out,v.data,v.length);
    if(ok)*type=v.type;
    free(p);mulib_buffer_free(&b);return ok;
}
int mulib_vcsloose_write(const char *dir,unsigned w,unsigned type,const void *p,size_t n,mulib_vcsoid_t *out){
    mulib_buffer_t raw={0},z={0};mulib_vcsoid_t id;char *path=NULL;int ok=0;
    if(!out||!mulib_vcsobject_encode(type,p,n,&raw)||!mulib_vcsoid_hash(w,raw.data,raw.length,&id)||!mulib_vcsloose_path(dir,&id,&path))goto done;
    char *slash=strrchr(path,'/');*slash=0;
    struct stat st;if(mkdir(path,0777)&& (errno!=EEXIST||stat(path,&st)||!S_ISDIR(st.st_mode)))goto done;
    *slash='/';
    if(mulib_zlib_encode(raw.data,raw.length,&z)&&mulib_atomicfile_write(path,z.data,z.length)){*out=id;ok=1;}
done:free(path);mulib_buffer_free(&raw);mulib_buffer_free(&z);return ok;
}
#endif
