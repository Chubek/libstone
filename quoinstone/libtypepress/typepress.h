#ifndef TYPEPRESS_H
#define TYPEPRESS_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef enum {
  TP_OK,
  TP_MEMORY,
  TP_INVALID,
  TP_METRICS,
  TP_OVERFLOW,
  TP_OUTPUT
} tp_status;
typedef struct {
  double width, height, margin;
} tp_page;
typedef struct {
  unsigned face;
  double size, leading, after;
  uint32_t rgb;
  int justify;
} tp_style;
typedef enum {
  TP_BEGIN,
  TP_END,
  TP_SAVE,
  TP_RESTORE,
  TP_MATRIX,
  TP_MOVE,
  TP_LINE,
  TP_CURVE,
  TP_CLOSE,
  TP_RECT,
  TP_CIRCLE,
  TP_CLIP,
  TP_FILL,
  TP_STROKE,
  TP_TEXT
} tp_opcode;
typedef struct {
  tp_opcode op;
  double v[6];
  uint32_t rgb;
  tp_style style;
  char *text;
} tp_op;
typedef struct {
  tp_op *ops;
  size_t n, cap;
} tp_display;
typedef enum { TP_PARAGRAPH, TP_FIGURE, TP_EJECT } tp_kind;
typedef struct {
  tp_kind kind;
  tp_style style;
  char *text;
  double height;
  tp_display art;
} tp_block;
typedef struct {
  tp_page page;
  tp_block *blocks;
  size_t n, cap;
} tp_document;
typedef struct {
  char *text;
  double x, width;
} tp_run;
typedef struct {
  size_t source, page;
  double y, height;
  tp_style style;
  tp_run *runs;
  size_t n;
  tp_display art;
  int hyphenated;
  unsigned badness;
} tp_line;
typedef struct {
  tp_page page;
  tp_line *lines;
  size_t n, cap, pages;
} tp_layout;
/* Text is UTF-8. Measure exactly as drawn. Mark allowed UTF-8 byte
   offsets with 1, preserving existing soft hyphens, in an array of
   strlen(word)+1 bytes. */
typedef struct {
  void *user;
  double (*measure)(void *, tp_style, const char *);
  void (*hyphenate)(void *, const char *, unsigned char *);
} tp_sdk;
typedef int (*tp_sink)(void *, const tp_op *);
tp_status tp_paragraph(tp_document *, tp_style, const char *);
tp_status tp_figure(tp_document *, double height, const tp_display *);
tp_status tp_eject(tp_document *);
tp_status tp_push(tp_display *, tp_op);
tp_status tp_arrow(tp_display *, double, double, double, double, double,
                   uint32_t);
tp_status tp_plot(tp_display *, const double *xy, size_t points, double weight,
                  uint32_t);
typedef struct {
  double x, y, radius;
  uint32_t fill;
  const char *label;
} tp_node;
typedef struct {
  size_t from, to;
  double bend;
} tp_edge;
tp_status tp_graph(tp_display *, tp_sdk, const tp_node *, size_t,
                   const tp_edge *, size_t, tp_style, double, uint32_t);
unsigned tp_badness(int, int);
tp_status tp_compose(const tp_document *, tp_sdk, tp_layout *);
tp_status tp_lower(const tp_layout *, tp_display *);
tp_status tp_emit(const tp_display *, tp_sink, void *);
void tp_document_free(tp_document *);
void tp_layout_free(tp_layout *);
void tp_display_free(tp_display *);
#ifdef __cplusplus
}
#endif
#endif
