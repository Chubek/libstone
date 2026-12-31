/* Locate ar binary-package members control.tar and data.tar.
 * See manual/mulib-deb.md. C11, caller-owned buffers.
 */
#ifndef MULIB_DEB_H
#define MULIB_DEB_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_deb(const unsigned char *p,size_t n,mulib_distro_view *control,mulib_distro_view *data) {
if(!p||n<8||memcmp(p,"!<arch>\n",8)||!control||!data)return 0;
 control->n=data->n=0;size_t i=8;int version=0;while(i<n){if(n-i<60||memcmp(p+i+58,"`\n",2))return 0;
 size_t z=10;while(z&&p[i+48+z-1]==' ')z--;uint64_t l;if(!mulib_distro_u64((const char*)p+i+48,z,10,&l)||!mulib_distro_range(i+60,l,n))return 0;
 const unsigned char *s=p+i+60;if(!memcmp(p+i,"debian-binary",13)&&l==4&&!memcmp(s,"2.0\n",4))version=1;
 if(!memcmp(p+i,"control.tar",11)){control->p=s;control->n=(size_t)l;}if(!memcmp(p+i,"data.tar",8)){data->p=s;data->n=(size_t)l;}
 i+=60+(size_t)l;if(l&1){if(i==n)return 0;i++;}}
 return version&&control->n&&data->n;
}
#ifdef __cplusplus
}
#endif
#endif
