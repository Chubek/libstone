#include "termspec.h"
#include <assert.h>
#include <string.h>
static char output[1024];
static size_t used;
static int sink(void *u, const char *s, size_t n) {
  (void)u;
  assert(used + n < sizeof output);
  memcpy(output + used, s, n);
  used += n;
  output[used] = 0;
  return 0;
}
static int extension(void *u, const int *a, size_t n, ts_sink send, void *ctx) {
  assert(!n && !a);
  return send(ctx, u, 2);
}
static unsigned events[8];
static void listener(void *u, const ts_event *e) {
  (void)u;
  ++events[e->kind];
  if (e->kind == TS_KEY)
    assert(e->code == 97 && e->modifiers == 4);
  if (e->kind == TS_MOUSE)
    assert(e->x == 12 && e->y == 4);
  if (e->kind == TS_PASTE)
    assert(e->size == 3 && !memcmp(e->data, "abc", 3));
}
int main(void) {
  ts_session *t = ts_open("standard.tdb", "xterm-kitty", sink, NULL);
  assert(t);
  int a[] = {5, 12, 256};
  assert(ts_emit(t, "cursor.move", a, 2) == 0 && !strcmp(output, "\033[6;13H"));
  assert(ts_emit(t, "cursor.move", a, 1) < 0);
  assert(ts_emit(t, "style.foreground.rgb", a, 3) < 0);
  assert(ts_text(t, "\033", 1) < 0 && ts_text(t, "\302\233", 2) < 0);
  assert(ts_width("a界", 4) == 3 && ts_width("e\314\201", 3) == 1);
  assert(ts_link(t, "https://example.org", "test") == 0 &&
         strstr(output, "]8;"));
  assert(ts_link(t, "\007", "bad") < 0);
  assert(ts_clipboard_write(t, "a", 1) < 0);
  assert(ts_override(t, "clipboard.write", 1) == 0 &&
         ts_clipboard_write(t, "a", 1) == 0 && strstr(output, "YQ=="));
  unsigned char rgb[] = {255, 0, 0};
  assert(ts_image(t, rgb, 1, 1) == 0 && strstr(output, "/wAA"));
  assert(!ts_register(t, "custom", extension, "ok") &&
         !ts_emit(t, "custom", NULL, 0));
  assert(!ts_override(t, "graphics.sixel", 0));
  const char *data = "\033[97;5u\033[<0;12;4M\033[200~abc\033[201~\033[I\033[?"
                     "62;4c\033[?2004;2$y";
  for (; *data; data++)
    assert(!ts_feed(t, data, 1, 0, listener, NULL));
  assert(!ts_resize(t, 80, 24, listener, NULL));
  assert(events[TS_KEY] == 1 && events[TS_MOUSE] == 1 &&
         events[TS_PASTE] == 1 && events[TS_FOCUS] == 1 &&
         events[TS_RESPONSE] == 2 && events[TS_RESIZE] == 1);
  const char *source;
  assert(!strcmp(ts_get(t, "graphics.sixel", &source), "false") &&
         !strcmp(source, "override"));
  assert(!strcmp(ts_get(t, "paste.bracketed", &source), "true") &&
         !strcmp(source, "probe"));
  used = 0;
  assert(!ts_emit(t, "cursor.hide", NULL, 0));
  ts_close(t);
  assert(!strcmp(output, "\033[?25l\033[?25h"));
}
