/** @file mulib-http-proxy.h
 * @brief HTTP/1.x CONNECT handshake with bounded header reads.
 * Define MULIB_IMPL_HTTP_PROXY once. See manual/proxy.md.
 */
#ifndef MULIB_HTTP_PROXY_H
#define MULIB_HTTP_PROXY_H
#include <stddef.h>
#include <stdint.h>
#include "mulib-proxy-endpoint.h"
#include "mulib-proxy-io.h"
#ifdef __cplusplus
extern "C" {
#endif
int mulib_http_proxy_connect(int fd, const mulib_proxy_endpoint_t *ep);
#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_HTTP_PROXY) && !defined(MULIB_HTTP_PROXY_IMPLEMENTED)
#define MULIB_HTTP_PROXY_IMPLEMENTED
#include <errno.h>
#include <string.h>
#include <stdio.h>
int mulib_http_proxy_connect(int fd, const mulib_proxy_endpoint_t *ep)
{
  char host[266], b[8193];
  int r = mulib_proxy_authority(ep,host,sizeof host);
  if (r<0) return r;
  int len = snprintf(b,sizeof b,"CONNECT %s HTTP/1.1\r\nHost: %s\r\n\r\n",host,host);
  if (len<0 || (size_t)len>=sizeof b) return -EOVERFLOW;
  if ((r=mulib_proxy_transfer(fd,b,(size_t)len,1))) return r;
  for (size_t i=0; i<sizeof b-1; ++i) {
    if ((r=mulib_proxy_transfer(fd,b+i,1,0))) return r;
    if (!b[i]) return -EPROTO;
    if (i<3 || memcmp(b+i-3,"\r\n\r\n",4)) continue;
    if (i<15 || (memcmp(b,"HTTP/1.0 ",9) && memcmp(b,"HTTP/1.1 ",9))
        || b[12]!=' ' || strspn(b+9,"0123456789")!=3) return -EPROTO;
    return b[9]=='2' ? 0 : -ECONNREFUSED;
  }
  return -EMSGSIZE;
}
#endif
