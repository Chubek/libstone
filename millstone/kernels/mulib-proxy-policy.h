/** @file mulib-proxy-policy.h
 * @brief First-match IPv4 and IPv6 CIDR and port filtering.
 * Define MULIB_IMPL_PROXY_POLICY once. See manual/proxy.md.
 */
#ifndef MULIB_PROXY_POLICY_H
#define MULIB_PROXY_POLICY_H
#include <stddef.h>
#include <stdint.h>
#include <netinet/in.h>
typedef struct {
  int family;
  uint8_t addr[16];
  unsigned bits;
  uint16_t low, high;
  int allow;
} mulib_proxy_rule_t;
#ifdef __cplusplus
extern "C" {
#endif
int mulib_proxy_rule(mulib_proxy_rule_t *out, const char *ip, unsigned bits,
                     unsigned low, unsigned high, int allow);
int mulib_proxy_allowed(const mulib_proxy_rule_t *rules, size_t count,
                        const struct sockaddr *sa);
#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_PROXY_POLICY) && !defined(MULIB_PROXY_POLICY_IMPLEMENTED)
#define MULIB_PROXY_POLICY_IMPLEMENTED
#include <errno.h>
#include <string.h>
#include <arpa/inet.h>
int mulib_proxy_rule(mulib_proxy_rule_t *out, const char *ip, unsigned bits,
                     unsigned low, unsigned high, int allow)
{
  mulib_proxy_rule_t t = {0};
  if (!out || !ip || low>high || high>65535) return -EINVAL;
  t.family = strchr(ip,':') ? AF_INET6 : AF_INET;
  if (bits>(t.family==AF_INET ? 32u : 128u) || inet_pton(t.family,ip,t.addr)!=1)
    return -EINVAL;
  t.bits=bits;
  t.low=low;
  t.high=high;
  t.allow=!!allow;
  *out=t;
  return 0;
}

int mulib_proxy_allowed(const mulib_proxy_rule_t *rules, size_t count,
                        const struct sockaddr *sa)
{
  if (!sa || !rules) return 0;
  const uint8_t *ip;
  uint16_t port;
  if (sa->sa_family==AF_INET) {
    const struct sockaddr_in *v=(const struct sockaddr_in *)sa;
    ip=(const uint8_t *)&v->sin_addr;
    port=ntohs(v->sin_port);
  } else if (sa->sa_family==AF_INET6) {
    const struct sockaddr_in6 *v=(const struct sockaddr_in6 *)sa;
    if (IN6_IS_ADDR_V4MAPPED(&v->sin6_addr)) return 0;
    ip=v->sin6_addr.s6_addr;
    port=ntohs(v->sin6_port);
  } else return 0;
  for (size_t i=0;i<count;i++) {
    const mulib_proxy_rule_t *r=rules+i;
    if (r->family!=sa->sa_family || port<r->low || port>r->high) continue;
    if (r->bits>(sa->sa_family==AF_INET ? 32u : 128u)) return 0;
    unsigned n=r->bits/8, rem=r->bits%8;
    if (!memcmp(ip,r->addr,n) && (!rem || !((ip[n]^r->addr[n])>>(8-rem))))
      return r->allow==1;
  }
  return 0;
}
#endif
