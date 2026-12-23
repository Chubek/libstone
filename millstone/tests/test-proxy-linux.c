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
#include <assert.h>

static void protocols(void)
{
  int f[2];
  mulib_proxy_endpoint_t ep;
  char authority[32];
  assert(!mulib_proxy_endpoint(&ep,"::1",443));
  assert(mulib_proxy_authority(&ep,authority,sizeof authority)==9);
  assert(!strcmp(authority,"[::1]:443"));
  assert(mulib_proxy_endpoint(&ep,"a\r\nb",80)<0);
  assert(!mulib_proxy_endpoint(&ep,"example.test",443));
  assert(!socketpair(AF_UNIX,SOCK_STREAM,0,f));
  char reply[]="HTTP/1.1 200 OK\r\nX-Test: yes\r\n\r\n!";
  assert(!mulib_proxy_transfer(f[1],reply,sizeof reply-1,1));
  assert(!mulib_http_proxy_connect(f[0],&ep));
  char c, line[128]={0};
  assert(read(f[0],&c,1)==1 && c=='!');
  assert(read(f[1],line,sizeof line)>0);
  assert(!strcmp(line,"CONNECT example.test:443 HTTP/1.1\r\nHost: example.test:443\r\n\r\n"));
  char denied[]="HTTP/1.1 403 Forbidden\r\n\r\n";
  assert(!mulib_proxy_transfer(f[1],denied,sizeof denied-1,1));
  assert(mulib_http_proxy_connect(f[0],&ep)==-ECONNREFUSED);
  close(f[0]);
  close(f[1]);
  assert(!socketpair(AF_UNIX,SOCK_STREAM,0,f));
  uint8_t ok[8]={0,90}, buf[512];
  assert(write(f[1],ok,8)==8);
  assert(!mulib_socks_connect(f[0],&ep,4));
  assert(read(f[1],buf,sizeof buf)==22 && buf[7]==1 && !strcmp((char *)buf+9,ep.host));
  mulib_socks5_address_t a;
  size_t n,k;
  assert(!mulib_socks_address(&ep,&a));
  assert(!mulib_socks_udp_pack(&a,"hi",2,buf,sizeof buf,&n));
  assert(!mulib_socks_udp_parse(buf,n,&a,&k) && n==k+2 && a.port==443);
  buf[2]=1;
  assert(mulib_socks_udp_parse(buf,n,&a,&k)==-ENOTSUP);
  uint8_t q[256], ans[256];
  assert(mulib_dnsclient_query("example.test",12,1,22,1,q,sizeof q,&n)==MULIB_DNS_OK);
  buf[0]=0;
  buf[1]=(uint8_t)n;
  memcpy(buf+2,q,n);
  buf[4]|=128;
  assert(write(f[1],buf,n+2)==(ssize_t)n+2);
  mulib_dns_message_t msg;
  assert(mulib_dnsclient_exchange(mulib_proxy_dns,&f[0],q,n,ans,sizeof ans,&k,&msg)==MULIB_DNS_OK);
  close(f[0]);
  close(f[1]);
}

static void session(void)
{
  int l=socket(AF_INET,SOCK_STREAM,0), f[2];
  struct sockaddr_in a={.sin_family=AF_INET,.sin_addr.s_addr=htonl(INADDR_LOOPBACK)};
  socklen_t len=sizeof a;
  assert(l>=0 && !bind(l,(void *)&a,len) && !listen(l,1));
  assert(!getsockname(l,(void *)&a,&len));
  unsigned port=ntohs(a.sin_port);
  mulib_proxy_rule_t rules[2];
  assert(!mulib_proxy_rule(rules,"127.0.0.128",25,0,65535,0));
  assert(!mulib_proxy_rule(rules+1,"127.0.0.0",25,port,port,1));
  assert(mulib_proxy_allowed(rules,2,(void *)&a));
  assert(!mulib_proxy_allowed(rules,1,(void *)&a));
  mulib_proxy_endpoint_t dst;
  assert(!mulib_proxy_endpoint(&dst,"127.0.0.1",port));
  assert(mulib_proxy_open(MULIB_PROXY_DIRECT,NULL,&dst,rules,1,500)==-EACCES);
  assert(!socketpair(AF_UNIX,SOCK_STREAM,0,f));
  pid_t child=fork();
  assert(child>=0);
  if (!child) {
    close(f[0]);
    close(l);
    int rc=mulib_proxy_serve_socks5(f[1],rules,2,2000,3000);
    close(f[1]);
    _exit(rc!=0);
  }
  close(f[1]);
  assert(!mulib_socks_connect(f[0],&dst,5));
  int up=accept(l,NULL,NULL);
  assert(up>=0);
  char data[65536], copy[65536];
  for (size_t i=0;i<sizeof data;i++) data[i]=(char)i;
  assert(!mulib_proxy_transfer(f[0],data,sizeof data,1));
  assert(!shutdown(f[0],SHUT_WR));
  assert(!mulib_proxy_transfer(up,copy,sizeof copy,0));
  assert(!memcmp(copy,data,sizeof data) && !read(up,copy,1));
  assert(write(up,"yes",3)==3 && !shutdown(up,SHUT_WR));
  assert(!mulib_proxy_transfer(f[0],copy,3,0) && !memcmp(copy,"yes",3));
  assert(!read(f[0],copy,1));
  int status;
  assert(waitpid(child,&status,0)==child && WIFEXITED(status) && !WEXITSTATUS(status));
  close(up);
  close(l);
  close(f[0]);
}

static int receive_packet(void *ctx, void *b, size_t cap, size_t *n)
{
  uint8_t src[]={10,1,2,3}, dst[]={10,1,2,4};
  (void)ctx;
  return mulib_packet_udp(b,cap,src,dst,42,53,"ok",2,n);
}

static int send_packet(void *ctx, const void *buf, size_t n)
{
  mulib_packet_view_t p;
  (void)ctx;
  assert(!mulib_packet_parse(buf,n,&p));
  assert(p.l4.udp.src_port==53 && p.l4.udp.dst_port==42 && p.ip.src[3]==4);
  return 0;
}

static int handle(const mulib_packet_view_t *p, void *ctx)
{
  uint8_t scratch[256];
  return mulib_ipstack_reply(ctx,p,p->l4.udp.payload,p->l4.udp.length,scratch,sizeof scratch);
}

static void packets(void)
{
  mulib_abstun_t tun={NULL,256,receive_packet,send_packet};
  uint8_t b[256];
  assert(!mulib_ipstack_once(&tun,b,sizeof b,handle,&tun));
  mulib_packet_view_t p;
  b[29]^=1;
  assert(mulib_packet_parse(b,30,&p)<0);
  assert(mulib_packet_parse(b,19,&p)<0);
  struct nlmsghdr h={.nlmsg_type=(NFNL_SUBSYS_QUEUE<<8)|NFQNL_MSG_PACKET};
  struct nfgenmsg g={.res_id=htons(123)};
  struct nfqnl_msg_packet_hdr hdr={.packet_id=htonl(42)};
  size_t used=NLMSG_LENGTH(sizeof g);
  memcpy(b+NLMSG_HDRLEN,&g,sizeof g);
  assert(!mulib_netlink_attr_append(b,sizeof b,&used,NFQA_PACKET_HDR,&hdr,sizeof hdr));
  assert(!mulib_netlink_attr_append(b,sizeof b,&used,NFQA_PAYLOAD,"ok",2));
  h.nlmsg_len=used;
  memcpy(b,&h,sizeof h);
  mulib_nfqueue_packet_t q;
  assert(!mulib_nfqueue_parse(b,used,&q) && q.id==42 && q.queue==123 && q.size==2);
  assert(mulib_nfqueue_parse(b,used-1,&q)<0);
  char script[512];
  assert(mulib_nft_script(script,sizeof script,MULIB_NFT_TPROXY,1,80,9000,42,0)>0);
  assert(strstr(script,"udp dport 80 tproxy to :9000 meta mark set 42"));
  assert(mulib_nft_script(script,3,MULIB_NFT_QUEUE,1,80,42,0,0)==-ENOSPC);
  assert(mulib_rtnetlink_proxy(AF_INET,0,1,1,1,1,1)==-EINVAL);
}

static void udp(void)
{
  int pair[2];
  assert(!socketpair(AF_UNIX,SOCK_STREAM,0,pair));
  uint8_t answer[]={5,0,5,0,0,1,127,0,0,1,4,56};
  assert(write(pair[1],answer,sizeof answer)==(ssize_t)sizeof answer);
  mulib_socks5_address_t relay;
  assert(!mulib_socks_associate(pair[0],&relay) && relay.port==1080);
  uint8_t request[13];
  assert(!mulib_proxy_transfer(pair[1],request,13,0) && request[4]==3);
  close(pair[0]);
  close(pair[1]);
  assert(!socketpair(AF_UNIX,SOCK_DGRAM,0,pair));
  mulib_proxy_endpoint_t ep;
  assert(!mulib_proxy_endpoint(&ep,"::1",53));
  uint8_t b[128];
  mulib_socks5_address_t peer;
  assert(mulib_proxy_udp_send(pair[0],&ep,"abc",3,b,sizeof b)==3);
  assert(mulib_proxy_udp_recv(pair[1],&peer,b,sizeof b)==3);
  assert(peer.type==4 && peer.port==53 && !memcmp(b,"abc",3));
  close(pair[0]);
  close(pair[1]);
  int fd=socket(AF_INET,SOCK_DGRAM,0), one=1;
  struct sockaddr_in a={.sin_family=AF_INET,.sin_addr.s_addr=htonl(INADDR_LOOPBACK)};
  assert(fd>=0 && !setsockopt(fd,IPPROTO_IP,IP_RECVORIGDSTADDR,&one,sizeof one));
  assert(!bind(fd,(void *)&a,sizeof a));
  struct sockaddr_storage src,dst;
  assert(!mulib_tproxy_destination(fd,0,&dst));
  memcpy(&a,&dst,sizeof a);
  assert(sendto(fd,"X",1,0,(void *)&a,sizeof a)==1);
  char x;
  assert(mulib_tproxy_recv(fd,&x,1,&src,&dst)==1 && x=='X');
  assert(((struct sockaddr_in *)&dst)->sin_port==a.sin_port);
  close(fd);
}

int main(void)
{
  alarm(15);
  protocols();
  session();
  packets();
  udp();
  puts("PASS proxy protocols, policy, relay, DNS, TUN, NFQUEUE and UDP");
  return 0;
}
