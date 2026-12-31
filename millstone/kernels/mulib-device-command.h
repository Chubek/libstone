/* Device generation/sequence command state machine with bounded retries. */
#ifndef MULIB_DEVICE_COMMAND_H
#define MULIB_DEVICE_COMMAND_H
#include "detail/mulib-intellimart-core.h"

enum {MULIB_DEVICE_COMMAND_IDLE,MULIB_DEVICE_COMMAND_PENDING,MULIB_DEVICE_COMMAND_ACKED,MULIB_DEVICE_COMMAND_FAILED};
typedef struct {uint64_t generation,sequence,payload_id,deadline,last_time;uint32_t attempts,max_attempts;unsigned state;} mulib_device_command;
static inline int mulib_device_command_start(mulib_device_command *s,uint64_t gen,uint64_t seq,uint64_t payload,uint64_t now,uint64_t timeout,uint32_t max_attempts) {
    if(!s||!gen||!seq||!payload||!timeout||!max_attempts||timeout>UINT64_MAX-now||s->state>MULIB_DEVICE_COMMAND_FAILED||s->state==MULIB_DEVICE_COMMAND_PENDING||gen<s->generation||(gen==s->generation&&seq<=s->sequence)||now<s->last_time)return 0;
    s->generation=gen;s->sequence=seq;s->payload_id=payload;s->deadline=now+timeout;s->last_time=now;s->attempts=1;s->max_attempts=max_attempts;s->state=MULIB_DEVICE_COMMAND_PENDING;return 1;
}
static inline int mulib_device_command_ack(mulib_device_command *s,uint64_t gen,uint64_t seq,uint64_t now) {
    if(!s||gen!=s->generation||seq!=s->sequence||now<s->last_time)return 0;
    if(s->state==MULIB_DEVICE_COMMAND_ACKED)return 2;
    if(s->state!=MULIB_DEVICE_COMMAND_PENDING)return 0;
    s->last_time=now;s->state=MULIB_DEVICE_COMMAND_ACKED;return 1;
}
/* Poll: 1 resend, 2 exhausted, 0 not due or invalid. */
static inline int mulib_device_command_retry(mulib_device_command *s,uint64_t now,uint64_t timeout) {
    if(!s||s->state!=MULIB_DEVICE_COMMAND_PENDING||now<s->last_time||now<s->deadline||!timeout||timeout>UINT64_MAX-now)return 0;
    s->last_time=now;
    if(s->attempts>=s->max_attempts){s->state=MULIB_DEVICE_COMMAND_FAILED;return 2;}
    s->attempts++;s->deadline=now+timeout;return 1;
}
#endif /* MULIB_DEVICE_COMMAND_H */
