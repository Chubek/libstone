/** @file mulib-proxy-io.h
 * @brief Exact blocking transfers for short handshake frames.
 * Define MULIB_IMPL_PROXY_IO once. See manual/proxy.md.
 */
#ifndef MULIB_PROXY_IO_H
#define MULIB_PROXY_IO_H
#include <stddef.h>
#include <stdint.h>
#include <sys/socket.h>
#ifdef __cplusplus
extern "C" {
#endif
int mulib_proxy_transfer(int fd, void *data, size_t n, int writing);
#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_PROXY_IO) && !defined(MULIB_PROXY_IO_IMPLEMENTED)
#define MULIB_PROXY_IO_IMPLEMENTED
#include <errno.h>
#include <string.h>
int mulib_proxy_transfer(int fd, void *data, size_t n, int writing)
{
  unsigned char *p = data;
  if (!p && n) return -EINVAL;
  while (n) {
    ssize_t k = writing ? send(fd,p,n,MSG_NOSIGNAL) : recv(fd,p,n,0);
    if (k < 0 && errno == EINTR) continue;
    if (k <= 0) return k ? -errno : -ECONNRESET;
    p += k;
    n -= (size_t)k;
  }
  return 0;
}
#endif
