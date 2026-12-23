/** @file mulib-proxy-server.h
 * @brief Single-session SOCKS5 CONNECT server with mandatory address policy.
 * Define MULIB_IMPL_PROXY_SERVER once. See manual/proxy.md.
 */
#ifndef MULIB_PROXY_SERVER_H
#define MULIB_PROXY_SERVER_H
#include <stddef.h>
#include <stdint.h>
#include "mulib-proxy.h"
#ifdef __cplusplus
extern "C" {
#endif
int mulib_proxy_serve_socks5(int client, const mulib_proxy_rule_t *rules,
                             size_t count, unsigned timeout_ms, int idle_ms);
#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_PROXY_SERVER) && !defined(MULIB_PROXY_SERVER_IMPLEMENTED)
#define MULIB_PROXY_SERVER_IMPLEMENTED
#include <errno.h>
#include <string.h>
#include <arpa/inet.h>
#include <unistd.h>
int mulib_proxy_serve_socks5(int client, const mulib_proxy_rule_t *rules,
                             size_t count, unsigned timeout_ms, int idle_ms)
{
  if (!rules || !count || client<0) return -EINVAL;
  uint8_t b[272], response[10]={5,0,0,1};
  size_t used;
  int r=mulib_proxy_transfer(client,b,2,0);
  if (r) return r;
  if (b[0]!=5 || !b[1]) return -EPROTO;
  size_t len=b[1];
  if ((r=mulib_proxy_transfer(client,b+2,len,0))) return r;
  const uint8_t method=0;
  if (mulib_socks5_negotiate(b,len+2,&method,1,response,&used)!=1) return -EPROTO;
  if ((r=mulib_proxy_transfer(client,response,2,1))) return r;
  if (response[1]) return -EACCES;
  unsigned cmd=0;
  mulib_socks5_address_t a;
  for (len=1;len<=sizeof b;len++) {
    if ((r=mulib_proxy_transfer(client,b+len-1,1,0))) return r;
    r=mulib_socks5_decode(b,len,0,&cmd,&a,&used);
    if (r) break;
  }
  if (r!=1) return -EPROTO;
  int remote=-ENOTSUP;
  if (cmd==1) {
    char host[256];
    if (a.type==3) {
      memcpy(host,a.host,a.length);
      host[a.length]=0;
    } else if (!inet_ntop(a.type==1 ? AF_INET : AF_INET6,a.host,host,sizeof host))
      return -errno;
    mulib_proxy_endpoint_t dst;
    remote=mulib_proxy_endpoint(&dst,host,a.port);
    if (!remote) remote=mulib_proxy_open(MULIB_PROXY_DIRECT,NULL,&dst,rules,count,timeout_ms);
  }
  if (remote<0) {
    response[1]=cmd!=1 ? 7 : remote==-EACCES ? 2 : 5;
    r=mulib_proxy_transfer(client,response,sizeof response,1);
    return r ? r : remote;
  }
  struct sockaddr_storage ss;
  socklen_t slen=sizeof ss;
  if (getsockname(remote,(struct sockaddr *)&ss,&slen)) r=-errno;
  else {
    if (ss.ss_family==AF_INET) {
      const struct sockaddr_in *v=(const struct sockaddr_in *)&ss;
      a.type=1;
      a.length=4;
      a.port=ntohs(v->sin_port);
      memcpy(a.host,&v->sin_addr,4);
    } else {
      const struct sockaddr_in6 *v=(const struct sockaddr_in6 *)&ss;
      a.type=4;
      a.length=16;
      a.port=ntohs(v->sin6_port);
      memcpy(a.host,&v->sin6_addr,16);
    }
    r=mulib_socks5_encode(0,1,&a,b,sizeof b,&used)
        ? mulib_proxy_transfer(client,b,used,1) : -EPROTO;
    if (!r) r=mulib_relay_run(client,remote,idle_ms);
  }
  close(remote);
  return r;
}
#endif
