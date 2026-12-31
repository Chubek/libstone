/* Probe ext4 filesystem magic at a fixed superblock offset.
 * See manual/mulib-ext4.md. C11, caller-owned buffers.
 */
#ifndef MULIB_EXT4_H
#define MULIB_EXT4_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_ext4(const unsigned char *p,size_t n) {
return p&&n>=1082&&!memcmp(p+1080,"\x53\xef",2);
}

#include "detail/mulib-image-core.h"
/* Native single-block-group, 4KiB ext4 with extents and filetype; no journal,
 * metadata checksums, hardlink aliases or xattrs. Directory data must fit one
 * block. Caller owns disjoint image memory. All bounds checked before writes. */
static inline uint32_t mulib_ext4_ino_(size_t i){return i?(uint32_t)i+10:2;}
static inline void mulib_ext4_bit_(unsigned char *p,size_t bit){p[bit/8]|=(unsigned char)(1u<<(bit%8));}
static inline void mulib_ext4_dirent_(unsigned char *p,uint32_t ino,unsigned type,const char *name,size_t rec){
 size_t n=strlen(name);mulib_image_w32(p,ino);mulib_image_w16(p+4,(uint16_t)rec);p[6]=(unsigned char)n;p[7]=(unsigned char)type;memcpy(p+8,name,n);
}
static inline int mulib_ext4_write(const mulib_image_node *a,size_t n,void *image,size_t cap,size_t *written,const unsigned char uuid[16]){
 mulib_image_layout l[MULIB_IMAGE_MAX_NODES];size_t start[MULIB_IMAGE_MAX_NODES],blocks[MULIB_IMAGE_MAX_NODES];
 if(!written||!mulib_image_plan(a,n,l))return 0;
 size_t inodes=(n+10+31)/32*32,first=4+inodes/32,next=first,dirs=0;
 for(size_t i=0;i<n;i++){
  unsigned t=a[i].mode&0170000;size_t b=mulib_image_blocks(a[i].size);
  if(t==0040000){
   size_t len=24;dirs++;
   for(size_t j=1;j<n;j++)if(l[j].parent==i)len+=(8+strlen(l[j].name)+3)&~(size_t)3;
   if(len>4096)return 0;
   b=1;
  }else if(t==0120000&&a[i].size<60)b=0;
  if(b>32768-next)return 0;
  start[i]=next;blocks[i]=b;next+=b;
 }
 size_t total=next+16;if(total>32768)return 0;
 *written=total*4096;if(!image)return 1;if(cap<*written)return 0;
 unsigned char *p=(unsigned char *)image;memset(p,0,*written);unsigned char *sb=p+1024,*gd=p+4096,*bb=p+8192,*ib=p+12288;
 mulib_image_w32(sb,(uint32_t)inodes);mulib_image_w32(sb+4,(uint32_t)total);
 mulib_image_w32(sb+12,(uint32_t)(total-next));mulib_image_w32(sb+16,(uint32_t)(inodes-(n+9)));
 mulib_image_w32(sb+24,2);mulib_image_w32(sb+28,2);mulib_image_w32(sb+32,32768);mulib_image_w32(sb+36,32768);mulib_image_w32(sb+40,(uint32_t)inodes);
 mulib_image_w32(sb+48,a[0].mtime);mulib_image_w16(sb+54,UINT16_MAX);mulib_image_w16(sb+56,0xef53);mulib_image_w16(sb+58,1);mulib_image_w16(sb+60,1);
 mulib_image_w32(sb+64,a[0].mtime);mulib_image_w32(sb+76,1);mulib_image_w32(sb+84,11);mulib_image_w16(sb+88,128);
 mulib_image_w32(sb+96,0x42);if(uuid)memcpy(sb+104,uuid,16);mulib_image_w32(sb+264,a[0].mtime);
 mulib_image_w32(gd,2);mulib_image_w32(gd+4,3);mulib_image_w32(gd+8,4);
 mulib_image_w16(gd+12,(uint16_t)(total-next));mulib_image_w16(gd+14,(uint16_t)(inodes-(n+9)));mulib_image_w16(gd+16,(uint16_t)dirs);
 for(size_t j=0;j<32768;j++){if(j<next||j>=total)mulib_ext4_bit_(bb,j);if(j<n+9||j>=inodes)mulib_ext4_bit_(ib,j);}
 for(size_t i=0;i<n;i++){
  unsigned t=a[i].mode&0170000;unsigned char *inode=p+16384+(mulib_ext4_ino_(i)-1)*128;
  uint32_t size=t==0040000?4096:(uint32_t)a[i].size;
  mulib_image_w16(inode,(uint16_t)a[i].mode);mulib_image_w16(inode+2,(uint16_t)a[i].uid);mulib_image_w32(inode+4,size);
  for(unsigned k=8;k<=16;k+=4)mulib_image_w32(inode+k,a[i].mtime);
  mulib_image_w16(inode+24,(uint16_t)a[i].gid);mulib_image_w16(inode+26,(uint16_t)l[i].links);mulib_image_w32(inode+28,(uint32_t)blocks[i]*8);
  mulib_image_w16(inode+120,(uint16_t)(a[i].uid>>16));mulib_image_w16(inode+122,(uint16_t)(a[i].gid>>16));
  if(t==0120000&&a[i].size<60)memcpy(inode+40,a[i].data,a[i].size);
  else{
   mulib_image_w32(inode+32,0x80000);mulib_image_w16(inode+40,0xf30a);mulib_image_w16(inode+42,blocks[i]?1:0);mulib_image_w16(inode+44,4);
   if(blocks[i]){mulib_image_w16(inode+56,(uint16_t)blocks[i]);mulib_image_w32(inode+60,(uint32_t)start[i]);}
   if(t==0040000){
    unsigned char *d=p+start[i]*4096;size_t idx[MULIB_IMAGE_MAX_NODES],nc=mulib_image_children(l,n,i,idx),off=24;
    mulib_ext4_dirent_(d,mulib_ext4_ino_(i),2,".",12);mulib_ext4_dirent_(d+12,mulib_ext4_ino_(l[i].parent),2,"..",nc?12:4084);
    for(size_t j=0;j<nc;j++){size_t k=idx[j],rec=j+1==nc?4096-off:(8+strlen(l[k].name)+3)&~(size_t)3;
     mulib_ext4_dirent_(d+off,mulib_ext4_ino_(k),mulib_image_type(a[k].mode),l[k].name,rec);off+=rec;}
   }else if(a[i].size)memcpy(p+start[i]*4096,a[i].data,a[i].size);
  }
 }return 1;
}
#ifdef __cplusplus
}
#endif
#endif
