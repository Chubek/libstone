/* Track a bounded prepare/commit/abort record state machine.
 * Define MULIB_IMPL_COMMITLOG in exactly one C translation unit.
 * See manual/mulib-commitlog.md for scope and ownership.
 */
#ifndef MULIB_COMMITLOG_H
#define MULIB_COMMITLOG_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef enum {mulib_commitlog_EMPTY,mulib_commitlog_PREPARED,mulib_commitlog_COMMITTED,mulib_commitlog_ABORTED} mulib_commitlog_phase;
typedef struct {uint64_t tx;mulib_commitlog_phase phase;} mulib_commitlog_state;
int mulib_commitlog_transition(mulib_commitlog_state *s,uint64_t id,mulib_commitlog_phase phase);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_COMMITLOG) && !defined(MULIB_COMMITLOG_IMPLEMENTED)
#define MULIB_COMMITLOG_IMPLEMENTED
int mulib_commitlog_transition(mulib_commitlog_state *s,uint64_t id,mulib_commitlog_phase phase){
    if(!s||!id)return 0;
    if(s->tx==id&&s->phase==phase&&phase!=mulib_commitlog_EMPTY)return 2;
    if(s->phase==mulib_commitlog_EMPTY&&phase==mulib_commitlog_PREPARED){
        *s=(mulib_commitlog_state){
        id,phase}
        ;
        return 1;
    }
    if(s->tx!=id||s->phase!=mulib_commitlog_PREPARED||(phase!=mulib_commitlog_COMMITTED&&phase!=mulib_commitlog_ABORTED))return 0;
    s->phase=phase;
    return 1;
}
#endif
