/** @file mulib-net-udp.h
 * @brief Owning nonblocking dual-family UDP sockets with truncation-safe datagrams.
 * Define MULIB_IMPL_NET_UDP in exactly one C translation unit.
 * See manual/remotecc-kernels.md for contracts and composition.
 */
#ifndef MULIB_NET_UDP_H
#define MULIB_NET_UDP_H
#include <stddef.h>
#include <stdint.h>
#include <sys/socket.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_net_udp { int fd; } mulib_net_udp;
#define MULIB_NET_UDP_INIT {-1}
typedef struct mulib_net_udp_address { struct sockaddr_storage storage; socklen_t length; } mulib_net_udp_address;
int mulib_net_udp_address_parse(mulib_net_udp_address *,const char *ip,uint16_t port);
int mulib_net_udp_open(mulib_net_udp *,const mulib_net_udp_address *bind_address,int broadcast);
int mulib_net_udp_local(const mulib_net_udp *,mulib_net_udp_address *);
int mulib_net_udp_send(const mulib_net_udp *,const mulib_net_udp_address *,const void *,size_t);
int mulib_net_udp_receive(const mulib_net_udp *,mulib_net_udp_address *,void *,size_t,size_t *);
void mulib_net_udp_close(mulib_net_udp *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_NET_UDP) && !defined(MULIB_NET_UDP_IMPLEMENTED)
#define MULIB_NET_UDP_IMPLEMENTED
#include <errno.h>
#include <string.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <unistd.h>
static int mulib_net_udp_valid_(const mulib_net_udp_address *a) {
    return a&&((a->storage.ss_family==AF_INET&&a->length==sizeof(struct sockaddr_in))||(a->storage.ss_family==AF_INET6&&a->length==sizeof(struct sockaddr_in6)));
}
int mulib_net_udp_address_parse(mulib_net_udp_address *out,const char *ip,uint16_t port){
    if(!out||!ip)return -EINVAL;
    mulib_net_udp_address a;memset(&a,0,sizeof a);
    struct sockaddr_in v4;memset(&v4,0,sizeof v4);
    struct sockaddr_in6 v6;memset(&v6,0,sizeof v6);
    if(inet_pton(AF_INET,ip,&v4.sin_addr)==1){v4.sin_family=AF_INET;v4.sin_port=htons(port);memcpy(&a.storage,&v4,sizeof v4);a.length=sizeof v4;}
    else if(inet_pton(AF_INET6,ip,&v6.sin6_addr)==1){v6.sin6_family=AF_INET6;v6.sin6_port=htons(port);memcpy(&a.storage,&v6,sizeof v6);a.length=sizeof v6;}
    else return -EINVAL;
    *out=a;return 0;
}
int mulib_net_udp_open(mulib_net_udp *s,const mulib_net_udp_address *a,int broadcast){
    if(!s||s->fd!=-1||!mulib_net_udp_valid_(a))return -EINVAL;
    int type=SOCK_DGRAM;
#ifdef SOCK_CLOEXEC
    type|=SOCK_CLOEXEC;
#endif
#ifdef SOCK_NONBLOCK
    type|=SOCK_NONBLOCK;
#endif
    int fd=socket(a->storage.ss_family,type,0);if(fd<0)return -errno;
    int one=1;int rc=0;
    if(fcntl(fd,F_SETFD,FD_CLOEXEC)<0||fcntl(fd,F_SETFL,O_NONBLOCK)<0||
       (broadcast&&setsockopt(fd,SOL_SOCKET,SO_BROADCAST,&one,sizeof one))||
       (a->storage.ss_family==AF_INET6&&setsockopt(fd,IPPROTO_IPV6,IPV6_V6ONLY,&one,sizeof one))||
       bind(fd,(const struct sockaddr *)&a->storage,a->length))rc=-errno;
    if(rc){close(fd);return rc;}
    s->fd=fd;return 0;
}
int mulib_net_udp_local(const mulib_net_udp *s,mulib_net_udp_address *out){
    if(!s||s->fd<0||!out)return -EINVAL;
    mulib_net_udp_address a;memset(&a,0,sizeof a);a.length=sizeof a.storage;
    if(getsockname(s->fd,(struct sockaddr *)&a.storage,&a.length))return -errno;
    *out=a;return 0;
}
int mulib_net_udp_send(const mulib_net_udp *s,const mulib_net_udp_address *a,const void *data,size_t n){
    if(!s||s->fd<0||!mulib_net_udp_valid_(a)||(!data&&n)||n>65507)return -EINVAL;
    ssize_t k;do{k=sendto(s->fd,data,n,0,(const struct sockaddr *)&a->storage,a->length);}while(k<0&&errno==EINTR);
    return k<0?-errno:(size_t)k==n?0:-EIO;
}
int mulib_net_udp_receive(const mulib_net_udp *s,mulib_net_udp_address *out,void *buf,size_t cap,size_t *n){
    if(!s||s->fd<0||!out||(!buf&&cap)||!n||cap>65535)return -EINVAL;
    mulib_net_udp_address a;memset(&a,0,sizeof a);struct iovec iov={buf,cap};struct msghdr m;memset(&m,0,sizeof m);
    m.msg_name=&a.storage;m.msg_namelen=sizeof a.storage;m.msg_iov=&iov;m.msg_iovlen=1;
    ssize_t k;do{k=recvmsg(s->fd,&m,0);}while(k<0&&errno==EINTR);
    if(k<0)return -errno;
    if((m.msg_flags&MSG_TRUNC)||(size_t)k>cap)return -EMSGSIZE;
    a.length=m.msg_namelen;if(!mulib_net_udp_valid_(&a))return -EPROTO;
    *out=a;*n=(size_t)k;return 0;
}
void mulib_net_udp_close(mulib_net_udp *s){if(s&&s->fd>=0){close(s->fd);s->fd=-1;}}
#endif
