/** @file mulib-proxy-udp.h
 * @brief SOCKS5 UDP datagrams on a connected relay socket.
 * Define MULIB_IMPL_PROXY_UDP once. See manual/proxy.md.
 */
#ifndef MULIB_PROXY_UDP_H
#define MULIB_PROXY_UDP_H
#include <stddef.h>
#include <stdint.h>
#include "mulib-socks.h"
#ifdef __cplusplus
extern "C" {
#endif
ssize_t mulib_proxy_udp_send(int fd, const mulib_proxy_endpoint_t *target,
                             const void *payload, size_t n, uint8_t *scratch, size_t cap);
ssize_t mulib_proxy_udp_recv(int fd, mulib_socks5_address_t *src, uint8_t *buf, size_t cap);
#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_PROXY_UDP) && !defined(MULIB_PROXY_UDP_IMPLEMENTED)
#define MULIB_PROXY_UDP_IMPLEMENTED
#include <errno.h>
#include <string.h>
ssize_t mulib_proxy_udp_send(int fd, const mulib_proxy_endpoint_t *target,
                             const void *payload, size_t n, uint8_t *scratch, size_t cap)
{
  mulib_socks5_address_t a;
  size_t used;
  int r=mulib_socks_address(target,&a);
  if (!r) r=mulib_socks_udp_pack(&a,payload,n,scratch,cap,&used);
  if (r) return r;
  ssize_t written=send(fd,scratch,used,MSG_NOSIGNAL);
  if (written<0) return -errno;
  return (size_t)written==used ? (ssize_t)n : -EIO;
}

ssize_t mulib_proxy_udp_recv(int fd, mulib_socks5_address_t *src, uint8_t *buf, size_t cap)
{
  if (!src || !buf || !cap) return -EINVAL;
  ssize_t n=recv(fd,buf,cap,MSG_TRUNC);
  if (n<0) return -errno;
  if ((size_t)n>cap) return -EMSGSIZE;
  size_t offset;
  int r=mulib_socks_udp_parse(buf,(size_t)n,src,&offset);
  if (r) return r;
  memmove(buf,buf+offset,(size_t)n-offset);
  return n-(ssize_t)offset;
}
#endif
