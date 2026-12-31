/* Linux binfmt_misc registration records; optional explicit procfs writer. */
#ifndef MULIB_SHEBANG_BINFMT_H
#define MULIB_SHEBANG_BINFMT_H
#include "mulib-shebang-probe.h"
#ifdef __cplusplus
extern "C" {
#endif
enum {MULIB_SBANG_BINFMT_P=1u,MULIB_SBANG_BINFMT_O=2u,MULIB_SBANG_BINFMT_F=4u};
typedef struct {
 const char *name,*interpreter,*extension;
 mulib_shebang_rule rule;unsigned flags;
} mulib_shebang_binfmt;
static inline int mulib_shebang_binfmt_name_(const char *s){
 if(!s||!strcmp(s,"register")||!strcmp(s,"status"))return 0;
 mulib_shebang_span v={s,strlen(s)};return mulib_sbang_name(v);
}
static inline int mulib_shebang_binfmt_field_(const char *s){
 if(!s||!*s)return 0;
 for(const unsigned char *p=(const unsigned char *)s;*p;p++)if(*p<32||*p==127||*p==':'||*p=='\\')return 0;
 return 1;
}
/* Conservative older-kernel limits: offset+magic <=128 and interpreter
 * <=127 bytes. Every magic/mask byte is hex escaped. Credential flag C is
 * intentionally unsupported. Name and extension are restricted identifiers. */
static inline int mulib_shebang_binfmt_encode(const mulib_shebang_binfmt *b,char *out,size_t cap,size_t *written){
 if(!b||!out||!written||!mulib_shebang_binfmt_name_(b->name)||
    !mulib_sbang_abspath(b->interpreter)||!mulib_shebang_binfmt_field_(b->interpreter)||
    strlen(b->interpreter)>127||(b->flags&~7u))return MULIB_SBANG_INVALID;
 char buf[1921];size_t w=0;int q;
 if(b->extension){
  mulib_shebang_span x={b->extension,strlen(b->extension)};
  if(!mulib_sbang_name(x)||strchr(b->extension,'.')||b->rule.length||b->rule.mask||b->rule.magic)return MULIB_SBANG_INVALID;
  q=snprintf(buf,sizeof buf,":%s:E::%s::%s:",b->name,b->extension,b->interpreter);
  if(q<0||(size_t)q>=sizeof buf)return MULIB_SBANG_LIMIT;
  w=(size_t)q;
 }else{
  if(!mulib_shebang_rule_valid(&b->rule)||b->rule.offset>128||b->rule.length>128-b->rule.offset)return MULIB_SBANG_INVALID;
  q=snprintf(buf,sizeof buf,":%s:M:%zu:",b->name,b->rule.offset);
  if(q<0||(size_t)q>=sizeof buf)return MULIB_SBANG_LIMIT;
  w=(size_t)q;
  static const char hex[]="0123456789abcdef";
  for(unsigned pass=0;pass<2;pass++){
   const unsigned char *p=pass?b->rule.mask:b->rule.magic;
   if(p)for(size_t i=0;i<b->rule.length;i++){
    if(w>sizeof(buf)-5)return MULIB_SBANG_LIMIT;
    buf[w++]='\\';buf[w++]='x';buf[w++]=hex[p[i]>>4];buf[w++]=hex[p[i]&15];
   }
   if(w>=sizeof(buf)-1)return MULIB_SBANG_LIMIT;
   buf[w++]=':';
  }
  q=snprintf(buf+w,sizeof buf-w,"%s:",b->interpreter);
  if(q<0||(size_t)q>=sizeof buf-w)return MULIB_SBANG_LIMIT;
  w+=(size_t)q;
 }
 if(w>sizeof(buf)-4)return MULIB_SBANG_LIMIT;
 if(b->flags&MULIB_SBANG_BINFMT_P)buf[w++]='P';
 if(b->flags&MULIB_SBANG_BINFMT_O)buf[w++]='O';
 if(b->flags&MULIB_SBANG_BINFMT_F)buf[w++]='F';
 if(w>=cap)return MULIB_SBANG_LIMIT;
 buf[w]=0;memcpy(out,buf,w+1);*written=w;return 0;
}
#if defined(MULIB_SHEBANG_BINFMT_LINUX) && defined(__linux__)
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <sys/vfs.h>
/* Caller explicitly passes an open binfmt_misc directory. Never mounts or
 * seeks privilege. One write per record, no retry after partial success. */
static inline int mulib_shebang_binfmt_write_(int dirfd,const char *name,const char *p,size_t n){
 struct statfs fs;
 if(dirfd<0||fstatfs(dirfd,&fs)||(unsigned long)fs.f_type!=0x42494e4dUL)return MULIB_SBANG_IO;
 int fd=openat(dirfd,name,O_WRONLY|O_NOFOLLOW|O_CLOEXEC);
 if(fd<0)return MULIB_SBANG_IO;
 ssize_t z;do{z=write(fd,p,n);}while(z<0&&errno==EINTR);
 int rc=close(fd);return z>=0&&(size_t)z==n&&!rc?0:MULIB_SBANG_IO;
}
static inline int mulib_shebang_binfmt_register_at(int dirfd,const mulib_shebang_binfmt *b){
 char buf[1921];size_t n;int rc=mulib_shebang_binfmt_encode(b,buf,sizeof buf,&n);
 return rc?rc:mulib_shebang_binfmt_write_(dirfd,"register",buf,n);
}
static inline int mulib_shebang_binfmt_remove_at(int dirfd,const char *name){
 if(!mulib_shebang_binfmt_name_(name))return MULIB_SBANG_INVALID;
 return mulib_shebang_binfmt_write_(dirfd,name,"-1",2);
}
#endif
#ifdef __cplusplus
}
#endif
#endif
