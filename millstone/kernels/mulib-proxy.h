/** @file mulib-proxy.h
 * @brief Direct and upstream TCP sessions with optional transport address policy.
 * Define MULIB_IMPL_PROXY once. See manual/proxy.md.
 */
#ifndef MULIB_PROXY_H
#define MULIB_PROXY_H
#include <stddef.h>
#include <stdint.h>
#include "mulib-http-proxy.h"
#include "mulib-socks.h"
#include "mulib-proxy-policy.h"
#include "mulib-relay.h"
enum mulib_proxy_mode { MULIB_PROXY_DIRECT, MULIB_PROXY_HTTP, MULIB_PROXY_SOCKS4, MULIB_PROXY_SOCKS5 };
#ifdef __cplusplus
extern "C" {
#endif
int mulib_proxy_open(enum mulib_proxy_mode mode, const mulib_proxy_endpoint_t *upstream,
                     const mulib_proxy_endpoint_t *target, const mulib_proxy_rule_t *rules,
                     size_t count, unsigned timeout_ms);
#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_PROXY) && !defined(MULIB_PROXY_IMPLEMENTED)
#define MULIB_PROXY_IMPLEMENTED
#include <errno.h>
#include <string.h>
#include <netdb.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/time.h>
int mulib_proxy_open(enum mulib_proxy_mode mode, const mulib_proxy_endpoint_t *upstream,
                     const mulib_proxy_endpoint_t *target, const mulib_proxy_rule_t *rules,
                     size_t count, unsigned timeout_ms)
{
  mulib_proxy_endpoint_t dest, peer;
  const mulib_proxy_endpoint_t *p=mode==MULIB_PROXY_DIRECT ? target : upstream;
  if (!p || !target || (count && !rules) || (unsigned)mode>MULIB_PROXY_SOCKS5
      || mulib_proxy_endpoint(&dest,target->host,target->port)
      || mulib_proxy_endpoint(&peer,p->host,p->port)) return -EINVAL;
  char port[6];
  snprintf(port,sizeof port,"%u",(unsigned)peer.port);
  struct addrinfo hints={0}, *list=NULL;
  hints.ai_socktype=SOCK_STREAM;
  if (getaddrinfo(peer.host,port,&hints,&list)) return -EHOSTUNREACH;
  int result=-EACCES;
  for (struct addrinfo *ai=list; ai; ai=ai->ai_next) {
    if (rules && !mulib_proxy_allowed(rules,count,ai->ai_addr)) continue;
    int fd=socket(ai->ai_family,SOCK_STREAM|SOCK_CLOEXEC,0);
    if (fd<0) { result=-errno; continue; }
    struct timeval t={timeout_ms/1000,(timeout_ms%1000)*1000};
    if (setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&t,sizeof t)
        || setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&t,sizeof t)
        || connect(fd,ai->ai_addr,ai->ai_addrlen)) result=-errno;
    else {
      result=0;
      if (mode==MULIB_PROXY_HTTP) result=mulib_http_proxy_connect(fd,&dest);
      if (mode==MULIB_PROXY_SOCKS4 || mode==MULIB_PROXY_SOCKS5)
        result=mulib_socks_connect(fd,&dest,mode==MULIB_PROXY_SOCKS4 ? 4 : 5);
      if (!result) { result=fd; break; }
    }
    close(fd);
  }
  freeaddrinfo(list);
  return result;
}
#endif
