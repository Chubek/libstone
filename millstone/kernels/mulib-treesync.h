/** @file mulib-treesync.h
 * @brief Content-addressed regular-file tree snapshots, sorted diff and confined materialization.
 * Define MULIB_IMPL_TREESYNC in exactly one C translation unit.
 * See manual/remotecc-kernels.md for contracts and composition.
 */
#ifndef MULIB_TREESYNC_H
#define MULIB_TREESYNC_H
#include <stddef.h>
#include <stdint.h>
#include "mulib-contentstore.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_treesync_entry { char *path; unsigned char digest[32]; uint64_t size; uint32_t mode; } mulib_treesync_entry;
typedef struct mulib_treesync_manifest { mulib_treesync_entry *entries; size_t count,capacity; uint64_t total; } mulib_treesync_manifest;
#define MULIB_TREESYNC_INIT {NULL,0,0,0}
typedef int (*mulib_treesync_change_fn)(void *,const mulib_treesync_entry *old_entry,const mulib_treesync_entry *new_entry);
void mulib_treesync_free(mulib_treesync_manifest *);
int mulib_treesync_scan(int rootfd,const mulib_contentstore *,size_t max_files,uint64_t max_bytes,mulib_treesync_manifest *);
int mulib_treesync_digest(const mulib_treesync_manifest *,unsigned char digest[32]);
/* Canonical versioned manifest wire format; decoded entries are owned. */
int mulib_treesync_encode(const mulib_treesync_manifest *,void *,size_t,size_t *);
int mulib_treesync_decode(mulib_treesync_manifest *,const void *,size_t,size_t max_files,uint64_t max_bytes);
int mulib_treesync_apply(int rootfd,const mulib_contentstore *,const mulib_treesync_manifest *before,const mulib_treesync_manifest *after);
int mulib_treesync_diff(const mulib_treesync_manifest *before,const mulib_treesync_manifest *after,mulib_treesync_change_fn,void *);
int mulib_treesync_materialize(int rootfd,const mulib_contentstore *,const mulib_treesync_entry *);
int mulib_treesync_delete(int rootfd,const char *path);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_TREESYNC) && !defined(MULIB_TREESYNC_IMPLEMENTED)
#define MULIB_TREESYNC_IMPLEMENTED
#include <errno.h>
#include <string.h>
#include "detail/mulib-remote-core.h"
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <dirent.h>
#include <stdlib.h>
#include <stdio.h>
void mulib_treesync_free(mulib_treesync_manifest *m){
    if(m){for(size_t i=0;i<m->count;++i)free(m->entries[i].path);free(m->entries);memset(m,0,sizeof *m);}
}
static int mulib_treesync_compare_(const void *a,const void *b){
    return strcmp(((const mulib_treesync_entry *)a)->path,((const mulib_treesync_entry *)b)->path);
}
static int mulib_treesync_scan_file_(int dir,const char *name,const char *path,const mulib_contentstore *store,uint64_t max,mulib_treesync_manifest *m){
    if(m->count>=m->capacity)return -ENOSPC;
    int fd=openat(dir,name,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);if(fd<0)return -errno;
    struct stat s,t;if(fstat(fd,&s)){int rc=-errno;close(fd);return rc;}
    if(!S_ISREG(s.st_mode)||s.st_size<0||(uint64_t)s.st_size>max-m->total||(uint64_t)s.st_size>store->max_blob){close(fd);return -EFBIG;}
    size_t n=(size_t)s.st_size;unsigned char *bytes=malloc(n?n:1);if(!bytes){close(fd);return -ENOMEM;}
    size_t off=0;int rc=0;while(off<n){size_t want=n-off;if(want>65536)want=65536;ssize_t k=read(fd,bytes+off,want);
        if(k<0&&errno==EINTR)continue;
        if(k<=0){rc=k<0?-errno:-ESTALE;break;}off+=(size_t)k;}
    if(!rc&&(fstat(fd,&t)||s.st_size!=t.st_size||s.st_mtim.tv_sec!=t.st_mtim.tv_sec||s.st_mtim.tv_nsec!=t.st_mtim.tv_nsec||s.st_ctim.tv_sec!=t.st_ctim.tv_sec||s.st_ctim.tv_nsec!=t.st_ctim.tv_nsec))rc=-ESTALE;
    close(fd);mulib_treesync_entry e;memset(&e,0,sizeof e);
    if(!rc){e.path=strdup(path);if(!e.path)rc=-ENOMEM;}
    if(!rc)rc=mulib_contentstore_put(store,bytes,n,e.digest);
    free(bytes);if(rc){free(e.path);return rc;}
    e.size=n;e.mode=(uint32_t)(s.st_mode&0777);m->entries[m->count++]=e;m->total+=n;return 0;
}
static int mulib_treesync_scan_dir_(int dir,const char *prefix,unsigned depth,const mulib_contentstore *s,uint64_t max,mulib_treesync_manifest *m){
    if(depth>64)return -ELOOP;
    int fd=openat(dir,".",O_RDONLY|O_DIRECTORY|O_CLOEXEC);if(fd<0)return -errno;
    DIR *d=fdopendir(fd);if(!d){int rc=-errno;close(fd);return rc;}
    int rc=0;for(;;){errno=0;struct dirent *e=readdir(d);if(!e){if(errno)rc=-errno;break;}
        if(!strcmp(e->d_name,".")||!strcmp(e->d_name,".."))continue;
        char path[4097];int n=snprintf(path,sizeof path,"%s%s%s",prefix,*prefix?"/":"",e->d_name);
        if(n<0||(size_t)n>=sizeof path||!mulib_rc_path_(path)){rc=-EINVAL;break;}
        struct stat st;if(fstatat(dir,e->d_name,&st,AT_SYMLINK_NOFOLLOW)){rc=-errno;break;}
        if(S_ISDIR(st.st_mode)){int child=openat(dir,e->d_name,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);if(child<0){rc=-errno;break;}
            struct stat root;if(fstat(child,&root)){rc=-errno;}else if(root.st_dev==st.st_dev&&root.st_ino==st.st_ino)rc=mulib_treesync_scan_dir_(child,path,depth+1,s,max,m);else rc=-ESTALE;close(child);}
        else if(S_ISREG(st.st_mode))rc=mulib_treesync_scan_file_(dir,e->d_name,path,s,max,m);
        else rc=-ENOTSUP;
        if(rc)break;
    }closedir(d);return rc;
}
int mulib_treesync_scan(int root,const mulib_contentstore *s,size_t count,uint64_t max,mulib_treesync_manifest *out){
    if(root<0||!s||s->dirfd<0||!count||count>1000000||!max||!out||out->entries)return -EINVAL;
    mulib_treesync_manifest m=MULIB_TREESYNC_INIT;m.entries=calloc(count,sizeof *m.entries);if(!m.entries)return -ENOMEM;m.capacity=count;
    int rc=mulib_treesync_scan_dir_(root,"",0,s,max,&m);
    if(rc){mulib_treesync_free(&m);return rc;}qsort(m.entries,m.count,sizeof *m.entries,mulib_treesync_compare_);*out=m;return 0;
}
static int mulib_treesync_valid_(const mulib_treesync_manifest *m){
    if(!m||m->count>m->capacity||m->count>1000000||(!m->entries&&m->count))return 0;
    uint64_t total=0;for(size_t i=0;i<m->count;++i){const mulib_treesync_entry *e=m->entries+i;
        if(!mulib_rc_path_(e->path)||e->mode>0777||(i&&strcmp(m->entries[i-1].path,e->path)>=0)||e->size>UINT64_MAX-total)return 0;
        /* Every ancestor must be a directory, even when a lexical neighbor
         * such as "a-" sorts between "a" and "a/b". */
        for(const char *slash=strchr(e->path,'/');slash;slash=strchr(slash+1,'/')){
            size_t len=(size_t)(slash-e->path),lo=0,hi=i;
            char prefix[4097];memcpy(prefix,e->path,len);prefix[len]=0;
            while(lo<hi){size_t mid=lo+(hi-lo)/2;int c=strcmp(m->entries[mid].path,prefix);if(!c)return 0;if(c<0)lo=mid+1;else hi=mid;}
        }total+=e->size;}
    return total==m->total;
}
int mulib_treesync_digest(const mulib_treesync_manifest *m,unsigned char out[32]){
    if(!out||!mulib_treesync_valid_(m))return -EINVAL;
    mulib_sha_ctx c;mulib_sha_init(&c,MULIB_SHA256);int ok=mulib_rc_hash_field_(&c,"mulib-tree-v1",13);
    for(size_t i=0;i<m->count&&ok;++i){const mulib_treesync_entry *e=m->entries+i;unsigned char b[12];mulib_rc_u64_(b,e->size);mulib_rc_u32_(b+8,e->mode);
        ok=mulib_rc_hash_field_(&c,e->path,strlen(e->path))&&mulib_rc_hash_field_(&c,e->digest,32)&&mulib_sha_update(&c,b,sizeof b);}
    return ok&&mulib_sha_final(&c,out,32)?0:-EIO;
}
#define MULIB_TREESYNC_WIRE_MAX_ (64u*1024u*1024u)
int mulib_treesync_encode(const mulib_treesync_manifest *m,void *buf,size_t cap,size_t *written){
    if(!buf||!written||!mulib_treesync_valid_(m))return -EINVAL;
    size_t n=8;
    for(size_t i=0;i<m->count;++i){size_t len=strlen(m->entries[i].path);if(48+len>MULIB_TREESYNC_WIRE_MAX_-n)return -EFBIG;n+=48+len;}
    if(cap<n)return -ENOSPC;
    unsigned char *p=buf;memcpy(p,"MTR1",4);mulib_rc_u32_(p+4,(uint32_t)m->count);p+=8;
    for(size_t i=0;i<m->count;++i){const mulib_treesync_entry *e=m->entries+i;size_t len=strlen(e->path);
        mulib_rc_u32_(p,(uint32_t)len);mulib_rc_u64_(p+4,e->size);mulib_rc_u32_(p+12,e->mode);memcpy(p+16,e->digest,32);memcpy(p+48,e->path,len);p+=48+len;}
    *written=n;return 0;
}
int mulib_treesync_decode(mulib_treesync_manifest *out,const void *bytes,size_t n,size_t max_files,uint64_t max_bytes){
    if(!out||out->entries||!bytes||n<8||n>MULIB_TREESYNC_WIRE_MAX_||!max_files||!max_bytes)return -EINVAL;
    const unsigned char *p=bytes;if(memcmp(p,"MTR1",4))return -EPROTO;
    size_t count=mulib_rc_get32_(p+4);p+=8;n-=8;
    if(count>max_files||count>1000000||count>n/49)return -EFBIG;
    mulib_treesync_manifest m=MULIB_TREESYNC_INIT;m.entries=calloc(count?count:1,sizeof *m.entries);if(!m.entries)return -ENOMEM;
    m.capacity=count;int rc=0;
    for(size_t i=0;i<count;++i){
        if(n<48){rc=-EPROTO;break;}
        size_t len=mulib_rc_get32_(p);uint64_t size=mulib_rc_get64_(p+4);uint32_t mode=mulib_rc_get32_(p+12);
        if(!len||len>4096||len>n-48||size>max_bytes-m.total||mode>0777||memchr(p+48,0,len)){rc=-EPROTO;break;}
        mulib_treesync_entry *e=m.entries+m.count;e->path=malloc(len+1);if(!e->path){rc=-ENOMEM;break;}
        memcpy(e->path,p+48,len);e->path[len]=0;memcpy(e->digest,p+16,32);e->size=size;e->mode=mode;++m.count;m.total+=size;
        p+=48+len;n-=48+len;
    }
    if(!rc&&(n||!mulib_treesync_valid_(&m)))rc=-EPROTO;
    if(rc){mulib_treesync_free(&m);return rc;}
    *out=m;return 0;
}
int mulib_treesync_diff(const mulib_treesync_manifest *a,const mulib_treesync_manifest *b,mulib_treesync_change_fn fn,void *user){
    if(!fn||!mulib_treesync_valid_(a)||!mulib_treesync_valid_(b))return -EINVAL;
    /* Delete removed files first, then add/replace. Directory/file transitions
     * need explicit directory handling by the caller. */
    size_t i=0,j=0;while(i<a->count){
        while(j<b->count&&strcmp(b->entries[j].path,a->entries[i].path)<0)++j;
        if(j==b->count||strcmp(a->entries[i].path,b->entries[j].path)){int rc=fn(user,a->entries+i,NULL);if(rc)return rc;}++i;}
    i=j=0;while(j<b->count){
        while(i<a->count&&strcmp(a->entries[i].path,b->entries[j].path)<0)++i;
        const mulib_treesync_entry *x=i<a->count&&!strcmp(a->entries[i].path,b->entries[j].path)?a->entries+i:NULL,*y=b->entries+j;
        if(!x||x->size!=y->size||x->mode!=y->mode||memcmp(x->digest,y->digest,32)){int rc=fn(user,x,y);if(rc)return rc;}++j;}
    return 0;
}
static int mulib_treesync_parent_(int root,const char *path,int create,char leaf[256]){
    if(root<0||!mulib_rc_path_(path))return -EINVAL;
    int d=openat(root,".",O_RDONLY|O_DIRECTORY|O_CLOEXEC);if(d<0)return -errno;
    const char *p=path,*slash;while((slash=strchr(p,'/'))){char name[256];size_t n=(size_t)(slash-p);memcpy(name,p,n);name[n]=0;
        if(create&&mkdirat(d,name,0700)&&errno!=EEXIST){int rc=-errno;close(d);return rc;}
        int next=openat(d,name,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);if(next<0){int rc=-errno;close(d);return rc;}close(d);d=next;p=slash+1;}
    strcpy(leaf,p);return d;
}
int mulib_treesync_materialize(int root,const mulib_contentstore *s,const mulib_treesync_entry *e){
    if(!e||!mulib_rc_path_(e->path)||e->mode>0777)return -EINVAL;
    void *bytes=NULL;size_t n=0;int rc=mulib_contentstore_get(s,e->digest,&bytes,&n);if(rc)return rc;
    if(n!=e->size){free(bytes);return -EBADMSG;}
    char leaf[256];int dir=mulib_treesync_parent_(root,e->path,1,leaf);if(dir<0){free(bytes);return dir;}
    char tmp[80];int fd=-1;for(unsigned i=0;i<1024;++i){snprintf(tmp,sizeof tmp,".rc-sync-%ld-%u",(long)getpid(),i);
        if(!strcmp(tmp,leaf))continue;
        fd=openat(dir,tmp,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);if(fd>=0)break;if(errno!=EEXIST){rc=-errno;break;}}
    if(fd<0){free(bytes);close(dir);return rc?rc:-EBUSY;}
    size_t off=0;while(off<n){size_t want=n-off;if(want>65536)want=65536;ssize_t k=write(fd,(unsigned char *)bytes+off,want);
        if(k<0&&errno==EINTR)continue;
        if(k<=0){rc=k<0?-errno:-EIO;break;}off+=(size_t)k;}
    free(bytes);
    if(!rc&&(fchmod(fd,(mode_t)e->mode)||fsync(fd)))rc=-errno;
    if(close(fd)&&!rc)rc=-errno;
    if(!rc&&renameat(dir,tmp,dir,leaf))rc=-errno;
    if(rc)unlinkat(dir,tmp,0);
    if(!rc&&fsync(dir))rc=-errno;
    close(dir);return rc;
}
int mulib_treesync_delete(int root,const char *path){
    char leaf[256];int dir=mulib_treesync_parent_(root,path,0,leaf);if(dir<0)return dir;
    struct stat st;int rc=0;
    if(fstatat(dir,leaf,&st,AT_SYMLINK_NOFOLLOW))rc=-errno;
    else if(!S_ISREG(st.st_mode))rc=-ENOTSUP;
    else if(unlinkat(dir,leaf,0)||fsync(dir))rc=-errno;
    close(dir);return rc;
}
/* Only remove empty directories beneath the managed root. Unknown files are
 * never deleted; a nonempty directory blocks a directory-to-file transition. */
static int mulib_treesync_prune_(int root,const char *path){
    char copy[4097];strcpy(copy,path);char *slash;
    while((slash=strrchr(copy,'/'))){*slash=0;char leaf[256];int dir=mulib_treesync_parent_(root,copy,0,leaf);if(dir<0)return dir==-ENOENT?0:dir;
        int rc=0;if(unlinkat(dir,leaf,AT_REMOVEDIR)){if(errno==ENOTEMPTY||errno==EEXIST){close(dir);return 0;}rc=-errno;}else if(fsync(dir))rc=-errno;
        close(dir);if(rc)return rc;
    }return 0;
}
typedef struct mulib_treesync_apply_context_ {int root;const mulib_contentstore *store;} mulib_treesync_apply_context_;
static int mulib_treesync_apply_change_(void *user,const mulib_treesync_entry *old,const mulib_treesync_entry *now){
    mulib_treesync_apply_context_ *c=user;
    if(now)return mulib_treesync_materialize(c->root,c->store,now);
    int rc=mulib_treesync_delete(c->root,old->path);if(rc==-ENOENT)rc=0;
    return rc?rc:mulib_treesync_prune_(c->root,old->path);
}
int mulib_treesync_apply(int root,const mulib_contentstore *s,const mulib_treesync_manifest *before,const mulib_treesync_manifest *after){
    if(root<0||!s||s->dirfd<0||!mulib_treesync_valid_(before)||!mulib_treesync_valid_(after))return -EINVAL;
    /* Preflight every required blob. Application is incremental, not a
     * whole-tree transaction; on I/O failure caller can safely rescan/retry. */
    for(size_t i=0;i<after->count;++i){
        void *bytes=NULL;size_t n=0;int rc=mulib_contentstore_get(s,after->entries[i].digest,&bytes,&n);
        free(bytes);if(rc)return rc;if(n!=after->entries[i].size)return -EBADMSG;
    }
    mulib_treesync_apply_context_ c={root,s};return mulib_treesync_diff(before,after,mulib_treesync_apply_change_,&c);
}

#endif
