/** @file mulib-tproxy.h
 * @brief Linux transparent socket options, REDIRECT and UDP original destinations.
 * Define MULIB_IMPL_TPROXY once. See manual/proxy.md.
 */
#ifndef MULIB_TPROXY_H
#define MULIB_TPROXY_H
#include <stddef.h>
#include <stdint.h>
#include <netinet/in.h>
#ifdef __cplusplus
extern "C" {
#endif
int mulib_tproxy_enable(int fd, int family, int udp);
int mulib_tproxy_mark(int fd, uint32_t mark);
int mulib_tproxy_destination(int fd, int redirect, struct sockaddr_storage *out);
ssize_t mulib_tproxy_recv(int fd, void *data, size_t cap,
                          struct sockaddr_storage *src, struct sockaddr_storage *dst);
#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_TPROXY) && !defined(MULIB_TPROXY_IMPLEMENTED)
#define MULIB_TPROXY_IMPLEMENTED
#include <errno.h>
#include <string.h>
#include <arpa/inet.h>
int mulib_tproxy_enable(int fd, int family, int udp)
{
  int one=1, v6=family==AF_INET6;
  if (!v6 && family!=AF_INET) return -EAFNOSUPPORT;
  int level=v6 ? IPPROTO_IPV6 : IPPROTO_IP;
  if (setsockopt(fd,level,v6 ? IPV6_TRANSPARENT : IP_TRANSPARENT,&one,sizeof one))
    return -errno;
  if (udp && setsockopt(fd,level,v6 ? IPV6_RECVORIGDSTADDR : IP_RECVORIGDSTADDR,
                        &one,sizeof one)) return -errno;
  return 0;
}

int mulib_tproxy_mark(int fd, uint32_t mark)
{
  return setsockopt(fd,SOL_SOCKET,SO_MARK,&mark,sizeof mark) ? -errno : 0;
}

int mulib_tproxy_destination(int fd, int redirect, struct sockaddr_storage *out)
{
  socklen_t len=sizeof *out;
  if (!out) return -EINVAL;
  if (getsockname(fd,(struct sockaddr *)out,&len)) return -errno;
  if (out->ss_family!=AF_INET && out->ss_family!=AF_INET6) return -EAFNOSUPPORT;
  int level=out->ss_family==AF_INET ? IPPROTO_IP : IPPROTO_IPV6;
  /* Linux SO_ORIGINAL_DST and IP6T_SO_ORIGINAL_DST both use option 80. */
  if (redirect && getsockopt(fd,level,80,out,&len)) return -errno;
  return 0;
}

ssize_t mulib_tproxy_recv(int fd, void *data, size_t cap,
                          struct sockaddr_storage *src, struct sockaddr_storage *dst)
{
  union { struct cmsghdr align; unsigned char bytes[512]; } control;
  if (!src || !dst || !data || !cap) return -EINVAL;
  struct iovec vec={data,cap};
  struct msghdr m={0};
  m.msg_name=src;
  m.msg_namelen=sizeof *src;
  m.msg_control=control.bytes;
  m.msg_controllen=sizeof control.bytes;
  m.msg_iov=&vec;
  m.msg_iovlen=1;
  ssize_t n=recvmsg(fd,&m,0);
  if (n<0) return -errno;
  if (m.msg_flags & (MSG_TRUNC|MSG_CTRUNC)) return -EMSGSIZE;
  for (struct cmsghdr *c=CMSG_FIRSTHDR(&m);c;c=CMSG_NXTHDR(&m,c)) {
    size_t size;
    if (c->cmsg_level==IPPROTO_IP && c->cmsg_type==IP_ORIGDSTADDR)
      size=sizeof(struct sockaddr_in);
    else if (c->cmsg_level==IPPROTO_IPV6 && c->cmsg_type==IPV6_ORIGDSTADDR)
      size=sizeof(struct sockaddr_in6);
    else continue;
    if (c->cmsg_len<CMSG_LEN(size)) return -EBADMSG;
    memcpy(dst,CMSG_DATA(c),size);
    return n;
  }
  return -ENOMSG;
}
#endif
