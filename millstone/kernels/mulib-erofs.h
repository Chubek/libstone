/* Probe erofs filesystem magic at a fixed superblock offset.
 * See manual/mulib-erofs.md. C11, caller-owned buffers.
 */
#ifndef MULIB_EROFS_H
#define MULIB_EROFS_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_erofs(const unsigned char *p,size_t n) {
return p&&n>=1028&&!memcmp(p+1024,"\xe2\xe1\xf5\xe0",4);
}

#include "detail/mulib-image-core.h"
/* Extended 64-byte inodes, 4KiB flat uncompressed data, one directory
 * block per directory, uid/gid/mtime preserved. */
static inline void mulib_erofs_dirent_(unsigned char *p,size_t slot,size_t nid,unsigned type,size_t nameoff){
 unsigned char *d=p+12*slot;mulib_image_w64(d,nid);mulib_image_w16(d+8,(uint16_t)nameoff);d[10]=(unsigned char)type;
}
static inline int mulib_erofs_write(const mulib_image_node *a,size_t n,void *image,size_t cap,size_t *written,const unsigned char uuid[16]){
 mulib_image_layout l[MULIB_IMAGE_MAX_NODES];size_t start[MULIB_IMAGE_MAX_NODES],size[MULIB_IMAGE_MAX_NODES];
 if(!written||!mulib_image_plan(a,n,l))return 0;
 size_t next=1+mulib_image_blocks((n+1)*64);
 for(size_t i=0;i<n;i++){
  size[i]=a[i].size;
  if((a[i].mode&0170000)==0040000){
   size[i]=27;
   for(size_t j=1;j<n;j++)if(l[j].parent==i)size[i]+=12+strlen(l[j].name);
   if(size[i]>4096)return 0;
  }
  size_t b=mulib_image_blocks(size[i]);if(b>UINT32_MAX-next)return 0;
  start[i]=next;next+=b;
 }
 if(next>SIZE_MAX/4096)return 0;
 *written=next*4096;if(!image)return 1;if(cap<*written)return 0;
 unsigned char *p=(unsigned char *)image;memset(p,0,*written);unsigned char *sb=p+1024;
 mulib_image_w32(sb,0xe0f5e1e2);mulib_image_w32(sb+8,2);sb[12]=12;mulib_image_w16(sb+14,2);
 mulib_image_w64(sb+16,n);mulib_image_w64(sb+24,a[0].mtime);mulib_image_w32(sb+36,(uint32_t)next);mulib_image_w32(sb+40,1);
 if(uuid)memcpy(sb+48,uuid,16);
 for(size_t i=0;i<n;i++){
  unsigned char *inode=p+4096+64*(i+1);unsigned t=a[i].mode&0170000;
  mulib_image_w16(inode,1);mulib_image_w16(inode+4,(uint16_t)a[i].mode);mulib_image_w64(inode+8,size[i]);
  mulib_image_w32(inode+16,(uint32_t)start[i]);mulib_image_w32(inode+20,(uint32_t)i+1);
  mulib_image_w32(inode+24,a[i].uid);mulib_image_w32(inode+28,a[i].gid);
  mulib_image_w64(inode+32,a[i].mtime);mulib_image_w32(inode+44,l[i].links);
  if(t==0040000){
   unsigned char *d=p+4096*start[i];size_t idx[MULIB_IMAGE_MAX_NODES],nc=mulib_image_children(l,n,i,idx),off=12*(nc+2);
   /* Sort dot entries together with names, including names below '.' in ASCII. */
   size_t child=0;unsigned dots=0;
   for(size_t j=0;j<nc+2;j++){
    const char *name;size_t k;unsigned type;
    const char *dot=dots==0?".":"..";
    if(dots<2&&(child==nc||strcmp(dot,l[idx[child]].name)<0)){
     name=dot;k=dots==0?i:l[i].parent;type=2;dots++;
    }else{
     k=idx[child++];name=l[k].name;type=mulib_image_type(a[k].mode);
    }
    size_t len=strlen(name);mulib_erofs_dirent_(d,j,2*(k+1),type,off);
    memcpy(d+off,name,len);off+=len;
   }
  }else if(a[i].size)memcpy(p+4096*start[i],a[i].data,a[i].size);
 }return 1;
}
#ifdef __cplusplus
}
#endif
#endif
