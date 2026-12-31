#ifndef MULIB_IMAGE_CORE_H
#define MULIB_IMAGE_CORE_H
#include "mulib-distro-core.h"
#define MULIB_IMAGE_MAX_NODES 128
#define MULIB_IMAGE_BLOCK 4096u
typedef struct {
 const char *path;const void *data;size_t size;
 uint32_t mode,uid,gid,mtime;
} mulib_image_node;
typedef struct {size_t parent;const char *name;uint32_t links;} mulib_image_layout;
/* Root is entry zero with path "". Parents precede children. The bounded
 * base profile supports regular files, directories and symbolic links. */
static inline int mulib_image_plan(const mulib_image_node *a,size_t n,mulib_image_layout *layout){
 if(!a||!layout||!n||n>MULIB_IMAGE_MAX_NODES||!a[0].path||*a[0].path||(a[0].mode&0170000)!=0040000)return 0;
 for(size_t i=0;i<n;i++){
  const char *p=a[i].path;unsigned t=a[i].mode&0170000;
  if(!p||(i&&!mulib_distro_relpath(p))||(a[i].mode&~0177777u)||a[i].size>UINT32_MAX||
    (t!=0040000&&t!=0100000&&t!=0120000)||(a[i].size&&!a[i].data)||
    (t==0040000&&a[i].size)||(t==0120000&&(!a[i].size||memchr(a[i].data,0,a[i].size))))return 0;
  const char *slash=strrchr(p,'/'),*name=slash?slash+1:p;size_t parent=0;
  if(strlen(name)>255)return 0;
  for(size_t j=0;j<i;j++)if(!strcmp(a[j].path,p))return 0;
  if(slash){size_t len=(size_t)(slash-p);for(parent=1;parent<i;parent++)if(strlen(a[parent].path)==len&&!memcmp(a[parent].path,p,len))break;
   if(parent==i||(a[parent].mode&0170000)!=0040000)return 0;
  }
  layout[i].parent=parent;layout[i].name=name;layout[i].links=t==0040000?2:1;
  if(i&&t==0040000)layout[parent].links++;
 }return 1;
}
static inline size_t mulib_image_children(const mulib_image_layout *l,size_t n,size_t root,size_t *idx){
 size_t z=0;
 for(size_t i=1;i<n;i++)if(l[i].parent==root){
  size_t j=z++;while(j&&strcmp(l[idx[j-1]].name,l[i].name)>0){idx[j]=idx[j-1];j--;}idx[j]=i;
 }return z;
}
static inline void mulib_image_w16(unsigned char *p,uint16_t v){mulib_distro_putle(p,v,2);}
static inline void mulib_image_w32(unsigned char *p,uint32_t v){mulib_distro_putle(p,v,4);}
static inline void mulib_image_w64(unsigned char *p,uint64_t v){mulib_distro_putle(p,v,8);}
static inline size_t mulib_image_blocks(size_t bytes){return bytes/MULIB_IMAGE_BLOCK+(bytes%MULIB_IMAGE_BLOCK!=0);}
static inline unsigned mulib_image_type(uint32_t mode){return (mode&0170000)==0040000?2:(mode&0170000)==0120000?7:1;}
#endif
