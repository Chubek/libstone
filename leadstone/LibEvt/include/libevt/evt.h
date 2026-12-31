#ifndef LIBEVT_EVT_H
#define LIBEVT_EVT_H
#include <stddef.h>
#include <stdint.h>
#if defined(_WIN32) && defined(LIBEVT_SHARED)
# if defined(LIBEVT_BUILD)
#  define EVT_API __declspec(dllexport)
# else
#  define EVT_API __declspec(dllimport)
# endif
#else
# define EVT_API
#endif
#ifdef __cplusplus
extern "C" {
#endif

#define LIBEVT_ABI_VERSION 1u
typedef struct evt_loop evt_loop;
typedef uint64_t evt_id;
typedef enum evt_backend {
    /* EVT_REAL selects EVT_NATIVE. EVT_UV is retained for ABI compatibility. */
    EVT_REAL=0, EVT_VIRTUAL=1, EVT_NATIVE=2, EVT_UV=3
} evt_backend;
typedef enum evt_run_mode { EVT_RUN_DEFAULT=0, EVT_RUN_ONCE=1, EVT_RUN_NOWAIT=2 } evt_run_mode;
enum evt_status {
    EVT_OK=0, EVT_EINVAL=-1, EVT_ENOMEM=-2, EVT_EBUSY=-3, EVT_ENOENT=-4,
    EVT_ENOTSUP=-5, EVT_ELIMIT=-6, EVT_EOVERFLOW=-7, EVT_EBACKEND=-8,
    EVT_EOWNER=-9, EVT_ECANCELLED=-10, EVT_ECALLBACK=-11, EVT_ECLOSED=-12
};
enum evt_capability {
    EVT_CAP_TIMERS=1u<<0, EVT_CAP_THREAD_POST=1u<<1, EVT_CAP_VIRTUAL=1u<<2,
    EVT_CAP_POLL=1u<<3, EVT_CAP_WORK=1u<<4, EVT_CAP_SIGNAL=1u<<5,
    EVT_CAP_PHASE=1u<<6, EVT_CAP_UV=1u<<7
};
enum evt_io_event {
    EVT_READABLE=1u<<0, EVT_WRITABLE=1u<<1, EVT_DISCONNECT=1u<<2, EVT_PRIORITIZED=1u<<3
};
typedef enum evt_phase {EVT_IDLE=0, EVT_PREPARE=1, EVT_CHECK=2} evt_phase;
typedef void (*evt_callback)(evt_loop*,evt_id,void*);
typedef void (*evt_io_callback)(evt_loop*,evt_id,int status,unsigned events,void*);
typedef void (*evt_work_callback)(void*);
typedef void (*evt_after_work)(evt_loop*,evt_id,int status,void*);
typedef void (*evt_dispose)(void*);
typedef struct evt_options {
    uint32_t abi_version;
    evt_backend backend;
    size_t max_pending;      /* aggregate scheduler, watcher and worker records */
    size_t callback_budget;  /* managed callbacks per run/advance */
    unsigned worker_count;   /* 0 disables workers; ignored in virtual mode */
} evt_options;
typedef struct evt_stats {
    uint64_t now_ms, callbacks;
    size_t timers_and_posts, watches, work, holds;
} evt_stats;

EVT_API unsigned evt_abi_version(void);
EVT_API const char* evt_strerror(int status);
EVT_API evt_options evt_default_options(evt_backend backend);
/* Creating EVT_UV returns EVT_ENOTSUP (NULL from evt_loop_new). */
EVT_API int evt_loop_new_ex(const evt_options*,evt_loop** out);
EVT_API evt_loop* evt_loop_new(evt_backend backend);
/* Owner only. Cancels pending timers/posts; refuses while running, held,
   worker jobs are pending, or poll watches remain.
   The caller must quiesce all foreign threads before destruction. */
EVT_API int evt_loop_free(evt_loop*);
EVT_API evt_backend evt_backend_of(const evt_loop*);
EVT_API unsigned evt_capabilities(const evt_loop*);
EVT_API int evt_backend_error(const evt_loop*); /* underlying errno */
EVT_API uint64_t evt_now(evt_loop*);
EVT_API int evt_get_stats(evt_loop*,evt_stats*); /* owner only */

/* Thread-safe schedule/cancel/stop/hold. Cancellation prevents unclaimed
   callbacks; an already executing callback may finish. Cleanup is called
   once for successfully transferred _ex userdata, outside internal locks.
   Repeat is fixed-rate from the preceding scheduled deadline. */
EVT_API int evt_timer_start(evt_loop*,uint64_t delay_ms,uint64_t repeat_ms,
                           evt_callback,void*,evt_id* out);
EVT_API int evt_timer_start_ex(evt_loop*,uint64_t delay_ms,uint64_t repeat_ms,
                              evt_callback,void*,evt_dispose,evt_id* out);
EVT_API int evt_post(evt_loop*,evt_callback,void*,evt_id* out);
EVT_API int evt_post_ex(evt_loop*,evt_callback,void*,evt_dispose,evt_id* out);
EVT_API int evt_cancel(evt_loop*,evt_id);
EVT_API int evt_hold(evt_loop*);
EVT_API int evt_release(evt_loop*);
EVT_API void evt_stop(evt_loop*);
/* Owner only, nonreentrant. Virtual run processes current-time events only.
   advance walks all due times up to now+delta, stopping on budget/stop. */
EVT_API int evt_run(evt_loop*,evt_run_mode);
EVT_API int evt_advance(evt_loop*,uint64_t delta_ms);

/* Owner-only readiness registration and cancellation. The caller retains
   descriptor ownership. Available on the POSIX native backend.
   Events are level-triggered; callback must consume readiness or cancel. */
EVT_API int evt_poll_start(evt_loop*,intptr_t descriptor,unsigned events,
                          evt_io_callback,void*,evt_id* out);
/* Legacy registration functions; valid owner-thread calls return EVT_ENOTSUP. */
EVT_API int evt_signal_start(evt_loop*,int signum,evt_io_callback,void*,evt_id* out);
EVT_API int evt_phase_start(evt_loop*,evt_phase,evt_io_callback,void*,evt_id* out);
/* Worker jobs are bounded and executed on a fixed pool. Completion runs on
   the loop thread; cancellation before start delivers EVT_ECANCELLED.
   A running job cannot be interrupted. Workers unavailable in virtual mode. */
EVT_API int evt_work_submit(evt_loop*,evt_work_callback,evt_after_work,
                           void*,evt_dispose,evt_id* out);

/* Legacy libuv accessor retained for ABI compatibility. Always returns NULL. */
struct uv_loop_s;
EVT_API struct uv_loop_s* evt_uv_loop(evt_loop*);
#ifdef __cplusplus
}
#endif
#endif
