#include "press_sdk.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#ifdef TP_RUNTIME
#include "runtime.h"
#else
#include <cairo-pdf.h>
#include <cairo-ps.h>
#include <cairo-svg.h>
#include <hyphen.h>
#include <pango/pangocairo.h>
#endif
struct press {
  PangoLayout *layout;
  HyphenDict *dict;
};
press *press_open(const char *dict) {
  press *p = calloc(1, sizeof *p);
  if (!p)
    return NULL;
  if (dict && !(p->dict = hnj_hyphen_load(dict))) {
    free(p);
    return NULL;
  }
  cairo_surface_t *s = cairo_image_surface_create(0, 1, 1);
  cairo_t *c = cairo_create(s);
  p->layout = pango_cairo_create_layout(c);
  cairo_destroy(c);
  cairo_surface_destroy(s);
  if (!p->layout) {
    press_close(p);
    return NULL;
  }
  return p;
}
void press_close(press *p) {
  if (p) {
    if (p->layout)
      g_object_unref(p->layout);
    if (p->dict)
      hnj_hyphen_free(p->dict);
    free(p);
  }
}
static double shape(void *u, tp_style s, const char *t) {
  press *p = u;
  const char *names[] = {"DejaVu Serif", "DejaVu Sans", "DejaVu Sans Bold",
                         "DejaVu Sans Mono", "DejaVu Serif Italic"};
  PangoFontDescription *f =
      pango_font_description_from_string(names[s.face < 5 ? s.face : 0]);
  pango_font_description_set_absolute_size(f, s.size * 1024);
  pango_layout_set_font_description(p->layout, f);
  pango_font_description_free(f);
  pango_layout_set_text(p->layout, t, -1);
  int w;
  pango_layout_get_size(p->layout, &w, NULL);
  return w / 1024.;
}
/* libhyphen numbers UTF-8 character positions. Skip spelling replacements
   since a simple discretionary cannot encode those substitutions. */
static void hyph(void *u, const char *s, unsigned char *marks) {
  press *p = u;
  size_t n = strlen(s);
  if (!p->dict || n < 4 || n > 4096)
    return;
  char *buf = calloc(n + 8, 1), *word = malloc(n + 1), **rep = NULL;
  int *pos = NULL, *cut = NULL;
  if (buf && word) {
    for (size_t i = 0; i <= n; i++)
      word[i] = s[i] >= 'A' && s[i] <= 'Z' ? s[i] + 32 : s[i];
    if (!hnj_hyphen_hyphenate2(p->dict, word, (int)n, buf, NULL, &rep, &pos,
                               &cut)) {
      size_t k = 0;
      for (size_t i = 1; i < n; i++)
        if ((s[i] & 192) != 128) {
          if ((buf[k] & 1) && (!rep || !rep[k]))
            marks[i] = 1;
          k++;
        }
    }
  }
  if (rep)
    for (size_t i = 0; i < n; i++)
      free(rep[i]);
  free(rep);
  free(pos);
  free(cut);
  free(buf);
  free(word);
}
tp_sdk press_metrics(press *p) { return (tp_sdk){p, shape, hyph}; }
typedef struct {
  press *p;
  const char *name, *ext;
  cairo_surface_t *surface;
  cairo_t *cr;
} writer;
static void color(cairo_t *c, uint32_t v) {
  cairo_set_source_rgb(c, ((v >> 16) & 255) / 255., ((v >> 8) & 255) / 255.,
                       (v & 255) / 255.);
}
static int paint(void *u, const tp_op *o) {
  writer *w = u;
  cairo_t *c = w->cr;
  const double *v = o->v;
  switch (o->op) {
  case TP_BEGIN:
    if (c) {
      if (!strcmp(w->ext, ".svg"))
        return 1;
      break;
    }
    w->surface = !strcmp(w->ext, ".pdf")
                     ? cairo_pdf_surface_create(w->name, v[0], v[1])
                 : !strcmp(w->ext, ".ps")
                     ? cairo_ps_surface_create(w->name, v[0], v[1])
                     : cairo_svg_surface_create(w->name, v[0], v[1]);
    c = w->cr = cairo_create(w->surface);
    break;
  case TP_END:
    cairo_show_page(c);
    break;
  case TP_SAVE:
    cairo_save(c);
    break;
  case TP_RESTORE:
    cairo_new_path(c);
    cairo_restore(c);
    break;
  case TP_MATRIX: {
    cairo_matrix_t m = {v[0], v[1], v[2], v[3], v[4], v[5]};
    cairo_transform(c, &m);
    break;
  }
  case TP_MOVE:
    cairo_move_to(c, v[0], v[1]);
    break;
  case TP_LINE:
    cairo_line_to(c, v[0], v[1]);
    break;
  case TP_CURVE:
    cairo_curve_to(c, v[0], v[1], v[2], v[3], v[4], v[5]);
    break;
  case TP_CLOSE:
    cairo_close_path(c);
    break;
  case TP_RECT:
    cairo_rectangle(c, v[0], v[1], v[2], v[3]);
    break;
  case TP_CIRCLE:
    cairo_new_sub_path(c);
    cairo_arc(c, v[0], v[1], v[2], 0, 6.28318530718);
    break;
  case TP_CLIP:
    cairo_clip(c);
    break;
  case TP_FILL:
    color(c, o->rgb);
    cairo_fill(c);
    break;
  case TP_STROKE:
    color(c, o->rgb);
    cairo_set_line_width(c, v[0]);
    cairo_stroke(c);
    break;
  case TP_TEXT:
    shape(w->p, o->style, o->text);
    color(c, o->style.rgb);
    cairo_move_to(c, v[0],
                  v[1] - pango_layout_get_baseline(w->p->layout) / 1024.);
    pango_cairo_show_layout(c, w->p->layout);
    cairo_new_path(c);
    break;
  }
  return cairo_status(c) != 0;
}
tp_status press_write(press *p, const tp_display *d, const char *name) {
  if (!p || !name || !d || !d->n)
    return TP_INVALID;
  const char *ext = strrchr(name, '.');
  if (!ext ||
      (strcmp(ext, ".svg") && strcmp(ext, ".pdf") && strcmp(ext, ".ps")))
    return TP_INVALID;
  if (!strcmp(ext, ".svg"))
    for (size_t i = 1; i < d->n; i++)
      if (d->ops[i].op == TP_BEGIN)
        return TP_INVALID;
  writer w = {.p = p, .name = name, .ext = ext};
  tp_status e = tp_emit(d, paint, &w);
  if (w.cr)
    cairo_destroy(w.cr);
  if (w.surface) {
    cairo_surface_finish(w.surface);
    if (cairo_surface_status(w.surface))
      e = TP_OUTPUT;
    cairo_surface_destroy(w.surface);
  }
  return e;
}
