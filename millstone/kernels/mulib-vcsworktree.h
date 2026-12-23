/** @file mulib-vcsworktree.h
 * @brief Resolve linked worktree common directory and worktree-private administrative paths.
 * Define MULIB_IMPL_VCSWORKTREE and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSWORKTREE_H
#define MULIB_VCSWORKTREE_H
#include "mulib-vcsdiscover.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
int mulib_vcsworktree_common(const char *gitdir,mulib_buffer_t *);
int mulib_vcsworktree_path(const char *gitdir,const char *relative,int shared,mulib_buffer_t *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSWORKTREE) && !defined(MULIB_VCSWORKTREE_IMPLEMENTED)
#define MULIB_VCSWORKTREE_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-common.h"
int mulib_vcsworktree_common(const char *dir,mulib_buffer_t *out){
    if(!dir||!out)return 0;
    char *path=mv_join(dir,"commondir");if(!path)return 0;
    size_t n;unsigned char *p=mulib_fs_read_bounded(path,8192,&n);free(path);
    if(!p)return mulib_buffer_append(out,dir,strlen(dir)+1);
    while(n&&(p[n-1]=='\r'||p[n-1]=='\n'))p[--n]=0;
    if(!n||memchr(p,0,n)){free(p);return 0;}
    char *q=p[0]=='/'?realpath((const char *)p,NULL):mv_join(dir,(const char *)p);free(p);if(!q)return 0;
    char *resolved=realpath(q,NULL);free(q);if(!resolved)return 0;
    int ok=mulib_buffer_append(out,resolved,strlen(resolved)+1);free(resolved);return ok;
}
int mulib_vcsworktree_path(const char *dir,const char *relative,int shared,mulib_buffer_t *out){
    mulib_buffer_t b={0};if(!dir||!mv_relpath(relative)||!out)return 0;
    if(shared&&!mulib_vcsworktree_common(dir,&b))return 0;
    char *p=mv_join(shared?(const char *)b.data:dir,relative);mulib_buffer_free(&b);if(!p)return 0;
    int ok=mulib_buffer_append(out,p,strlen(p)+1);free(p);return ok;
}
#endif
