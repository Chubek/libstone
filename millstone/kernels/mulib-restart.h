/** @file mulib-restart.h
 * @brief Bounded service restart decisions with monotonic backoff and burst
 * limits. See manual/boot-tools.md for linkage and ownership.
 */
#ifndef MULIB_RESTART_H
#define MULIB_RESTART_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
  uint64_t window_ms, delay_ms, max_delay_ms;
  unsigned burst;
} mulib_restart_policy_t;
typedef struct {
  uint64_t start, last, delay;
  unsigned attempts;
} mulib_restart_state_t;
/* Zero-initialize state per service. Call once per failure, in monotonic ms.
 * 0 restart at deadline, 1 rate-limited until deadline, -1 invalid. */
static inline int mulib_restart_next(const mulib_restart_policy_t *p,
                                     mulib_restart_state_t *s, uint64_t now,
                                     uint64_t *deadline) {
  if (!s || !p || !deadline || !p->burst || !p->window_ms ||
      p->delay_ms > p->max_delay_ms || now < s->last)
    return -1;
  s->last = now;
  if (!s->attempts || now - s->start >= p->window_ms) {
    s->start = now;
    s->attempts = 0;
    s->delay = p->delay_ms;
  }
  if (s->attempts >= p->burst) {
    *deadline = s->start > UINT64_MAX - p->window_ms ? UINT64_MAX
                                                     : s->start + p->window_ms;
    return 1;
  }
  *deadline = now > UINT64_MAX - s->delay ? UINT64_MAX : now + s->delay;
  s->attempts++;
  s->delay = s->delay >= p->max_delay_ms / 2 + p->max_delay_ms % 2
                 ? p->max_delay_ms
                 : s->delay * 2;
  return 0;
}
#ifdef __cplusplus
}
#endif
#endif
