/** @file mulib-dirscan.h
 * @brief POSIX recursive directory scan using lstat (does not follow symlinks); bounded depth/count.
 * Define MULIB_IMPL_DIRSCAN and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_DIRSCAN_H
#define MULIB_DIRSCAN_H
#include "mulib-buffer.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef int (*mulib_dirscan_fn)(void *,const char *relative,unsigned mode,uint64_t size);
int mulib_dirscan(const char *,unsigned max_depth,size_t max_entries,mulib_dirscan_fn,void *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_DIRSCAN) && !defined(MULIB_DIRSCAN_IMPLEMENTED)
#define MULIB_DIRSCAN_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-common.h"
#include <dirent.h>
#include <sys/stat.h>
static int mulib_dirscan_rec_(const char *root,const char *relative,unsigned depth,size_t *left,mulib_dirscan_fn visit,void *ctx){
    char *path=*relative?mv_join(root,relative):mv_join(root,".");if(!path)return 0;
    DIR *d=opendir(path);free(path);if(!d)return 0;
    int ok=1;for(;;){errno=0;struct dirent *e=readdir(d);if(!e){if(errno)ok=0;break;}if(!strcmp(e->d_name,".")||!strcmp(e->d_name,".."))continue;
        if(!*left){ok=0;break;}(*left)--;
        char *r=*relative?mv_join(relative,e->d_name):malloc(strlen(e->d_name)+1);if(r&&!*relative)strcpy(r,e->d_name);
        char *p=r?mv_join(root,r):NULL;struct stat st;
        ok=p&&!lstat(p,&st)&&visit(ctx,r,(unsigned)st.st_mode,(uint64_t)st.st_size);
        if(ok&&S_ISDIR(st.st_mode))ok=depth&&mulib_dirscan_rec_(root,r,depth-1,left,visit,ctx);
        free(r);free(p);if(!ok)break;}
    if(closedir(d))ok=0;
    return ok;
}
int mulib_dirscan(const char *root,unsigned depth,size_t max,mulib_dirscan_fn visit,void *ctx){return root&&visit&&depth<=256&&mulib_dirscan_rec_(root,"",depth,&max,visit,ctx);}
#endif
