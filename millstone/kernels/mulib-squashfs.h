/* Probe squashfs filesystem magic at a fixed superblock offset.
 * See manual/mulib-squashfs.md. C11, caller-owned buffers.
 */
#ifndef MULIB_SQUASHFS_H
#define MULIB_SQUASHFS_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_squashfs(const unsigned char *p,size_t n) {
return p&&n>=4&&!memcmp(p+0,"hsqs",4);
}

#include "detail/mulib-image-core.h"
static inline unsigned mulib_squashfs_type_(uint32_t mode){return (mode&0170000)==0040000?1:(mode&0170000)==0120000?3:2;}
static inline size_t mulib_squashfs_id_(uint32_t *ids,size_t *n,uint32_t id){
 for(size_t i=0;i<*n;i++)if(ids[i]==id)return i;
 ids[*n]=id;return (*n)++;
}
/* Native SquashFS 4.0, uncompressed 4KiB file data, one inode and one
 * directory metadata block, no fragments/xattrs/export lookup. */
static inline int mulib_squashfs_write(const mulib_image_node *a,size_t n,void *image,size_t cap,size_t *written){
 mulib_image_layout l[MULIB_IMAGE_MAX_NODES];
 size_t ino[MULIB_IMAGE_MAX_NODES],dir[MULIB_IMAGE_MAX_NODES],dlen[MULIB_IMAGE_MAX_NODES],data[MULIB_IMAGE_MAX_NODES];
 uint16_t uid[MULIB_IMAGE_MAX_NODES],gid[MULIB_IMAGE_MAX_NODES];uint32_t ids[2*MULIB_IMAGE_MAX_NODES];size_t ni=0;
 if(!written||!mulib_image_plan(a,n,l))return 0;
 size_t ip=0,dp=0,fp=96;
 for(size_t i=0;i<n;i++){
  uid[i]=(uint16_t)mulib_squashfs_id_(ids,&ni,a[i].uid);gid[i]=(uint16_t)mulib_squashfs_id_(ids,&ni,a[i].gid);
  unsigned t=mulib_squashfs_type_(a[i].mode);size_t il=32,dl=0;
  if(t==1){
   size_t count=0;for(size_t j=1;j<n;j++)if(l[j].parent==i){dl+=8+strlen(l[j].name);count++;}
   if(count)dl+=12;
  }else if(t==2){
   size_t b=mulib_image_blocks(a[i].size);if(b>(8192-32)/4||a[i].size>UINT32_MAX-fp)return 0;
   il+=4*b;data[i]=fp;fp+=a[i].size;
  }else{if(a[i].size>8192-24)return 0;il=24+a[i].size;}
  if(il>8192-ip||dl>8192-dp)return 0;
  ino[i]=ip;ip+=il;dir[i]=dp;dlen[i]=dl;dp+=dl;
 }
 if(fp>SIZE_MAX-20000)return 0;
 size_t inode_table=fp,dir_table=fp+2+ip,dir_bytes=dp?dp:1,id_meta=dir_table+2+dir_bytes,id_table=id_meta+2+4*ni;
 if(id_table>SIZE_MAX-8||id_table+8>SIZE_MAX-4095)return 0;
 size_t used=id_table+8;*written=(used+4095)&~(size_t)4095;
 if(!image)return 1;
 if(cap<*written)return 0;
 unsigned char *p=(unsigned char *)image;memset(p,0,*written);
 mulib_image_w32(p,0x73717368);mulib_image_w32(p+4,(uint32_t)n);mulib_image_w32(p+8,a[0].mtime);
 mulib_image_w32(p+12,4096);mulib_image_w16(p+20,1);mulib_image_w16(p+22,12);mulib_image_w16(p+24,0xa13);
 mulib_image_w16(p+26,(uint16_t)ni);mulib_image_w16(p+28,4);mulib_image_w64(p+32,ino[0]);mulib_image_w64(p+40,used);
 mulib_image_w64(p+48,id_table);mulib_image_w64(p+56,UINT64_MAX);mulib_image_w64(p+64,inode_table);
 mulib_image_w64(p+72,dir_table);mulib_image_w64(p+80,UINT64_MAX);mulib_image_w64(p+88,UINT64_MAX);
 mulib_image_w16(p+inode_table,(uint16_t)(0x8000|ip));mulib_image_w16(p+dir_table,(uint16_t)(0x8000|dir_bytes));
 mulib_image_w16(p+id_meta,(uint16_t)(0x8000|4*ni));mulib_image_w64(p+id_table,id_meta);
 for(size_t i=0;i<ni;i++)mulib_image_w32(p+id_meta+2+i*4,ids[i]);
 for(size_t i=0;i<n;i++){
  unsigned t=mulib_squashfs_type_(a[i].mode);unsigned char *q=p+inode_table+2+ino[i];
  mulib_image_w16(q,(uint16_t)t);mulib_image_w16(q+2,(uint16_t)(a[i].mode&07777));mulib_image_w16(q+4,uid[i]);mulib_image_w16(q+6,gid[i]);
  mulib_image_w32(q+8,a[i].mtime);mulib_image_w32(q+12,(uint32_t)i+1);
  if(t==1){
   size_t idx[MULIB_IMAGE_MAX_NODES],nc=mulib_image_children(l,n,i,idx);
   mulib_image_w32(q+20,(uint32_t)nc+2);mulib_image_w16(q+24,(uint16_t)(dlen[i]+3));
   mulib_image_w16(q+26,(uint16_t)dir[i]);mulib_image_w32(q+28,i?(uint32_t)l[i].parent+1:0);
   if(nc){unsigned char *d=p+dir_table+2+dir[i];mulib_image_w32(d,(uint32_t)nc-1);mulib_image_w32(d+8,1);d+=12;
    for(size_t j=0;j<nc;j++){size_t k=idx[j],len=strlen(l[k].name);mulib_image_w16(d,(uint16_t)ino[k]);
     mulib_image_w16(d+2,(uint16_t)k);mulib_image_w16(d+4,(uint16_t)mulib_squashfs_type_(a[k].mode));
     mulib_image_w16(d+6,(uint16_t)(len-1));memcpy(d+8,l[k].name,len);d+=8+len;
    }
   }
  }else if(t==2){
   mulib_image_w32(q+16,(uint32_t)data[i]);mulib_image_w32(q+20,UINT32_MAX);mulib_image_w32(q+28,(uint32_t)a[i].size);
   size_t left=a[i].size;for(size_t j=0;left;j++){size_t z=left<4096?left:4096;mulib_image_w32(q+32+j*4,0x1000000|(uint32_t)z);left-=z;}
   if(a[i].size)memcpy(p+data[i],a[i].data,a[i].size);
  }else{
   mulib_image_w32(q+16,1);mulib_image_w32(q+20,(uint32_t)a[i].size);memcpy(q+24,a[i].data,a[i].size);
  }
 }return 1;
}
#ifdef __cplusplus
}
#endif
#endif
