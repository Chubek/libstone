/** @file mulib-uvloop.h
 * @brief Adapt libuv polls, signals and timers to a shared callback with
 * asynchronous cleanup. See manual/boot-tools.md for linkage and ownership.
 */
#ifndef MULIB_UVLOOP_H
#define MULIB_UVLOOP_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Opt in with MULIB_ENABLE_UVLOOP and supply libuv include/link flags. */
#ifdef MULIB_ENABLE_UVLOOP
#include <limits.h>
#include <uv.h>
typedef struct mulib_uvwatch mulib_uvwatch_t;
/* Events are UV_READABLE/UV_WRITABLE for polls, signal number for signals,
 * zero for timers, or a negative libuv error. */
typedef void (*mulib_uvnotify_t)(mulib_uvwatch_t *, int, void *);
struct mulib_uvwatch {
  union {
    uv_poll_t poll;
    uv_timer_t timer;
    uv_signal_t signal;
  } u;
  uv_handle_t *handle;
  mulib_uvnotify_t notify;
  void *ctx;
};
static inline void mulib_uv_closed_(uv_handle_t *h) {
  ((mulib_uvwatch_t *)h->data)->handle = NULL;
}
static inline void mulib_uv_close(mulib_uvwatch_t *w) {
  if (w && w->handle && !uv_is_closing(w->handle))
    uv_close(w->handle, mulib_uv_closed_);
}
static inline void mulib_uv_emit_(void *data, int event) {
  mulib_uvwatch_t *w = (mulib_uvwatch_t *)data;
  w->notify(w, event, w->ctx);
}
static inline void mulib_uv_poll_(uv_poll_t *h, int status, int flags) {
  mulib_uv_emit_(h->data, status < 0 ? status : flags);
}
static inline void mulib_uv_signal_(uv_signal_t *h, int sig) {
  mulib_uv_emit_(h->data, sig);
}
static inline void mulib_uv_timer_(uv_timer_t *h) {
  mulib_uv_emit_(h->data, 0);
}
/* Zero-initialize w. UV_POLL: fd,events. UV_SIGNAL: signo,0.
 * UV_TIMER: delay,repeat in ms. Keep storage alive until handle clears,
 * even following a start failure. Caller retains fd ownership. */
static inline int mulib_uv_watch(uv_loop_t *loop, mulib_uvwatch_t *w,
                                 uv_handle_type type, uint64_t a, uint64_t b,
                                 mulib_uvnotify_t fn, void *ctx) {
  if (!loop || !w || w->handle || !fn)
    return UV_EINVAL;
  int rc;
  switch (type) {
  case UV_TIMER:
    rc = uv_timer_init(loop, &w->u.timer);
    break;
  case UV_SIGNAL:
    if (!a || a > INT_MAX || b)
      return UV_EINVAL;
    rc = uv_signal_init(loop, &w->u.signal);
    break;
  case UV_POLL:
    if (a > INT_MAX || !b || (b & ~(uint64_t)(UV_READABLE | UV_WRITABLE)))
      return UV_EINVAL;
    rc = uv_poll_init(loop, &w->u.poll, (int)a);
    break;
  default:
    return UV_EINVAL;
  }
  if (rc)
    return rc;
  w->notify = fn;
  w->ctx = ctx;
  w->handle = (uv_handle_t *)&w->u;
  w->handle->data = w;
  if (type == UV_TIMER)
    rc = uv_timer_start(&w->u.timer, mulib_uv_timer_, a, b);
  else if (type == UV_SIGNAL)
    rc = uv_signal_start(&w->u.signal, mulib_uv_signal_, (int)a);
  else
    rc = uv_poll_start(&w->u.poll, (int)b, mulib_uv_poll_);
  if (rc)
    mulib_uv_close(w);
  return rc;
}
#endif
#ifdef __cplusplus
}
#endif
#endif
