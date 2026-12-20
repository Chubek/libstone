#include "typepress.h"
#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
static void *grow(void *p, size_t *cap, size_t unit) {
  if (*cap > SIZE_MAX / 2 / unit)
    return NULL;
  size_t n = *cap ? 2 * *cap : 8;
  void *q = realloc(p, n * unit);
  if (q)
    *cap = n;
  return q;
}
#define ROOM(a, f)                                                             \
  do {                                                                         \
    if ((a)->n == (a)->cap) {                                                  \
      void *q_ = grow((a)->f, &(a)->cap, sizeof(*(a)->f));                     \
      if (!q_)                                                                 \
        return TP_MEMORY;                                                      \
      (a)->f = q_;                                                             \
    }                                                                          \
  } while (0)
#define TRY(x)                                                                 \
  do {                                                                         \
    tp_status s_ = (x);                                                        \
    if (s_)                                                                    \
      return s_;                                                               \
  } while (0)
static char *copy(const char *s) {
  size_t n = strlen(s) + 1;
  char *p = malloc(n);
  if (p)
    memcpy(p, s, n);
  return p;
}
void tp_display_free(tp_display *d) {
  for (size_t i = 0; i < d->n; i++)
    free(d->ops[i].text);
  free(d->ops);
  *d = (tp_display){0};
}
void tp_document_free(tp_document *d) {
  for (size_t i = 0; i < d->n; i++) {
    free(d->blocks[i].text);
    tp_display_free(&d->blocks[i].art);
  }
  free(d->blocks);
  *d = (tp_document){0};
}
void tp_layout_free(tp_layout *d) {
  for (size_t i = 0; i < d->n; i++) {
    tp_line *l = d->lines + i;
    for (size_t j = 0; j < l->n; j++)
      free(l->runs[j].text);
    free(l->runs);
    tp_display_free(&l->art);
  }
  free(d->lines);
  *d = (tp_layout){0};
}
tp_status tp_push(tp_display *d, tp_op o) {
  if (!d || o.op > TP_TEXT || (o.op == TP_TEXT && !o.text))
    return TP_INVALID;
  ROOM(d, ops);
  if (o.text && !(o.text = copy(o.text)))
    return TP_MEMORY;
  d->ops[d->n++] = o;
  return TP_OK;
}
static tp_status append(tp_display *d, const tp_display *a) {
  for (size_t i = 0; i < a->n; i++)
    TRY(tp_push(d, a->ops[i]));
  return TP_OK;
}
tp_status tp_paragraph(tp_document *d, tp_style style, const char *t) {
  if (!d || !t)
    return TP_INVALID;
  ROOM(d, blocks);
  char *s = copy(t);
  if (!s)
    return TP_MEMORY;
  d->blocks[d->n++] =
      (tp_block){.kind = TP_PARAGRAPH, .style = style, .text = s};
  return TP_OK;
}
tp_status tp_figure(tp_document *d, double h, const tp_display *a) {
  if (!d || !a)
    return TP_INVALID;
  ROOM(d, blocks);
  tp_block b = {.kind = TP_FIGURE, .height = h};
  tp_status e = append(&b.art, a);
  if (e) {
    tp_display_free(&b.art);
    return e;
  }
  d->blocks[d->n++] = b;
  return TP_OK;
}
tp_status tp_eject(tp_document *d) {
  if (!d)
    return TP_INVALID;
  ROOM(d, blocks);
  d->blocks[d->n++] = (tp_block){.kind = TP_EJECT};
  return TP_OK;
}
#define DRAW(k, ...) TRY(tp_push(d, (tp_op){.op = k, .v = {__VA_ARGS__}}))
tp_status tp_plot(tp_display *d, const double *xy, size_t n, double w,
                  uint32_t c) {
  if (!xy || n < 2 || n > SIZE_MAX / 2 || !(w > 0))
    return TP_INVALID;
  for (size_t i = 0; i < n; i++)
    DRAW(i ? TP_LINE : TP_MOVE, xy[2 * i], xy[2 * i + 1]);
  return tp_push(d, (tp_op){.op = TP_STROKE, .v = {w}, .rgb = c});
}
tp_status tp_arrow(tp_display *d, double x, double y, double X, double Y,
                   double w, uint32_t c) {
  double a = atan2(Y - y, X - x), r = fmin(hypot(Y - y, X - x) * .45, 5 * w);
  double shaft[] = {x, y, X, Y};
  TRY(tp_plot(d, shaft, 2, w, c));
  DRAW(TP_MOVE, X, Y);
  for (int i = -1; i <= 1; i += 2)
    DRAW(TP_LINE, X - r * cos(a + i * .48), Y - r * sin(a + i * .48));
  DRAW(TP_CLOSE, 0);
  return tp_push(d, (tp_op){.op = TP_FILL, .rgb = c});
}
/* TeX82(1).c:4398. Preserve integer rounding and both large-value branches. */
unsigned tp_badness(int t, int s) {
  if (t <= 0)
    return 0;
  if (s <= 0)
    return 10000;
  int r = t <= 7230584 ? t * 297 / s : s >= 1663497 ? t / (s / 297) : t;
  return r > 1290 ? 10000u : ((unsigned)r * r * r + 131072u) / 262144u;
}
static int scaled(double x) {
  return x >= INT_MAX / 65536. ? INT_MAX : (int)round(x * 65536);
}
typedef struct {
  double cost;
  size_t from;
  int fit;
  double gap;
  unsigned bad;
} state;
typedef struct {
  size_t start, end;
  int hy;
  double cached;
  state best[4];
} point;
typedef struct {
  point *p;
  size_t n, cap;
  char *s, *tmp;
  tp_sdk sdk;
  tp_style style;
} para;
static tp_status add(para *a, size_t start, size_t end, int hy) {
  ROOM(a, p);
  point *p = &a->p[a->n++];
  *p = (point){.start = start, .end = end, .hy = hy, .cached = -1};
  for (int f = 0; f < 4; f++)
    p->best[f].cost = DBL_MAX;
  return TP_OK;
}
static int space(unsigned char c) { return c == 32 || (c >= 9 && c <= 13); }
static tp_status tokenize(para *a, const char *s, unsigned char *marks) {
  size_t n = 0;
  TRY(add(a, 0, 0, 0));
  while (*s) {
    while (space(*s))
      s++;
    if (!*s)
      break;
    size_t start = n;
    while (*s && !space(*s)) {
      if ((unsigned char)s[0] == 194 && (unsigned char)s[1] == 173) {
        marks[n] = 1;
        s += 2;
      } else
        a->s[n++] = *s++;
    }
    if (start == n)
      continue;
    a->s[n] = 0;
    if (a->sdk.hyphenate)
      a->sdk.hyphenate(a->sdk.user, a->s + start, marks + start);
    for (size_t i = start + 1; i < n; i++)
      if (marks[i] && (a->s[i] & 192) != 128)
        TRY(add(a, start, i, 1));
    TRY(add(a, start, n, 0));
    n++;
  }
  return TP_OK;
}
static char *slice(para *a, size_t begin, size_t end, int hy) {
  size_t n = end - begin;
  memcpy(a->tmp, a->s + begin, n);
  if (hy)
    a->tmp[n++] = '-';
  a->tmp[n] = 0;
  return a->tmp;
}
static double measure(para *a, const char *s) {
  return a->sdk.measure(a->sdk.user, a->style, s);
}
static int valid(double x) { return x >= 0 && x < 1e8; }
/* One edge per candidate line. Retain the cheapest predecessor for
   each fitness class. Discretionaries reshape the actual fragment. */
static tp_status solve(para *a, double width, tp_layout *out, size_t source) {
  point *p = a->p;
  size_t last = a->n - 1;
  if (!last)
    return TP_OK;
  double sp = measure(a, " ");
  if (!valid(sp) || !sp)
    return TP_METRICS;
  p[0].best[2].cost = 0;
  for (size_t i = 0; i < last; i++) {
    int live = 0;
    for (int f = 0; f < 4; f++)
      live |= p[i].best[f].cost < DBL_MAX;
    if (!live)
      continue;
    size_t begin = p[i].hy ? p[i].end : p[i + 1].start, gaps = 0;
    double words = 0;
    for (size_t j = i + 1; j <= last; j++) {
      /* Cache whole words and prefixes, never reuse them for suffixes. */
      double w = begin == p[j].start ? p[j].cached : -1;
      if (w < 0) {
        w = measure(a, slice(a, begin, p[j].end, p[j].hy));
        if (begin == p[j].start)
          p[j].cached = w;
      }
      if (!valid(w))
        return TP_METRICS;
      double delta = width - words - w - sp * gaps;
      if (delta >= -sp * gaps / 3 - 1e-8) {
        int stretch = delta > 0 && j != last && a->style.justify && gaps;
        double room = delta < 0 ? sp * gaps / 3
                      : stretch ? sp * gaps * .65
                                : width;
        unsigned b = j == last && delta >= 0
                         ? 0
                         : tp_badness(scaled(fabs(delta)), scaled(room));
        if (!stretch && delta > 0 && j != last)
          b = a->style.justify ? 10000
                               : (unsigned)(800 * pow(delta / width, 2));
        int fit = b <= 12 ? 2 : delta < 0 ? 3 : b > 99 ? 0 : 1;
        double gap = sp + ((stretch || delta < 0) && gaps ? delta / gaps : 0);
        for (int f = 0; f < 4; f++) {
          double prev = p[i].best[f].cost;
          if (prev == DBL_MAX)
            continue;
          double cost = prev + (10. + b) * (10. + b) + (p[j].hy ? 2500 : 0) +
                        (p[i].hy ? (p[j].hy     ? 10000
                                    : j == last ? 5000
                                                : 0)
                                 : 0) +
                        (abs(f - fit) > 1 ? 10000 : 0);
          if (cost < p[j].best[fit].cost)
            p[j].best[fit] = (state){cost, i, f, gap, b};
        }
      } else if (!p[j].hy)
        break;
      if (!p[j].hy) {
        words += w;
        gaps++;
        if (j < last)
          begin = p[j + 1].start;
      }
    }
  }
  int f = 0;
  for (int k = 1; k < 4; k++)
    if (p[last].best[k].cost < p[last].best[f].cost)
      f = k;
  if (p[last].best[f].cost == DBL_MAX)
    return TP_OVERFLOW;
  size_t base = out->n;
  for (size_t j = last; j;) {
    state st = p[j].best[f];
    size_t i = st.from;
    ROOM(out, lines);
    tp_line *l = &out->lines[out->n++];
    *l = (tp_line){.source = source,
                   .height = a->style.leading,
                   .style = a->style,
                   .badness = st.bad,
                   .hyphenated = p[j].hy};
    size_t count = 1;
    for (size_t k = i + 1; k < j; k++)
      count += !p[k].hy;
    l->runs = calloc(count, sizeof(tp_run));
    if (!l->runs)
      return TP_MEMORY;
    size_t begin = p[i].hy ? p[i].end : p[i + 1].start;
    double x = 0;
    for (size_t k = i + 1; k <= j; k++)
      if (k == j || !p[k].hy) {
        char *t = copy(slice(a, begin, p[k].end, p[k].hy));
        if (!t)
          return TP_MEMORY;
        double w = measure(a, t);
        l->runs[l->n++] = (tp_run){t, x, w};
        if (!valid(w))
          return TP_METRICS;
        x += w + st.gap;
        if (k < j)
          begin = p[k + 1].start;
      }
    j = i;
    f = st.fit;
  }
  for (size_t i = base, j = out->n - 1; i < j; i++, j--) {
    tp_line t = out->lines[i];
    out->lines[i] = out->lines[j];
    out->lines[j] = t;
  }
  return TP_OK;
}
static tp_status paginate(tp_layout *o, size_t base) {
  size_t n = o->n - base;
  if (!n)
    return TP_OK;
  double h = o->page.height - 2 * o->page.margin;
  tp_line *l = o->lines + base;
  state *dp = calloc(n + 1, sizeof(state));
  if (!dp)
    return TP_MEMORY;
  for (size_t j = 1; j <= n; j++) {
    dp[j].cost = DBL_MAX;
    double used = 0;
    for (size_t i = j; i--;) {
      used += l[i].height;
      if (used > h + 1e-8)
        break;
      double c =
          dp[i].cost + 100 + (j == n ? 0 : 1000 * pow((h - used) / h, 3));
      if (j < n && l[j - 1].source == l[j].source) {
        if (j == i + 1 || l[j - 2].source != l[j].source)
          c += 500;
        if (j + 1 == n || l[j + 1].source != l[j].source)
          c += 500;
        if (l[j - 1].hyphenated)
          c += 50;
      }
      if (c < dp[j].cost)
        dp[j] = (state){.from = i, .cost = c};
    }
    if (dp[j].cost == DBL_MAX) {
      free(dp);
      return TP_OVERFLOW;
    }
  }
  size_t pages = 0;
  for (size_t j = n; j; j = dp[j].from)
    pages++;
  o->pages += pages;
  size_t page = o->pages;
  for (size_t j = n; j; j = dp[j].from) {
    double y = o->page.margin;
    page--;
    for (size_t i = dp[j].from; i < j; i++) {
      l[i].page = page;
      l[i].y = y;
      y += l[i].height;
    }
  }
  free(dp);
  return TP_OK;
}
static tp_status compose(const tp_document *d, tp_sdk sdk, tp_layout *o) {
  tp_page pg = o->page = d->page;
  size_t base = 0;
  if (!valid(pg.margin) || !valid(pg.width) || !valid(pg.height) ||
      pg.width <= 2 * pg.margin || pg.height <= 2 * pg.margin)
    return TP_INVALID;
  for (size_t i = 0; i < d->n; i++) {
    const tp_block *b = d->blocks + i;
    if (b->kind == TP_EJECT) {
      TRY(paginate(o, base));
      base = o->n;
      continue;
    }
    if (b->kind == TP_FIGURE) {
      if (!valid(b->height) || !b->height)
        return TP_INVALID;
      ROOM(o, lines);
      tp_line *l = o->lines + o->n++;
      *l = (tp_line){.height = b->height, .source = i};
      TRY(append(&l->art, &b->art));
      continue;
    }
    tp_style s = b->style;
    if (b->kind != TP_PARAGRAPH || !sdk.measure || !b->text || !valid(s.size) ||
        !s.size || !valid(s.leading) || !s.leading || !valid(s.after))
      return TP_INVALID;
    size_t n = strlen(b->text) + 2, old = o->n;
    para a = {.s = malloc(n), .tmp = malloc(n), .sdk = sdk, .style = s};
    unsigned char *marks = calloc(n, 1);
    tp_status e =
        a.s && a.tmp && marks ? tokenize(&a, b->text, marks) : TP_MEMORY;
    if (!e)
      e = solve(&a, pg.width - 2 * pg.margin, o, i);
    free(a.s);
    free(a.tmp);
    free(a.p);
    free(marks);
    if (e)
      return e;
    if (old < o->n)
      o->lines[o->n - 1].height += s.after;
  }
  return paginate(o, base);
}
tp_status tp_compose(const tp_document *d, tp_sdk sdk, tp_layout *o) {
  if (!d || !o)
    return TP_INVALID;
  tp_layout t = {0};
  tp_status e = compose(d, sdk, &t);
  if (e)
    tp_layout_free(&t);
  else {
    tp_layout_free(o);
    *o = t;
  }
  return e;
}
static tp_status lower(const tp_layout *l, tp_display *d) {
  size_t i = 0;
  for (size_t p = 0; p < l->pages; p++) {
    DRAW(TP_BEGIN, l->page.width, l->page.height);
    while (i < l->n && l->lines[i].page == p) {
      const tp_line *line = l->lines + i++;
      DRAW(TP_SAVE, 0);
      DRAW(TP_MATRIX, 1, 0, 0, 1, l->page.margin, line->y);
      TRY(append(d, &line->art));
      for (size_t j = 0; j < line->n; j++)
        TRY(tp_push(d, (tp_op){.op = TP_TEXT,
                               .v = {line->runs[j].x, line->style.size},
                               .style = line->style,
                               .text = line->runs[j].text}));
      DRAW(TP_RESTORE, 0);
    }
    DRAW(TP_END, 0);
  }
  return i == l->n ? TP_OK : TP_INVALID;
}
tp_status tp_lower(const tp_layout *l, tp_display *d) {
  if (!l || !d)
    return TP_INVALID;
  tp_display t = {0};
  tp_status e = lower(l, &t);
  if (e)
    tp_display_free(&t);
  else {
    tp_display_free(d);
    *d = t;
  }
  return e;
}
tp_status tp_emit(const tp_display *d, tp_sink sink, void *user) {
  if (!d || !sink)
    return TP_INVALID;
  size_t depth = 0;
  int page = 0;
  for (size_t i = 0; i < d->n; i++) {
    const tp_op *o = d->ops + i;
    for (int k = 0; k < 6; k++)
      if (!isfinite(o->v[k]))
        return TP_INVALID;
    if (o->op == TP_BEGIN) {
      if (page || o->v[0] <= 0 || o->v[1] <= 0)
        return TP_INVALID;
      page = 1;
    } else if (!page)
      return TP_INVALID;
    else if (o->op == TP_END) {
      if (depth)
        return TP_INVALID;
      page = 0;
    } else if (o->op == TP_SAVE)
      depth++;
    else if (o->op == TP_RESTORE) {
      if (!depth)
        return TP_INVALID;
      depth--;
    } else if ((unsigned)o->op > TP_TEXT ||
               (o->op == TP_TEXT &&
                (!o->text || !valid(o->style.size) || !o->style.size)))
      return TP_INVALID;
  }
  if (page)
    return TP_INVALID;
  for (size_t i = 0; i < d->n; i++)
    if (sink(user, d->ops + i))
      return TP_OUTPUT;
  return TP_OK;
}

/* A quadratic connector specified by a signed normal offset is converted
   to cubic form. Both endpoints meet their discs along the tangent. */
tp_status tp_graph(tp_display *d, tp_sdk sdk, const tp_node *nodes, size_t n,
                   const tp_edge *edges, size_t m, tp_style style,
                   double weight, uint32_t rgb) {
  if (!d || !sdk.measure || !nodes || (!edges && m) || !valid(weight) ||
      !weight)
    return TP_INVALID;
  for (size_t i = 0; i < n; i++)
    if (!nodes[i].label || !valid(nodes[i].radius) || !nodes[i].radius)
      return TP_INVALID;
  for (size_t i = 0; i < m; i++) {
    tp_edge e = edges[i];
    if (e.from >= n || e.to >= n)
      return TP_INVALID;
    tp_node a = nodes[e.from], b = nodes[e.to];
    double dx = b.x - a.x, dy = b.y - a.y, len = hypot(dx, dy);
    if (len <= a.radius + b.radius)
      return TP_INVALID;
    double cx = a.x + .5 * dx - dy / len * e.bend,
           cy = a.y + .5 * dy + dx / len * e.bend;
    double u = atan2(cy - a.y, cx - a.x), v = atan2(b.y - cy, b.x - cx);
    double x = a.x + a.radius * cos(u), y = a.y + a.radius * sin(u);
    double X = b.x - b.radius * cos(v), Y = b.y - b.radius * sin(v);
    DRAW(TP_MOVE, x, y);
    DRAW(TP_CURVE, (x + 2 * cx) / 3, (y + 2 * cy) / 3, (X + 2 * cx) / 3,
         (Y + 2 * cy) / 3, X, Y);
    TRY(tp_push(d, (tp_op){.op = TP_STROKE, .v = {weight}, .rgb = rgb}));
    double r = fmin(weight * 6, len * .16);
    DRAW(TP_MOVE, X, Y);
    for (int k = -1; k <= 1; k += 2)
      DRAW(TP_LINE, X - r * cos(v + k * .42), Y - r * sin(v + k * .42));
    DRAW(TP_CLOSE, 0);
    TRY(tp_push(d, (tp_op){.op = TP_FILL, .rgb = rgb}));
  }
  for (size_t i = 0; i < n; i++) {
    tp_node a = nodes[i];
    double w = sdk.measure(sdk.user, style, a.label);
    if (!valid(w))
      return TP_METRICS;
    DRAW(TP_CIRCLE, a.x, a.y, a.radius);
    TRY(tp_push(d, (tp_op){.op = TP_FILL, .rgb = a.fill}));
    TRY(tp_push(d, (tp_op){.op = TP_TEXT,
                           .v = {a.x - w / 2, a.y + style.size * .33},
                           .style = style,
                           .text = (char *)a.label}));
  }
  return TP_OK;
}
