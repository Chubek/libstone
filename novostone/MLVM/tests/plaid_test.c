#undef NDEBUG
#include <assert.h>
#include "MLVM/concurrency/plaid.h"
#include "MLVM/concurrency/ccs-model.h"

static int send_rendezvous(int64_t value, void *context)
{
    return mlvm_channel_send(context, value) != MLVM_CONC_OK;
}

static void channels(void)
{
    mlvm_channel *channels[2], *sync;
    int64_t value = -1;
    size_t index = 99;
    mlvm_actor *sender;
    assert(mlvm_channel_create(2, &channels[0]) == MLVM_CONC_OK);
    assert(mlvm_channel_create(1, &channels[1]) == MLVM_CONC_OK);
    assert(mlvm_csp_select_receive(channels, 2, 0, 0, &index, &value) == MLVM_CONC_WOULD_BLOCK);
    assert(index == 99 && value == -1);
    assert(mlvm_channel_send(channels[0], 10) == MLVM_CONC_OK);
    assert(mlvm_channel_send(channels[0], 20) == MLVM_CONC_OK);
    assert(mlvm_channel_try_send(channels[0], 25) == MLVM_CONC_WOULD_BLOCK);
    assert(mlvm_channel_send(channels[1], 30) == MLVM_CONC_OK);
    assert(mlvm_csp_select_receive(channels, 2, 1, 0, &index, &value) == MLVM_CONC_OK);
    assert(index == 1 && value == 30);
    assert(mlvm_channel_close(channels[0]) == MLVM_CONC_OK);
    assert(mlvm_channel_send(channels[0], 40) == MLVM_CONC_CLOSED);
    assert(mlvm_channel_receive(channels[0], &value) == MLVM_CONC_OK && value == 10);
    assert(mlvm_channel_try_receive(channels[0], &value) == MLVM_CONC_OK && value == 20);
    assert(mlvm_csp_select_receive(channels, 2, 0, 0, &index, &value) == MLVM_CONC_CLOSED);
    assert(index == 0 && value == 20);
    mlvm_channel_destroy(channels[0]);
    mlvm_channel_destroy(channels[1]);

    assert(mlvm_channel_create(0, &sync) == MLVM_CONC_OK);
    assert(mlvm_channel_try_send(sync, 30) == MLVM_CONC_WOULD_BLOCK);
    assert(mlvm_csp_select_receive(&sync, 1, 0, 0, &index, &value) == MLVM_CONC_INVALID);
    assert(mlvm_actor_create(1, send_rendezvous, sync, &sender) == MLVM_CONC_OK);
    assert(mlvm_actor_send(sender, 42) == MLVM_CONC_OK);
    assert(mlvm_channel_receive(sync, &value) == MLVM_CONC_OK && value == 42);
    assert(mlvm_actor_destroy(sender) == MLVM_CONC_OK);
    mlvm_channel_destroy(sync);
}

struct mailbox {
    mlvm_actor *actor;
    int64_t digits;
};

static int handle(int64_t value, void *context)
{
    struct mailbox *mailbox = context;
    assert(mlvm_actor_join(mailbox->actor) == MLVM_CONC_INVALID);
    assert(mlvm_actor_destroy(mailbox->actor) == MLVM_CONC_INVALID);
    if (value < 0) return 1;
    mailbox->digits = 10 * mailbox->digits + value;
    return 0;
}

static void actors(void)
{
    struct mailbox mailbox = {0};
    assert(mlvm_actor_create(0, handle, &mailbox, &mailbox.actor) == MLVM_CONC_OK);
    assert(mlvm_actor_send(mailbox.actor, 1) == MLVM_CONC_OK);
    assert(mlvm_actor_send(mailbox.actor, 2) == MLVM_CONC_OK);
    assert(mlvm_actor_send(mailbox.actor, 3) == MLVM_CONC_OK);
    assert(mlvm_actor_close(mailbox.actor) == MLVM_CONC_OK);
    assert(mlvm_actor_send(mailbox.actor, 4) == MLVM_CONC_REJECTED);
    assert(mlvm_actor_join(mailbox.actor) == MLVM_CONC_OK);
    assert(mailbox.digits == 123);
    assert(mlvm_actor_destroy(mailbox.actor) == MLVM_CONC_OK);

    assert(mlvm_actor_create(1, handle, &mailbox, &mailbox.actor) == MLVM_CONC_OK);
    assert(mlvm_actor_send(mailbox.actor, -1) == MLVM_CONC_OK);
    assert(mlvm_actor_join(mailbox.actor) == MLVM_CONC_CALLBACK_FAILED);
    assert(mlvm_actor_send(mailbox.actor, 4) == MLVM_CONC_REJECTED);
    assert(mlvm_actor_destroy(mailbox.actor) == MLVM_CONC_CALLBACK_FAILED);
}

struct fiber_context {
    mlvm_fiber *fiber;
    int steps;
    mlvm_fiber_action outcome;
};

static mlvm_fiber_action step(void *context)
{
    struct fiber_context *fiber = context;
    int done;
    assert(mlvm_fiber_resume(fiber->fiber, &done) == MLVM_CONC_INVALID);
    assert(mlvm_fiber_destroy(fiber->fiber) == MLVM_CONC_INVALID);
    return ++fiber->steps == 1 ? MLVM_FIBER_YIELD : fiber->outcome;
}

static void fibers(void)
{
    struct fiber_context fiber = {NULL, 0, MLVM_FIBER_DONE};
    int done;
    assert(mlvm_fiber_create(step, &fiber, &fiber.fiber) == MLVM_CONC_OK);
    assert(mlvm_fiber_resume(fiber.fiber, &done) == MLVM_CONC_OK && !done && fiber.steps == 1);
    assert(mlvm_fiber_resume(fiber.fiber, &done) == MLVM_CONC_OK && done && fiber.steps == 2);
    assert(mlvm_fiber_resume(fiber.fiber, &done) == MLVM_CONC_OK && done && fiber.steps == 2);
    assert(mlvm_fiber_destroy(fiber.fiber) == MLVM_CONC_OK);

    fiber.steps = 0;
    fiber.outcome = MLVM_FIBER_FAILED;
    assert(mlvm_fiber_create(step, &fiber, &fiber.fiber) == MLVM_CONC_OK);
    assert(mlvm_fiber_resume(fiber.fiber, &done) == MLVM_CONC_OK && !done);
    assert(mlvm_fiber_resume(fiber.fiber, &done) == MLVM_CONC_CALLBACK_FAILED && done);
    assert(mlvm_fiber_destroy(fiber.fiber) == MLVM_CONC_OK);
}

static void ccs(void)
{
    const mlvm_ccs_transition a[] = {{0, 1, MLVM_CCS_INPUT, 7}, {0, 2, MLVM_CCS_TAU, 0}};
    const mlvm_ccs_transition b[] = {{0, 1, MLVM_CCS_OUTPUT, 7}};
    const mlvm_ccs_process left = {3, 2, a}, right = {2, 1, b}, invalid = {1, 1, b};
    mlvm_ccs_step steps[4] = {{99, 99, MLVM_CCS_TAU, 0}};
    size_t n;
    assert(mlvm_ccs_enabled(&left, 0, &right, 0, 0, steps, 3, &n) == MLVM_CCS_BUFFER_TOO_SMALL);
    assert(n == 4 && steps[0].left == 99);
    assert(mlvm_ccs_enabled(&left, 0, &right, 0, 0, steps, 4, &n) == MLVM_CCS_OK);
    assert(n == 4 && steps[0].action == MLVM_CCS_INPUT && steps[2].action == MLVM_CCS_OUTPUT);
    assert(steps[3].action == MLVM_CCS_TAU && steps[3].left == 1 && steps[3].right == 1);
    assert(mlvm_ccs_enabled(&left, 0, &right, 0, 7, steps, 4, &n) == MLVM_CCS_OK);
    assert(n == 2 && steps[0].left == 2 && steps[1].left == 1 && steps[1].right == 1);
    assert(mlvm_ccs_enabled(&left, 2, &right, 1, 0, NULL, 0, &n) == MLVM_CCS_OK && !n);
    assert(mlvm_ccs_enabled(&left, 0, &invalid, 0, 0, steps, 4, &n) == MLVM_CCS_INVALID);
}

int main(void)
{
    channels();
    actors();
    fibers();
    ccs();
    return 0;
}
