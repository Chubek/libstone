/** @file mulib-packet.h
 * @brief Verified IPv4 TCP and UDP decoding and UDP packet construction.
 * Define MULIB_IMPL_PACKET once. See manual/proxy.md.
 */
#ifndef MULIB_PACKET_H
#define MULIB_PACKET_H
#include <stddef.h>
#include <stdint.h>
#include "mulib-uip-ipv4.h"
#include "mulib-uip-tcp.h"
#include "mulib-uip-udp.h"
typedef struct {
  mulib_uip_ipv4_packet_t ip;
  union { mulib_uip_tcp_segment_t tcp; mulib_uip_udp_datagram_t udp; } l4;
} mulib_packet_view_t;
#ifdef __cplusplus
extern "C" {
#endif
int mulib_packet_parse(const void *buf, size_t n, mulib_packet_view_t *out);
int mulib_packet_udp(uint8_t *buf, size_t cap, const uint8_t src[4], const uint8_t dst[4],
                     uint16_t sport, uint16_t dport, const void *data, size_t n, size_t *used);
#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_PACKET) && !defined(MULIB_PACKET_IMPLEMENTED)
#define MULIB_PACKET_IMPLEMENTED
#include <errno.h>
#include <string.h>
int mulib_packet_parse(const void *buf, size_t n, mulib_packet_view_t *out)
{
  mulib_packet_view_t p={0};
  if (!out || !buf) return -EINVAL;
  int r=mulib_uip_ipv4_parse(buf,n,&p.ip);
  if (r) return r;
  if (p.ip.fragment & 0x3fff) return -ENOTSUP;
  if (p.ip.protocol==6)
    r=mulib_uip_tcp_parse(p.ip.src,p.ip.dst,p.ip.payload,p.ip.payload_length,&p.l4.tcp);
  else if (p.ip.protocol==17)
    r=mulib_uip_udp_parse(p.ip.src,p.ip.dst,p.ip.payload,p.ip.payload_length,&p.l4.udp);
  else return -EPROTONOSUPPORT;
  if (!r) *out=p;
  return r;
}

int mulib_packet_udp(uint8_t *buf, size_t cap, const uint8_t src[4], const uint8_t dst[4],
                     uint16_t sport, uint16_t dport, const void *data, size_t n, size_t *used)
{
  if (!buf || !used || !src || !dst || (!data && n)) return -EINVAL;
  if (cap<28 || n>65507 || n>cap-28) return -EMSGSIZE;
  size_t k;
  int r=mulib_uip_udp_pack(buf+20,cap-20,src,dst,sport,dport,data,n,&k);
  if (r) return r;
  uint8_t header[20]={0x45,0,(uint8_t)((28+n)>>8),(uint8_t)(28+n),0,0,0,0,64,17};
  memcpy(header+12,src,4);
  memcpy(header+16,dst,4);
  uint16_t sum=mulib_uip_checksum(header,20);
  header[10]=(uint8_t)(sum>>8);
  header[11]=(uint8_t)sum;
  memcpy(buf,header,sizeof header);
  *used=k+20;
  return 0;
}
#endif
