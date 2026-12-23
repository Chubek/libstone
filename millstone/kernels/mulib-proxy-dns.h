/** @file mulib-proxy-dns.h
 * @brief DNS over an established TCP tunnel for mulib-dnsclient.
 * Define MULIB_IMPL_PROXY_DNS once. See manual/proxy.md.
 */
#ifndef MULIB_PROXY_DNS_H
#define MULIB_PROXY_DNS_H
#include <stddef.h>
#include <stdint.h>
#include "mulib-dnsclient.h"
#include "mulib-proxy-io.h"
#ifdef __cplusplus
extern "C" {
#endif
int mulib_proxy_dns(void *ctx, const unsigned char *query, size_t n,
                    unsigned char *reply, size_t cap, size_t *used);
#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_PROXY_DNS) && !defined(MULIB_PROXY_DNS_IMPLEMENTED)
#define MULIB_PROXY_DNS_IMPLEMENTED
#include <errno.h>
#include <string.h>
int mulib_proxy_dns(void *ctx, const unsigned char *query, size_t n,
                    unsigned char *reply, size_t cap, size_t *used)
{
  if (!ctx || !query || n<12 || n>65535 || !reply || !used) return MULIB_DNS_INVALID;
  int fd=*(const int *)ctx;
  uint8_t h[2]={(uint8_t)(n>>8),(uint8_t)n};
  if (mulib_proxy_transfer(fd,h,2,1) || mulib_proxy_transfer(fd,(void *)query,n,1)
      || mulib_proxy_transfer(fd,h,2,0)) return MULIB_DNS_INVALID;
  size_t size=((size_t)h[0]<<8)|h[1];
  if (size>cap) return MULIB_DNS_LIMIT;
  if (size<12 || mulib_proxy_transfer(fd,reply,size,0)) return MULIB_DNS_INVALID;
  *used=size;
  return MULIB_DNS_OK;
}
#endif
