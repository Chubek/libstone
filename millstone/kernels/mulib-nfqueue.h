/** @file mulib-nfqueue.h
 * @brief Decode queue notifications and send copy settings and verdicts.
 * Define MULIB_IMPL_NFQUEUE once. See manual/proxy.md.
 */
#ifndef MULIB_NFQUEUE_H
#define MULIB_NFQUEUE_H
#include <stddef.h>
#include <stdint.h>
#include "mulib-netfilter-queue.h"
typedef struct {
  uint16_t queue;
  uint32_t id;
  const uint8_t *payload;
  size_t size;
  int has_id;
} mulib_nfqueue_packet_t;
#ifdef __cplusplus
extern "C" {
#endif
int mulib_nfqueue_parse(const void *data, size_t n, mulib_nfqueue_packet_t *out);
int mulib_nfqueue_copy(mulib_netlink_socket_t *s, uint16_t queue, uint32_t bytes);
int mulib_nfqueue_verdict(mulib_netlink_socket_t *s, const mulib_nfqueue_packet_t *p,
                          int accept);
#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_NFQUEUE) && !defined(MULIB_NFQUEUE_IMPLEMENTED)
#define MULIB_NFQUEUE_IMPLEMENTED
#include <errno.h>
#include <string.h>
#include <arpa/inet.h>
#include <linux/netfilter/nfnetlink.h>
#include <linux/netfilter/nfnetlink_queue.h>
#include <linux/netlink.h>
static int mulib_nfq_field_(const mulib_netlink_attr_t *a, void *ctx)
{
  mulib_nfqueue_packet_t *p=ctx;
  if (a->type==NFQA_PACKET_HDR) {
    if (p->has_id || a->length<sizeof(struct nfqnl_msg_packet_hdr)) return -EBADMSG;
    memcpy(&p->id,a->value,4);
    p->id=ntohl(p->id);
    p->has_id=1;
  } else if (a->type==NFQA_PAYLOAD) {
    if (p->payload) return -EBADMSG;
    p->payload=a->value;
    p->size=a->length;
  }
  return 0;
}

int mulib_nfqueue_parse(const void *data, size_t n, mulib_nfqueue_packet_t *out)
{
  struct nlmsghdr h;
  struct nfgenmsg g;
  size_t base=NLMSG_LENGTH(sizeof g);
  if (!data || !out || n<base) return -EINVAL;
  memcpy(&h,data,sizeof h);
  if (h.nlmsg_len<base || h.nlmsg_len>n ||
      h.nlmsg_type!=((NFNL_SUBSYS_QUEUE<<8)|NFQNL_MSG_PACKET)) return -EBADMSG;
  memcpy(&g,(const uint8_t *)data+NLMSG_HDRLEN,sizeof g);
  mulib_nfqueue_packet_t p={0};
  p.queue=ntohs(g.res_id);
  int r=mulib_netlink_attr_foreach((const uint8_t *)data+base,h.nlmsg_len-base,
                                    mulib_nfq_field_,&p);
  if (r || !p.has_id) return -EBADMSG;
  *out=p;
  return 0;
}

static int mulib_nfq_send_(mulib_netlink_socket_t *s, uint16_t queue, int config,
                           const void *value, size_t n)
{
  struct { struct nlmsghdr h; struct nfgenmsg g; uint8_t attrs[32]; } req={0};
  size_t len=0;
  int r=mulib_netlink_attr_append(req.attrs,sizeof req.attrs,&len,
      config ? NFQA_CFG_PARAMS : NFQA_VERDICT_HDR,value,n);
  if (r) return r;
  req.h.nlmsg_type=(NFNL_SUBSYS_QUEUE<<8)|(config ? NFQNL_MSG_CONFIG : NFQNL_MSG_VERDICT);
  req.h.nlmsg_flags=NLM_F_REQUEST|(config ? NLM_F_ACK : 0);
  req.h.nlmsg_len=NLMSG_LENGTH(sizeof req.g)+len;
  req.g.res_id=htons(queue);
  if (config) return mulib_netlink_transact(s,&req,req.h.nlmsg_len,NULL,NULL);
  return mulib_netlink_send(s,&req,req.h.nlmsg_len);
}

int mulib_nfqueue_copy(mulib_netlink_socket_t *s, uint16_t queue, uint32_t bytes)
{
  if (!s || !bytes || bytes>65531) return -EINVAL;
  struct nfqnl_msg_config_params params={htonl(bytes),NFQNL_COPY_PACKET};
  return mulib_nfq_send_(s,queue,1,&params,sizeof params);
}

int mulib_nfqueue_verdict(mulib_netlink_socket_t *s, const mulib_nfqueue_packet_t *p,
                          int accept)
{
  if (!s || !p || !p->has_id || (accept!=0 && accept!=1)) return -EINVAL;
  struct nfqnl_msg_verdict_hdr v={htonl(accept),htonl(p->id)};
  return mulib_nfq_send_(s,p->queue,0,&v,sizeof v);
}
#endif
