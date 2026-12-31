#ifndef LIBEVT_FROOTY_H
#define LIBEVT_FROOTY_H

#include <libevt/evt.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct evt_frooty_program evt_frooty_program;

typedef struct evt_frooty_binding {
    const char* name;
    intptr_t descriptor;
} evt_frooty_binding;

typedef enum evt_frooty_event_kind {
    EVT_FROOTY_TIMER=0,
    EVT_FROOTY_WORKER=1
} evt_frooty_event_kind;

typedef struct evt_frooty_event {
    evt_frooty_event_kind kind;
    const char* name;
    const char* payload;
    uint64_t time_ms;     /* planned timer offset or observed worker offset */
    uint64_t observed_ms;
    int status;          /* poll status for workers; EVT_OK for timers */
    unsigned events;     /* EVT_* readiness bits for workers; zero for timers */
} evt_frooty_event;

/* Event data is borrowed for the call. Return nonzero to abort execution
   with EVT_ECALLBACK. Callbacks run synchronously on the calling thread. */
typedef int (*evt_frooty_handler)(const evt_frooty_event*,void* userdata);

/* Parse and compile length-delimited source, including checking synthesized
   policies. On failure *out is NULL. Optional diagnostics are NUL-terminated
   (and may be truncated); pass NULL and 0 to omit them. */
int evt_frooty_compile(const char* source,size_t size,evt_frooty_program** out,
                       char* diagnostic,size_t diagnostic_size);
void evt_frooty_program_free(evt_frooty_program*);

/* Run a compiled program. A NULL handler discards notifications. Descriptors
   remain owned by the caller and must remain valid until this call returns.
   Binding names are NUL-terminated. Diagnostics work as in compile. */
int evt_frooty_execute(const evt_frooty_program*,evt_backend,
                       const evt_frooty_binding*,size_t binding_count,
                       evt_frooty_handler,void* userdata,
                       char* diagnostic,size_t diagnostic_size);

#ifdef __cplusplus
}
#endif
#endif
