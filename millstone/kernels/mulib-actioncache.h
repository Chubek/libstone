/** @file mulib-actioncache.h
 * @brief Canonical build action keys and persistent success-only result mapping.
 * Define MULIB_IMPL_ACTIONCACHE in exactly one C translation unit.
 * See manual/remotecc-kernels.md for contracts and composition.
 */
#ifndef MULIB_ACTIONCACHE_H
#define MULIB_ACTIONCACHE_H
#include <stddef.h>
#include <stdint.h>
#include "mulib-contentstore.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_action_spec {
    unsigned char toolchain[32],inputs[32];
    const char *cwd;
    const char *const *argv,*const *env,*const *outputs;
    size_t argc,envc,outputc;
} mulib_action_spec;
typedef struct mulib_actioncache { int dirfd; const mulib_contentstore *blobs; } mulib_actioncache;
#define MULIB_ACTIONCACHE_INIT {-1,NULL}
int mulib_action_key(const mulib_action_spec *,unsigned char key[32]);
int mulib_actioncache_open(mulib_actioncache *,const char *directory,const mulib_contentstore *);
void mulib_actioncache_close(mulib_actioncache *);
int mulib_actioncache_put(const mulib_actioncache *,const unsigned char key[32],const unsigned char result[32]);
int mulib_actioncache_get(const mulib_actioncache *,const unsigned char key[32],unsigned char result[32]);
int mulib_actioncache_remove(const mulib_actioncache *,const unsigned char key[32]);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_ACTIONCACHE) && !defined(MULIB_ACTIONCACHE_IMPLEMENTED)
#define MULIB_ACTIONCACHE_IMPLEMENTED
#include <errno.h>
#include <string.h>
#include "detail/mulib-remote-core.h"
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>
/* Map records are exactly 32 bytes. Separate helper avoids dependency on the
 * contentstore implementation TU and keeps map publication atomic. */
static int mulib_actioncache_read_(int dir,const char *name,void **out,size_t *n){
    int fd=openat(dir,name,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);if(fd<0)return -errno;
    struct stat s;if(fstat(fd,&s)){int rc=-errno;close(fd);return rc;}
    if(!S_ISREG(s.st_mode)||s.st_size!=32){close(fd);return -EBADMSG;}
    unsigned char *p=malloc(33);if(!p){close(fd);return -ENOMEM;}
    size_t k=0;while(k<33){ssize_t r=read(fd,p+k,33-k);if(r<0&&errno==EINTR)continue;if(r<0){int rc=-errno;close(fd);free(p);return rc;}if(!r)break;k+=(size_t)r;}
    close(fd);if(k!=32){free(p);return -EBADMSG;}*out=p;*n=k;return 0;
}
static int mulib_actioncache_publish_(int dir,const char *name,const unsigned char result[32]){
    char tmp[80];int fd=-1;
    for(unsigned i=0;i<1024;++i){int n=snprintf(tmp,sizeof tmp,".map-%ld-%u",(long)getpid(),i);if(n<0||(size_t)n>=sizeof tmp)return -EOVERFLOW;
        fd=openat(dir,tmp,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);if(fd>=0)break;if(errno!=EEXIST)return -errno;}
    if(fd<0)return -EBUSY;
    size_t i=0;int rc=0;while(i<32){ssize_t n=write(fd,result+i,32-i);if(n<0&&errno==EINTR)continue;if(n<=0){rc=n<0?-errno:-EIO;break;}i+=(size_t)n;}
    if(!rc&&fsync(fd))rc=-errno;
    if(close(fd)&&!rc)rc=-errno;
    if(!rc&&linkat(dir,tmp,dir,name,0))rc=-errno;
    if(unlinkat(dir,tmp,0)&&!rc)rc=-errno;
    if(!rc&&fsync(dir))rc=-errno;
    return rc;
}
static int mulib_action_list_(mulib_sha_ctx *c,const char *const *s,size_t n,int paths,int env){
    if(n>4096||(!s&&n))return 0;
    unsigned char b[8];mulib_rc_u64_(b,n);if(!mulib_sha_update(c,b,8))return 0;
    for(size_t i=0;i<n;++i){
        if(!s[i]||strlen(s[i])>65536||(paths&&!mulib_rc_path_(s[i])))return 0;
        if(paths)for(size_t j=0;j<i;++j)if(!strcmp(s[i],s[j]))return 0;
        if(env){const char *eq=strchr(s[i],'=');if(!eq||eq==s[i])return 0;
            for(size_t j=0;j<i;++j){const char *other=strchr(s[j],'=');if(eq-s[i]==other-s[j]&&!memcmp(s[i],s[j],(size_t)(eq-s[i])))return 0;}}
        if(!mulib_rc_hash_field_(c,s[i],strlen(s[i])))return 0;
    }return 1;
}
int mulib_action_key(const mulib_action_spec *s,unsigned char out[32]){
    if(!s||!out||!s->cwd||(strcmp(s->cwd,".")&&!mulib_rc_path_(s->cwd))||!s->argc||!s->outputc)return -EINVAL;
    mulib_sha_ctx c;mulib_sha_init(&c,MULIB_SHA256);
    if(!mulib_rc_hash_field_(&c,"mulib-action-v1",15)||!mulib_rc_hash_field_(&c,s->toolchain,32)||!mulib_rc_hash_field_(&c,s->inputs,32)||
       !mulib_rc_hash_field_(&c,s->cwd,strlen(s->cwd))||!mulib_action_list_(&c,s->argv,s->argc,0,0)||!s->argv[0][0]||
       !mulib_action_list_(&c,s->env,s->envc,0,1)||!mulib_action_list_(&c,s->outputs,s->outputc,1,0))return -EINVAL;
    return mulib_sha_final(&c,out,32)?0:-EIO;
}
int mulib_actioncache_open(mulib_actioncache *c,const char *path,const mulib_contentstore *store){
    if(!c||c->dirfd!=-1||!store||store->dirfd<0)return -EINVAL;
    mulib_contentstore temp=MULIB_CONTENTSTORE_INIT;int rc=mulib_contentstore_open(&temp,path,32);if(rc)return rc;
    struct stat a,b;if(fstat(temp.dirfd,&a)||fstat(store->dirfd,&b)){rc=-errno;mulib_contentstore_close(&temp);return rc;}
    if(a.st_dev==b.st_dev&&a.st_ino==b.st_ino){mulib_contentstore_close(&temp);return -EINVAL;}
    c->dirfd=temp.dirfd;c->blobs=store;return 0;
}
void mulib_actioncache_close(mulib_actioncache *c){if(c&&c->dirfd>=0){close(c->dirfd);c->dirfd=-1;c->blobs=NULL;}}
int mulib_actioncache_get(const mulib_actioncache *c,const unsigned char key[32],unsigned char out[32]){
    if(!c||c->dirfd<0||!key||!out)return -EINVAL;
    char name[65];mulib_rc_hex_(key,name);void *p=NULL;size_t n=0;
    int rc=mulib_actioncache_read_(c->dirfd,name,&p,&n);if(rc)return rc;
    if(n!=32)rc=-EBADMSG;else {int exists=mulib_contentstore_has(c->blobs,p);rc=exists==1?0:exists==0?-ENOENT:exists;}
    if(!rc)memcpy(out,p,32);
    free(p);return rc;
}
int mulib_actioncache_put(const mulib_actioncache *c,const unsigned char key[32],const unsigned char result[32]){
    if(!c||c->dirfd<0||!key||!result)return -EINVAL;
    int exists=mulib_contentstore_has(c->blobs,result);if(exists!=1)return exists==0?-ENOENT:exists;
    char name[65];mulib_rc_hex_(key,name);int rc=mulib_actioncache_publish_(c->dirfd,name,result);
    if(rc==-EEXIST){unsigned char prev[32];rc=mulib_actioncache_get(c,key,prev);if(!rc&&memcmp(prev,result,32))rc=-EEXIST;}
    return rc;
}
int mulib_actioncache_remove(const mulib_actioncache *c,const unsigned char key[32]){
    if(!c||c->dirfd<0||!key)return -EINVAL;
    char name[65];mulib_rc_hex_(key,name);if(unlinkat(c->dirfd,name,0))return -errno;return fsync(c->dirfd)?-errno:0;
}
#endif
