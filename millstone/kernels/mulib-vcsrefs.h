/** @file mulib-vcsrefs.h
 * @brief File-backed direct and symbolic refs, packed fallback, bounded resolution and locked CAS. Trusted git directory.
 * Define MULIB_IMPL_VCSREFS and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSREFS_H
#define MULIB_VCSREFS_H
#include "mulib-vcspackedrefs.h"
#include "mulib-atomicfile.h"
#include "mulib-fs.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
int mulib_vcsrefs_valid(const char *);
int mulib_vcsrefs_resolve(const char *gitdir,const char *name,mulib_vcsoid_t *);
int mulib_vcsrefs_symbolic(const char *gitdir,const char *name,const char *dest);
/* expected NULL requires absence. Existing parent directories required. */
int mulib_vcsrefs_update(const char *,const char *,const mulib_vcsoid_t *expected,const mulib_vcsoid_t *next);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSREFS) && !defined(MULIB_VCSREFS_IMPLEMENTED)
#define MULIB_VCSREFS_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-common.h"
int mulib_vcsrefs_valid(const char *s){
    if(!s)return 0;
    if(!strcmp(s,"HEAD"))return 1;
    if(strncmp(s,"refs/",5)||!mv_relpath(s)||strstr(s,"..")||strstr(s,"@{"))return 0;
    for(const char *p=s;*p;){const char *q=strchr(p,'/');size_t n=q?(size_t)(q-p):strlen(p);
        if(p[0]=='.'||p[n-1]=='.'||(n>=5&&!memcmp(p+n-5,".lock",5)))return 0;
        for(size_t i=0;i<n;i++)if((unsigned char)p[i]<=32||(unsigned char)p[i]==127||strchr("~^:?*[",p[i]))return 0;
        if(!q)break;
        p=q+1;
    }return 1;
}
int mulib_vcsrefs_resolve(const char *dir,const char *name,mulib_vcsoid_t *out){
    char ref[1024];if(!dir||!out||!mulib_vcsrefs_valid(name)||strlen(name)>=sizeof ref)return 0;
    strcpy(ref,name);for(unsigned depth=0;depth<16;depth++){
        char *path=mv_join(dir,ref);if(!path)return 0;size_t n;unsigned char *p=mulib_fs_read_bounded(path,4096,&n);free(path);
        if(!p){path=mv_join(dir,"packed-refs");if(!path)return 0;p=mulib_fs_read_bounded(path,64u*1024u*1024u,&n);free(path);if(!p)return 0;
            int ok=mulib_vcspackedrefs_find(p,n,ref,out);free(p);return ok;}
        while(n&&(p[n-1]=='\n'||p[n-1]=='\r'))n--;
        if(n>5&&!memcmp(p,"ref: ",5)&&n-5<sizeof ref&&!memchr(p+5,0,n-5)){memcpy(ref,p+5,n-5);ref[n-5]=0;free(p);if(!mulib_vcsrefs_valid(ref))return 0;continue;}
        int ok=mulib_vcsoid_parse((const char *)p,n,out);free(p);return ok;
    }return 0;
}
int mulib_vcsrefs_symbolic(const char *dir,const char *name,const char *dest){
    if(!dir||!mulib_vcsrefs_valid(name)||!mulib_vcsrefs_valid(dest)||!strcmp(name,dest))return 0;
    char *p=mv_join(dir,name);mulib_buffer_t b={0};if(!p)return 0;
    int ok=mv_append(&b,"ref: ")&&mv_append(&b,dest)&&mv_byte(&b,'\n')&&mulib_atomicfile_write(p,b.data,b.length);free(p);mulib_buffer_free(&b);return ok;
}
int mulib_vcsrefs_update(const char *dir,const char *name,const mulib_vcsoid_t *expected,const mulib_vcsoid_t *next){
    char hex[65];mulib_lockfile_t l={-1,NULL,NULL};mulib_vcsoid_t old;int ok;
    if(!dir||!mulib_vcsrefs_valid(name)||!mulib_vcsoid_format(next,hex))return 0;
    char *path=mv_join(dir,name);if(!path)return 0;
    if(!mulib_lockfile_acquire(path,&l)){free(path);return 0;}
    /* Ref updates here are direct; refuse to overwrite symbolic/malformed refs. */
    size_t n;unsigned char *p=mulib_fs_read_bounded(path,4096,&n);free(path);
    if(p){while(n&&(p[n-1]=='\n'||p[n-1]=='\r'))n--;ok=mulib_vcsoid_parse((const char *)p,n,&old);free(p);if(!ok)goto fail;ok=1;}
    else {ok=mulib_vcsrefs_resolve(dir,name,&old);}
    if(expected?(!ok||!mulib_vcsoid_equal(expected,&old)):ok)goto fail;
    if(!mulib_lockfile_write(&l,hex,strlen(hex))||!mulib_lockfile_write(&l,"\n",1))goto fail;
    return mulib_lockfile_commit(&l);
fail:mulib_lockfile_rollback(&l);return 0;
}
#endif
