/* Write one package component as a safe tab-separated inventory entry.
 * See manual/mulib-sbom.md. C11, caller-owned buffers.
 */
#ifndef MULIB_SBOM_H
#define MULIB_SBOM_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_sbom(mulib_distro_sink sink,void *ctx,const char *name,const char *version,const char *license) {
if(!sink||!name||!version||!license||strpbrk(name,"\t\r\n")||strpbrk(version,"\t\r\n")||strpbrk(license,"\t\r\n"))return 0;return sink(ctx,name,strlen(name))&&sink(ctx,"\t",1)&&sink(ctx,version,strlen(version))&&sink(ctx,"\t",1)&&sink(ctx,license,strlen(license))&&sink(ctx,"\n",1);
}
#ifdef __cplusplus
}
#endif
#endif
