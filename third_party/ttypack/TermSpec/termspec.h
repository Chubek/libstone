#ifndef TERMSPEC_H
#define TERMSPEC_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct ts_session ts_session;
typedef int (*ts_sink)(void *, const char *, size_t);
typedef enum {
  TS_UNKNOWN,
  TS_KEY,
  TS_MOUSE,
  TS_PASTE,
  TS_FOCUS,
  TS_RESPONSE,
  TS_TEXT,
  TS_RESIZE
} ts_kind;
typedef struct {
  ts_kind kind;
  unsigned code, modifiers, action, x, y;
  const char *data;
  size_t size;
} ts_event;
typedef void (*ts_listener)(void *, const ts_event *);
typedef int (*ts_encoder)(void *, const int *, size_t, ts_sink, void *);
ts_session *ts_open(const char *file, const char *profile, ts_sink, void *);
void ts_close(ts_session *);
const char *ts_error(void);
const char *ts_get(ts_session *, const char *key, const char **source);
int ts_override(ts_session *, const char *, int);
int ts_register(ts_session *, const char *, ts_encoder, void *);
int ts_emit(ts_session *, const char *, const int *, size_t);
int ts_link(ts_session *, const char *url, const char *label);
int ts_clipboard_write(ts_session *, const char *, size_t);
int ts_text(ts_session *, const char *, size_t);
int ts_width(const char *, size_t);
int ts_image(ts_session *, const unsigned char *rgb, unsigned width,
             unsigned height);
int ts_feed(ts_session *, const char *, size_t, int finish, ts_listener,
            void *);
int ts_probe(ts_session *);
int ts_resize(ts_session *, unsigned cols, unsigned rows, ts_listener, void *);
#ifdef __cplusplus
}
#endif
#endif
