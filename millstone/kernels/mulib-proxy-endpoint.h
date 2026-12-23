/** @file mulib-proxy-endpoint.h
 * @brief Validated host and port representations for proxy protocols.
 * Define MULIB_IMPL_PROXY_ENDPOINT once. See manual/proxy.md.
 */
#ifndef MULIB_PROXY_ENDPOINT_H
#define MULIB_PROXY_ENDPOINT_H
#include <stddef.h>
#include <stdint.h>
typedef struct {
  char host[256];
  uint16_t port;
} mulib_proxy_endpoint_t;
#ifdef __cplusplus
extern "C" {
#endif
int mulib_proxy_endpoint(mulib_proxy_endpoint_t *out, const char *host, unsigned port);
int mulib_proxy_authority(const mulib_proxy_endpoint_t *ep, char *out, size_t cap);
#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_PROXY_ENDPOINT) && !defined(MULIB_PROXY_ENDPOINT_IMPLEMENTED)
#define MULIB_PROXY_ENDPOINT_IMPLEMENTED
#include <errno.h>
#include <string.h>
#include <arpa/inet.h>
#include <stdio.h>
int mulib_proxy_endpoint(mulib_proxy_endpoint_t *out, const char *host, unsigned port)
{
  uint8_t bytes[16];
  if (!out || !host || !*host || !port || port > 65535) return -EINVAL;
  size_t n = strnlen(host,256);
  if (n == 256) return -ENAMETOOLONG;
  if (strchr(host, ':')) {
    if (inet_pton(AF_INET6,host,bytes) != 1) return -EINVAL;
  } else if (strspn(host,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-_") != n)
    return -EINVAL;
  memmove(out->host,host,n+1);
  out->port = (uint16_t)port;
  return 0;
}

int mulib_proxy_authority(const mulib_proxy_endpoint_t *ep, char *out, size_t cap)
{
  mulib_proxy_endpoint_t tmp;
  if (!ep || !out || mulib_proxy_endpoint(&tmp,ep->host,ep->port)) return -EINVAL;
  int n = snprintf(out,cap,strchr(tmp.host,':') ? "[%s]:%u" : "%s:%u",
                   tmp.host,(unsigned)tmp.port);
  return n < 0 || (size_t)n >= cap ? -ENOSPC : n;
}
#endif
