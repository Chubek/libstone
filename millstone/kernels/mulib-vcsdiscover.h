/** @file mulib-vcsdiscover.h
 * @brief POSIX repository discovery of .git directories, gitfiles and bare repositories.
 * Define MULIB_IMPL_VCSDISCOVER and dependency implementation switches once.
 * Unless specified otherwise, return 1 on success, 0 on invalid input or
 * failure. Borrowed spans must remain alive; owning buffers use mulib_buffer_free.
 */
#ifndef MULIB_VCSDISCOVER_H
#define MULIB_VCSDISCOVER_H
#include "mulib-fs.h"
#include "mulib-buffer.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Appends NUL-terminated absolute paths (empty worktree for bare repositories). */
int mulib_vcsdiscover(const char *start,mulib_buffer_t *gitdir,mulib_buffer_t *worktree);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_VCSDISCOVER) && !defined(MULIB_VCSDISCOVER_IMPLEMENTED)
#define MULIB_VCSDISCOVER_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include <errno.h>
#include "detail/mulib-vcs-common.h"
#include <sys/stat.h>
#include <unistd.h>
static int mulib_vcsdiscover_dir_(const char *p){struct stat st;return !stat(p,&st)&&S_ISDIR(st.st_mode);}
static int mulib_vcsdiscover_git_(const char *p){
    char *head=mv_join(p,"HEAD"),*obj=mv_join(p,"objects"),*common=mv_join(p,"commondir");
    int ok=head&&obj&&common&&!access(head,R_OK)&&(mulib_vcsdiscover_dir_(obj)||!access(common,R_OK));free(head);free(obj);free(common);return ok;
}
int mulib_vcsdiscover(const char *start,mulib_buffer_t *gitdir,mulib_buffer_t *worktree){
    if(!start||!gitdir||!worktree||gitdir==worktree)return 0;
    char *dir=realpath(start,NULL);if(!dir)return 0;
    int ok=0;size_t a=gitdir->length,b=worktree->length;
    if(!mulib_vcsdiscover_dir_(dir))goto done;
    for(;;){
        char *g=mv_join(dir,".git");if(!g)goto done;
        if(!mulib_vcsdiscover_dir_(g)){size_t len;unsigned char *p=mulib_fs_read_bounded(g,8192,&len);
            if(p&&len>8&&!memcmp(p,"gitdir: ",8)){while(len&&(p[len-1]=='\r'||p[len-1]=='\n'))p[--len]=0;
                if(!memchr(p+8,0,len-8)){char *q=p[8]=='/'?realpath((const char *)p+8,NULL):mv_join(dir,(const char *)p+8);if(q&&p[8]!='/'){char *r=realpath(q,NULL);free(q);q=r;}free(g);g=q;}}free(p);}
        if(g&&mulib_vcsdiscover_git_(g)){ok=mulib_buffer_append(gitdir,g,strlen(g)+1)&&mulib_buffer_append(worktree,dir,strlen(dir)+1);free(g);goto done;}
        free(g);if(mulib_vcsdiscover_git_(dir)){ok=mulib_buffer_append(gitdir,dir,strlen(dir)+1)&&mv_byte(worktree,0);goto done;}
        char *slash=strrchr(dir,'/');if(!slash||!strcmp(dir,"/"))break;if(slash==dir)dir[1]=0;else *slash=0;
    }
done:free(dir);if(!ok){gitdir->length=a;worktree->length=b;}return ok;
}
#endif
