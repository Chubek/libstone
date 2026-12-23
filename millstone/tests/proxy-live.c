#define _GNU_SOURCE
#define MULIB_IMPL_NETLINK
#define MULIB_IMPL_NETLINK_ATTR
#define MULIB_IMPL_RTNL
#define MULIB_IMPL_RTNL_ROUTE
#define MULIB_IMPL_RTNL_RULE
#define MULIB_IMPL_NFNETLINK
#define MULIB_IMPL_NFTABLES
#define MULIB_IMPL_NETFILTER_QUEUE
#define MULIB_IMPL_UIP_CHECKSUM
#define MULIB_IMPL_UIP_UDP
#define MULIB_IMPL_UIP_TCP
#define MULIB_IMPL_UIP_IPV4
#define MULIB_IMPL_ABSTUN
#define MULIB_IMPL_SOCKS5
#define MULIB_IMPL_DNS
#define MULIB_IMPL_DNSCLIENT
#define MULIB_IMPL_CONNTRACK
#define MULIB_IMPL_NETNS
#define MULIB_IMPL_PROXY_ENDPOINT
#define MULIB_IMPL_PROXY_IO
#define MULIB_IMPL_SOCKS
#define MULIB_IMPL_HTTP_PROXY
#define MULIB_IMPL_PROXY_POLICY
#define MULIB_IMPL_RELAY
#define MULIB_IMPL_PROXY
#define MULIB_IMPL_TPROXY
#define MULIB_IMPL_RTNETLINK
#define MULIB_IMPL_NFT
#define MULIB_IMPL_NFQUEUE
#define MULIB_IMPL_PACKET
#define MULIB_IMPL_IPSTACK
#define MULIB_IMPL_PROXY_DNS
#define MULIB_IMPL_PROXY_UDP
#include "mulib-proxy-udp.h"
#include "mulib-proxy.h"
#include "mulib-tproxy.h"
#include "mulib-proxy-dns.h"
#include "mulib-ipstack.h"
#include "mulib-nfqueue.h"
#include "mulib-nft.h"
#include "mulib-rtnetlink.h"
#include "mulib-conntrack.h"
#include "mulib-netns.h"
#define MULIB_IMPL_PROXY_SERVER
#include "mulib-proxy-server.h"
#define MULIB_IMPL_FILECTL
#define MULIB_IMPL_TUNTAP
#include "mulib-tuntap.h"
#define MULIB_IMPL_URLCANON
#define MULIB_IMPL_NETPOLICY
#include "mulib-netpolicy.h"
/* Use a disposable network namespace even when launched by hand. */
#include <sched.h>
#include <sys/ioctl.h>
#define CHECK(expr) do { int rc=(expr); if (rc) { fprintf(stderr,"%s failed (%d)\n",#expr,rc); return 1; } } while (0)
int main(void)
{
  if (unshare(CLONE_NEWNET)) { perror("unshare"); return 1; }
  int fd=socket(AF_INET,SOCK_DGRAM,0);
  struct ifreq lo={.ifr_name="lo"};
  if (fd<0 || ioctl(fd,SIOCGIFINDEX,&lo)) { perror("loopback"); return 1; }
  int index=lo.ifr_ifindex;
  lo.ifr_flags=IFF_UP;
  if (ioctl(fd,SIOCSIFFLAGS,&lo)) { perror("link up"); return 1; }
  CHECK(mulib_tproxy_enable(fd,AF_INET,1));
  CHECK(mulib_tproxy_mark(fd,72));
  CHECK(mulib_rtnetlink_proxy(AF_INET,71,71,1234,index,0,1));
  CHECK(mulib_rtnetlink_proxy(AF_INET,71,71,1234,index,1,1));
  for (int action=0;action<=2;++action) {
    char text[512];
    if (mulib_nft_script(text,sizeof text,action,71,443,15001,71,0)<0) return 1;
    CHECK(mulib_nft_apply(text,1));
    CHECK(mulib_nft_apply(text,0));
    if (mulib_nft_script(text,sizeof text,action,71,0,0,0,1)<0) return 1;
    CHECK(mulib_nft_apply(text,0));
  }
  CHECK(mulib_rtnetlink_proxy(AF_INET,71,71,1234,index,1,0));
  CHECK(mulib_rtnetlink_proxy(AF_INET,71,71,1234,index,0,0));
  mulib_netlink_socket_t q=MULIB_NETLINK_INIT;
  CHECK(mulib_netfilter_queue_bind(&q,71));
  CHECK(mulib_nfqueue_copy(&q,71,1500));
  CHECK(mulib_netlink_close(&q));
  mulib_tuntap_t tap=MULIB_TUNTAP_INIT;
  CHECK(mulib_tuntap_open(&tap,"",0,1500));
  CHECK(mulib_tuntap_close(&tap));
  close(fd);
  puts("PASS isolated Linux control plane");
  return 0;
}
