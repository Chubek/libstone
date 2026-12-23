/** @file mulib-socks.h
 * @brief SOCKS5 CONNECT client, UDP envelopes and SOCKS4a requests.
 * Define MULIB_IMPL_SOCKS once. See manual/proxy.md.
 */
#ifndef MULIB_SOCKS_H
#define MULIB_SOCKS_H
#include <stddef.h>
#include <stdint.h>
#include "mulib-proxy-endpoint.h"
#include "mulib-proxy-io.h"
#include "mulib-socks5.h"
#ifdef __cplusplus
extern "C" {
#endif
int mulib_socks_address(const mulib_proxy_endpoint_t *ep, mulib_socks5_address_t *a);
int mulib_socks_udp_pack(const mulib_socks5_address_t *a, const void *payload,
                         size_t n, uint8_t *buf, size_t cap, size_t *used);
int mulib_socks_udp_parse(const uint8_t *p, size_t n, mulib_socks5_address_t *a,
                          size_t *offset);
int mulib_socks_connect(int fd, const mulib_proxy_endpoint_t *ep, int version);
int mulib_socks_associate(int fd, mulib_socks5_address_t *relay);
#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_SOCKS) && !defined(MULIB_SOCKS_IMPLEMENTED)
#define MULIB_SOCKS_IMPLEMENTED
#include <errno.h>
#include <string.h>
#include <arpa/inet.h>
int mulib_socks_address(const mulib_proxy_endpoint_t *ep, mulib_socks5_address_t *a)
{
  mulib_proxy_endpoint_t tmp;
  if (!a || !ep || mulib_proxy_endpoint(&tmp,ep->host,ep->port)) return -EINVAL;
  a->port = tmp.port;
  if (inet_pton(AF_INET,tmp.host,a->host)==1) {
    a->type = 1;
    a->length = 4;
  } else if (inet_pton(AF_INET6,tmp.host,a->host)==1) {
    a->type = 4;
    a->length = 16;
  } else {
    a->type = 3;
    a->length = strlen(tmp.host);
    memcpy(a->host,tmp.host,a->length);
  }
  return 0;
}

int mulib_socks_udp_pack(const mulib_socks5_address_t *a, const void *payload,
                         size_t n, uint8_t *buf, size_t cap, size_t *used)
{
  size_t k;
  if (!buf || !used || !a || (!payload && n)) return -EINVAL;
  if (cap < 3 || !mulib_socks5_address_encode(a,buf+3,cap-3,&k)
      || n > cap-3-k) return -ENOSPC;
  memset(buf,0,3);
  if (n) memcpy(buf+3+k,payload,n);
  *used = 3+k+n;
  return 0;
}

int mulib_socks_udp_parse(const uint8_t *p, size_t n, mulib_socks5_address_t *a,
                          size_t *offset)
{
  size_t k;
  if (!p || !a || !offset || n < 3 || p[0] || p[1]) return -EINVAL;
  if (p[2]) return -ENOTSUP;
  if (mulib_socks5_address_decode(p+3,n-3,a,&k)!=1) return -EBADMSG;
  *offset = k+3;
  return 0;
}

static int mulib_socks_handshake_(int fd, const mulib_proxy_endpoint_t *ep,
                                  int version, mulib_socks5_address_t *relay)
{
  uint8_t b[272] = {5,1,0};
  mulib_socks5_address_t a;
  size_t n;
  int r = 0;
  if (relay) {
    memset(&a,0,sizeof a);
    a.type=1;
    a.length=4;
  } else r=mulib_socks_address(ep,&a);
  if (r) return r;
  if (version == 4) {
    if (a.type == 4) return -EAFNOSUPPORT;
    b[0] = 4;
    b[2] = a.port >> 8;
    b[3] = a.port & 255;
    n = 9;
    if (a.type == 1) memcpy(b+4,a.host,4);
    else {
      b[7] = 1;
      memcpy(b+9,a.host,a.length);
      n += a.length+1;
    }
    if ((r=mulib_proxy_transfer(fd,b,n,1)) || (r=mulib_proxy_transfer(fd,b,8,0))) return r;
    return !b[0] && b[1]==90 ? 0 : -ECONNREFUSED;
  }
  if (version != 5) return -EINVAL;
  if ((r=mulib_proxy_transfer(fd,b,3,1)) || (r=mulib_proxy_transfer(fd,b,2,0))) return r;
  if (b[0]!=5 || b[1]) return -EACCES;
  if (!mulib_socks5_encode(relay ? 3 : 1,0,&a,b,sizeof b,&n)) return -EINVAL;
  if ((r=mulib_proxy_transfer(fd,b,n,1))) return r;
  for (n=1; n<=sizeof b; ++n) {
    unsigned code;
    if ((r=mulib_proxy_transfer(fd,b+n-1,1,0))) return r;
    size_t used;
    r = mulib_socks5_decode(b,n,1,&code,&a,&used);
    if (r<0) return -EPROTO;
    if (r==1) {
      if (code) return -ECONNREFUSED;
      if (relay) *relay=a;
      return 0;
    }
  }
  return -EPROTO;
}

int mulib_socks_connect(int fd, const mulib_proxy_endpoint_t *ep, int version)
{
  return mulib_socks_handshake_(fd,ep,version,NULL);
}

int mulib_socks_associate(int fd, mulib_socks5_address_t *relay)
{
  if (!relay) return -EINVAL;
  return mulib_socks_handshake_(fd,NULL,5,relay);
}
#endif
