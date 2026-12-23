/** @file mulib-ipstack.h
 * @brief Deliver TUN packets to a userspace transport and emit IPv4 UDP replies.
 * Define MULIB_IMPL_IPSTACK once. See manual/proxy.md.
 */
#ifndef MULIB_IPSTACK_H
#define MULIB_IPSTACK_H
#include <stddef.h>
#include <stdint.h>
#include "mulib-abstun.h"
#include "mulib-packet.h"
typedef int (*mulib_ipstack_input_fn)(const mulib_packet_view_t *, void *);
#ifdef __cplusplus
extern "C" {
#endif
int mulib_ipstack_once(const mulib_abstun_t *tun, void *buf, size_t cap,
                       mulib_ipstack_input_fn input, void *ctx);
int mulib_ipstack_reply(const mulib_abstun_t *tun, const mulib_packet_view_t *req,
                        const void *payload, size_t n, uint8_t *scratch, size_t cap);
#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_IPSTACK) && !defined(MULIB_IPSTACK_IMPLEMENTED)
#define MULIB_IPSTACK_IMPLEMENTED
#include <errno.h>
#include <string.h>
int mulib_ipstack_once(const mulib_abstun_t *tun, void *buf, size_t cap,
                       mulib_ipstack_input_fn input, void *ctx)
{
  if (!input) return -EINVAL;
  size_t n=0;
  int r=mulib_abstun_receive(tun,buf,cap,&n);
  if (r) return r;
  mulib_packet_view_t packet;
  r=mulib_packet_parse(buf,n,&packet);
  return r ? r : input(&packet,ctx);
}

int mulib_ipstack_reply(const mulib_abstun_t *tun, const mulib_packet_view_t *req,
                        const void *payload, size_t n, uint8_t *scratch, size_t cap)
{
  size_t used;
  if (!req || req->ip.protocol!=17) return -EINVAL;
  int r=mulib_packet_udp(scratch,cap,req->ip.dst,req->ip.src,req->l4.udp.dst_port,
                         req->l4.udp.src_port,payload,n,&used);
  return r ? r : mulib_abstun_send(tun,scratch,used);
}
#endif
