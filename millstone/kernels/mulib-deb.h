/* Debian binary package ar container: strict member parsing and writing. */
#ifndef MULIB_DEB_H
#define MULIB_DEB_H
#include "detail/mulib-distro-core.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef enum {MULIB_DEB_TAR=0,MULIB_DEB_GZIP,MULIB_DEB_XZ,MULIB_DEB_ZSTD,
 MULIB_DEB_BZIP2,MULIB_DEB_LZMA} mulib_deb_codec;
typedef struct {mulib_distro_view control,data;mulib_deb_codec control_codec,data_codec;} mulib_deb_package;
static inline const char *mulib_deb_suffix_(mulib_deb_codec c){
 static const char *const names[]={"",".gz",".xz",".zst",".bz2",".lzma"};
 return (unsigned)c<sizeof(names)/sizeof(*names)?names[c]:NULL;
}
static inline int mulib_deb_codec_(const char *name,const char *prefix,mulib_deb_codec *out){
 size_t len=strlen(prefix);if(strncmp(name,prefix,len))return 0;
 for(unsigned i=0;i<=MULIB_DEB_LZMA;i++)if(!strcmp(name+len,mulib_deb_suffix_((mulib_deb_codec)i))){*out=(mulib_deb_codec)i;return 1;}
 return 0;
}
/* Parse canonical Debian ar (short member names); reject ambiguous members,
 * invalid padding, wrong ordering and unknown required members. */
static inline int mulib_deb_open(const unsigned char *p,size_t n,mulib_deb_package *out){
 if(!p||n<8||memcmp(p,"!<arch>\n",8)||!out)return 0;
 mulib_deb_package v;memset(&v,0,sizeof v);size_t i=8;unsigned stage=0;
 while(i<n){
  if(n-i<60||memcmp(p+i+58,"`\n",2))return 0;
  size_t z=10;while(z&&p[i+48+z-1]==' ')z--;
  uint64_t l;if(!mulib_distro_u64((const char*)p+i+48,z,10,&l)||!mulib_distro_range(i+60,l,n))return 0;
  char name[17];size_t k=16;while(k&&p[i+k-1]==' ')k--;if(k&&p[i+k-1]=='/')k--;
  if(!k||memchr(p+i,0,k))return 0;
  memcpy(name,p+i,k);name[k]=0;
  const unsigned char *s=p+i+60;
  if(!strcmp(name,"debian-binary")){
   if(stage||l!=4||memcmp(s,"2.0\n",4))return 0;
   stage=1;
  }else if(mulib_deb_codec_(name,"control.tar",&v.control_codec)){
   if(stage!=1||!l)return 0;
   v.control.p=s;v.control.n=(size_t)l;stage=2;
  }else if(mulib_deb_codec_(name,"data.tar",&v.data_codec)){
   if(stage!=2||!l)return 0;
   v.data.p=s;v.data.n=(size_t)l;stage=3;
  }else if(!stage||(stage<3&&name[0]!='_'))return 0;
  i+=60+(size_t)l;
  if(l&1){if(i==n||p[i]!='\n')return 0;i++;}
 }
 if(stage!=3)return 0;
 *out=v;return 1;
}
static inline int mulib_deb(const unsigned char *p,size_t n,mulib_distro_view *control,mulib_distro_view *data){
 mulib_deb_package v;
 if(!control||!data||!mulib_deb_open(p,n,&v))return 0;
 *control=v.control;*data=v.data;return 1;
}
/* Sink returns 1 on success. Inputs are complete tar streams in the
 * specified compression format; this function does not transcode them. */
static inline int mulib_deb_ar_member_(mulib_distro_sink sink,void *ctx,const char *name,const void *p,size_t n){
 if(strlen(name)>16||n>UINT64_C(9999999999)||(!p&&n))return 0;
 char header[61];int z=snprintf(header,sizeof header,"%-16s%-12u%-6u%-6u%-8o%-10llu`\n",name,0u,0u,0u,0100644u,(unsigned long long)n);
 return z==60&&sink(ctx,header,60)&&(!n||sink(ctx,p,n))&&(!(n&1)||sink(ctx,"\n",1));
}
static inline int mulib_deb_write(mulib_distro_sink sink,void *ctx,const mulib_deb_package *p){
 if(!sink||!p||!p->control.p||!p->control.n||!p->data.p||!p->data.n)return 0;
 const char *c=mulib_deb_suffix_(p->control_codec),*d=mulib_deb_suffix_(p->data_codec);
 if(!c||!d||p->control.n>UINT64_C(9999999999)||p->data.n>UINT64_C(9999999999))return 0;
 char cn[17],dn[17];snprintf(cn,sizeof cn,"control.tar%s",c);snprintf(dn,sizeof dn,"data.tar%s",d);
 return sink(ctx,"!<arch>\n",8)&&mulib_deb_ar_member_(sink,ctx,"debian-binary","2.0\n",4)&&
 mulib_deb_ar_member_(sink,ctx,cn,p->control.p,p->control.n)&&mulib_deb_ar_member_(sink,ctx,dn,p->data.p,p->data.n);
}
#ifdef __cplusplus
}
#endif
#endif
