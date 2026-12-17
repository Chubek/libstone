#ifndef MLVM_CONCURRENCY_PLAID_H
#define MLVM_CONCURRENCY_PLAID_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    MLVM_CONC_OK = 0,
    MLVM_CONC_INVALID,
    MLVM_CONC_WOULD_BLOCK,
    MLVM_CONC_CLOSED,
    MLVM_CONC_REJECTED,
    MLVM_CONC_ALLOCATION_FAILED,
    MLVM_CONC_CALLBACK_FAILED,
    MLVM_CONC_SYSTEM_ERROR
} mlvm_conc_status;

typedef struct mlvm_channel mlvm_channel;
typedef struct mlvm_actor mlvm_actor;
typedef struct mlvm_fiber mlvm_fiber;

/* Message channels carry int64_t. A zero-capacity send is a rendezvous;
 * a successful try_send only publishes an offer to a waiting receiver.
 * close permits a drain; destroy requires no concurrent operations. */
mlvm_conc_status mlvm_channel_create(size_t capacity, mlvm_channel **out);
void mlvm_channel_destroy(mlvm_channel *channel);
mlvm_conc_status mlvm_channel_send(mlvm_channel *channel, int64_t value);
mlvm_conc_status mlvm_channel_try_send(mlvm_channel *channel, int64_t value);
mlvm_conc_status mlvm_channel_receive(mlvm_channel *channel, int64_t *value);
mlvm_conc_status mlvm_channel_try_receive(mlvm_channel *channel, int64_t *value);
mlvm_conc_status mlvm_channel_close(mlvm_channel *channel);

/* Buffered receive-only select, starting at rotation % count. A timeout of
 * zero polls; a positive timeout blocks. On CLOSED, index identifies the
 * closed-and-drained case and value is untouched. Index and value are both
 * untouched on timeout (WOULD_BLOCK) and errors. */
mlvm_conc_status mlvm_csp_select_receive(mlvm_channel *const *channels, size_t count,
    size_t rotation, uint64_t timeout_ms, size_t *index, int64_t *value);

/* Returning zero from a handler commits that message; a nonzero return
 * closes the mailbox, discards pending messages, and is reported on join.
 * One Plaid pool worker runs an actor's handlers serially. A zero mailbox
 * limit means unlimited. REJECTED means the mailbox was full or closed.
 * Close may be called in a handler; join/destroy may not. The caller must
 * keep user_data alive until join and serialize destruction against other
 * calls. Destruction joins, releases the actor, and can report CALLBACK_FAILED
 * after releasing it. */
typedef int (*mlvm_actor_handler)(int64_t value, void *user_data);
mlvm_conc_status mlvm_actor_create(size_t mailbox_limit, mlvm_actor_handler handler,
    void *user_data, mlvm_actor **out);
mlvm_conc_status mlvm_actor_send(mlvm_actor *actor, int64_t value);
mlvm_conc_status mlvm_actor_close(mlvm_actor *actor);
mlvm_conc_status mlvm_actor_join(mlvm_actor *actor);
mlvm_conc_status mlvm_actor_destroy(mlvm_actor *actor);

/* A stackless cooperative fiber owned and resumed on one caller thread.
 * A callback records its own state across yields and returns one action.
 * Recursive resume/destroy is invalid. The callback's data stays borrowed. */
typedef enum { MLVM_FIBER_YIELD, MLVM_FIBER_DONE, MLVM_FIBER_FAILED } mlvm_fiber_action;
typedef mlvm_fiber_action (*mlvm_fiber_step)(void *user_data);
mlvm_conc_status mlvm_fiber_create(mlvm_fiber_step step, void *user_data, mlvm_fiber **out);
mlvm_conc_status mlvm_fiber_resume(mlvm_fiber *fiber, int *done);
mlvm_conc_status mlvm_fiber_destroy(mlvm_fiber *fiber);

#ifdef __cplusplus
}
#endif
#endif
