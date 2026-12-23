/** @file mulib-relay.h
 * @brief Backpressure-aware full-duplex stream forwarding.
 * Define MULIB_IMPL_RELAY once. See manual/proxy.md.
 */
#ifndef MULIB_RELAY_H
#define MULIB_RELAY_H
#include <stddef.h>
#include <stdint.h>
#include <poll.h>
typedef struct {
  uint8_t data[16384];
  size_t start, end;
  int eof;
} mulib_relay_lane_t;
typedef struct { mulib_relay_lane_t lane[2]; } mulib_relay_t;
#ifdef __cplusplus
extern "C" {
#endif
short mulib_relay_events(const mulib_relay_t *s, unsigned i);
int mulib_relay_step(mulib_relay_t *s, int a, int b);
int mulib_relay_run(int a, int b, int idle_ms);
#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_RELAY) && !defined(MULIB_RELAY_IMPLEMENTED)
#define MULIB_RELAY_IMPLEMENTED
#include <errno.h>
#include <string.h>
#include <sys/socket.h>
short mulib_relay_events(const mulib_relay_t *s, unsigned i)
{
  if (!s || i>1) return 0;
  const mulib_relay_lane_t *in=s->lane+i, *out=s->lane+(1-i);
  return ((!in->eof && in->start==in->end) ? POLLIN : 0)
         | (out->start<out->end ? POLLOUT : 0);
}

int mulib_relay_step(mulib_relay_t *s, int a, int b)
{
  int fd[2]={a,b};
  if (!s || a<0 || b<0 || a==b) return -EINVAL;
  for (int i=0;i<2;++i) {
    mulib_relay_lane_t *p=&s->lane[i];
    if (p->eof) continue;
    if (p->start==p->end) {
      ssize_t n=recv(fd[i],p->data,sizeof p->data,MSG_DONTWAIT);
      if (n<0) {
        if (errno==EAGAIN || errno==EINTR) continue;
        return -errno;
      }
      if (!n) {
        if (shutdown(fd[1-i],SHUT_WR)<0 && errno!=ENOTCONN) return -errno;
        p->eof=1;
        continue;
      }
      p->start=0;
      p->end=(size_t)n;
    }
    ssize_t n=send(fd[1-i],p->data+p->start,p->end-p->start,MSG_DONTWAIT|MSG_NOSIGNAL);
    if (n<0) {
      if (errno==EAGAIN || errno==EINTR) continue;
      return -errno;
    }
    if (!n) return -EPIPE;
    p->start+=(size_t)n;
  }
  return s->lane[0].eof && s->lane[1].eof;
}

int mulib_relay_run(int a, int b, int idle_ms)
{
  mulib_relay_t s={0};
  for (;;) {
    int r=mulib_relay_step(&s,a,b);
    if (r) return r<0 ? r : 0;
    struct pollfd f[2]={{a,mulib_relay_events(&s,0),0},{b,mulib_relay_events(&s,1),0}};
    for (int i=0;i<2;i++) if (!f[i].events) f[i].fd=-1;
    r=poll(f,2,idle_ms);
    if (r<0 && errno!=EINTR) return -errno;
    if (!r) return -ETIMEDOUT;
  }
}
#endif
