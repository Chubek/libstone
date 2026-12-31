/* Validate canonical filesystem trees and resolve path identities.
 * See manual/mulib-fstree.md. C11, caller-owned buffers.
 */
#ifndef MULIB_FSTREE_H
#define MULIB_FSTREE_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {const char *path,*target;uint64_t size,ino;uint32_t mode,uid,gid;uint64_t mtime;unsigned char digest[32];} mulib_fstree_node;
static inline size_t mulib_fstree_find(const mulib_fstree_node *a,size_t n,const char *path){for(size_t i=0;i<n;i++)if(!strcmp(a[i].path,path))return i;return n;}
static inline int mulib_fstree_valid(const mulib_fstree_node *a,size_t n){
 if(!a)return 0;
 for(size_t i=0;i<n;i++){const char *p=a[i].path;if(!mulib_distro_relpath(p)||mulib_fstree_find(a,i,p)!=i)return 0;
 unsigned t=a[i].mode&0170000;if(t!=0100000&&t!=0040000&&t!=0120000&&t!=0020000&&t!=0060000&&t!=0010000)return 0;
 if((t==0120000)!=!!a[i].target)return 0;
 const char *slash=strrchr(p,'/');if(slash){size_t len=(size_t)(slash-p),j=0;for(;j<i;j++)if(strlen(a[j].path)==len&&!memcmp(a[j].path,p,len)&&(a[j].mode&0170000)==0040000)break;if(j==i)return 0;}
 }return 1;
}
#ifdef __cplusplus
}
#endif
#endif
