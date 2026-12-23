/** @file mulib-rtnetlink.h
 * @brief Policy routing for marked transparent proxy packets.
 * Define MULIB_IMPL_RTNETLINK once. See manual/proxy.md.
 */
#ifndef MULIB_RTNETLINK_H
#define MULIB_RTNETLINK_H
#include <stddef.h>
#include <stdint.h>
#include "mulib-rtnl-route.h"
#include "mulib-rtnl-rule.h"
#include "mulib-netlink-attr.h"
#ifdef __cplusplus
extern "C" {
#endif
int mulib_rtnetlink_proxy(int family, uint32_t table, uint32_t mark,
                          uint32_t priority, uint32_t loopback, int rule, int add);
#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_RTNETLINK) && !defined(MULIB_RTNETLINK_IMPLEMENTED)
#define MULIB_RTNETLINK_IMPLEMENTED
#include <errno.h>
#include <string.h>
#include <linux/fib_rules.h>
#include <linux/rtnetlink.h>
#include <netinet/in.h>
int mulib_rtnetlink_proxy(int family, uint32_t table, uint32_t mark,
                          uint32_t priority, uint32_t loopback, int rule, int add)
{
  if ((family!=AF_INET && family!=AF_INET6) || !table || table>=253 ||
      !mark || !priority || !loopback) return -EINVAL;
  uint8_t attrs[64];
  size_t used=0;
  unsigned flags=NLM_F_ACK | (add ? NLM_F_CREATE|NLM_F_EXCL : 0);
  if (rule) {
    struct fib_rule_hdr h={0};
    h.family=family;
    h.table=table;
    h.action=FR_ACT_TO_TBL;
    int r=mulib_netlink_attr_append(attrs,sizeof attrs,&used,FRA_FWMARK,&mark,4);
    if (!r) r=mulib_netlink_attr_append(attrs,sizeof attrs,&used,FRA_PRIORITY,&priority,4);
    if (r) return r;
    return mulib_rtnl_request(add ? RTM_NEWRULE : RTM_DELRULE,flags,
                              &h,sizeof h,attrs,used,NULL,NULL);
  }
  struct rtmsg h={0};
  h.rtm_family=family;
  h.rtm_table=table;
  h.rtm_protocol=RTPROT_STATIC;
  h.rtm_type=RTN_LOCAL;
  h.rtm_scope=RT_SCOPE_HOST;
  int r=mulib_netlink_attr_append(attrs,sizeof attrs,&used,RTA_OIF,&loopback,4);
  if (r) return r;
  return mulib_rtnl_request(add ? RTM_NEWROUTE : RTM_DELROUTE,flags,
                            &h,sizeof h,attrs,used,NULL,NULL);
}
#endif
