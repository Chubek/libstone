#include "press_sdk.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#define INK 0x132f40
#define TEAL 0x00786f
#define GOLD 0xe89939
#define PALE 0xe7f3ef
#define CHECK(e)                                                               \
  do {                                                                         \
    int status = (e);                                                          \
    if (status) {                                                              \
      fprintf(stderr, "line %d, status %d\n", __LINE__, status);               \
      exit(1);                                                                 \
    }                                                                          \
  } while (0)
#define OP(k, ...) CHECK(tp_push(&a, (tp_op){.op = k, .v = {__VA_ARGS__}}))
#define FILL(c) CHECK(tp_push(&a, (tp_op){.op = TP_FILL, .rgb = c}))
#define LABEL(x, y, t, f, z, c)                                                \
  CHECK(tp_push(&a, (tp_op){.op = TP_TEXT,                                     \
                            .v = {x, y},                                       \
                            .text = t,                                         \
                            .style = {.face = f, .size = z, .rgb = c}}))
#define FIG(h)                                                                 \
  do {                                                                         \
    CHECK(tp_figure(&doc, h, &a));                                             \
    tp_display_free(&a);                                                       \
  } while (0)
int main(int argc, char **argv) {
  press *sdk = press_open(argc > 1 ? argv[1] : NULL);
  if (!sdk)
    return 1;
  tp_document doc = {.page = {600, 790, 48}};
  tp_display a = {0}, list = {0};
  tp_layout layout = {0};
  OP(TP_RECT, 0, 0, 26, 6);
  FILL(GOLD);
  LABEL(36, 7, "TYPEPRESS    /    DESIGN NOTES", 2, 10, TEAL);
  LABEL(439, 7, "01   /   01", 3, 10, INK);
  FIG(25);
  CHECK(tp_paragraph(&doc, (tp_style){0, 35, 51, 3, INK, 0},
                     "The shape of a line"));
  tp_style body = {0, 13, 20, 16, INK, 1};
  CHECK(tp_paragraph(
      &doc, body,
      "A typesetter can make a line fit by widening its spaces. But each "
      "choice changes where the next line begins. Typepress compares paths "
      "through the whole paragraph before it places the first word."));
  OP(TP_RECT, 0, 0, 504, 219);
  FILL(INK);
  LABEL(19, 26, "01    /    THE COST OF STRETCH", 2, 10, 0x93d9ce);
  LABEL(19, 49, "Badness grows with the cube of the adjustment ratio.", 0, 12,
        0xffffff);
  for (int i = 0; i < 3; i++) {
    double y = 181 - 54 * i;
    double line[] = {54, y, 480, y};
    CHECK(tp_plot(&a, line, 2, .6, 0x547080));
    char buf[20];
    snprintf(buf, sizeof buf, "%3d", 400 * i);
    LABEL(19, y + 3, buf, 3, 10, 0xffffff);
  }
  double xy[202];
  for (int i = 0; i <= 100; i++) {
    xy[2 * i] = 54 + 4.26 * i;
    xy[2 * i + 1] = 181 - .135 * tp_badness(i * 200, 10000);
  }
  CHECK(tp_plot(&a, xy, 101, 2.4, 0x93d9ce));
  for (int i = 0; i <= 100; i += 25) {
    OP(TP_CIRCLE, xy[2 * i], xy[2 * i + 1], 3.7);
    FILL(GOLD);
    char buf[12];
    snprintf(buf, sizeof buf, "%.1f", i * .02);
    LABEL(xy[2 * i] - 9, 201, buf, 3, 10, 0xffffff);
  }
  FIG(241);
  LABEL(0, 12, "02    /    FROM WORDS TO MARKS", 2, 11, TEAL);
  const char *titles[] = {"Document", "Layout", "Display list"},
             *detail[] = {"Text and figures", "Lines and pages",
                          "Paths and runs"};
  for (int i = 0; i < 3; i++) {
    double x = i * 182;
    OP(TP_RECT, x, 30, 140, 62);
    FILL(PALE);
    LABEL(x + 10, 55, (char *)titles[i], 2, 14, INK);
    LABEL(x + 10, 76, (char *)detail[i], 1, 11, TEAL);
    if (i < 2)
      CHECK(tp_arrow(&a, x + 146, 61, x + 176, 61, 2, TEAL));
  }
  OP(TP_MOVE, 434, 92);
  OP(TP_CURVE, 434, 131, 70, 131, 70, 92);
  CHECK(tp_push(&a, (tp_op){.op = TP_STROKE, .v = {1.4}, .rgb = GOLD}));
  CHECK(tp_arrow(&a, 72, 103, 70, 93, 1.6, GOLD));
  LABEL(169, 139, "Revise the source and reflow", 4, 11, INK);
  FIG(159);
  CHECK(tp_paragraph(
      &doc, body,
      "The SDK measures each candidate fragment with the same font it uses to "
      "paint the page. A discretionary hyphen takes up space only when the "
      "line ends there. Change the measure or the font and the optimizer can "
      "choose a different route."));
  OP(TP_RECT, 0, 3, 504, 1);
  FILL(TEAL);
  LABEL(0, 22, "LIBTYPEPRESS    /    C11", 3, 10, INK);
  LABEL(362, 22, "PDF   +   PS   +   SVG", 3, 10, INK);
  FIG(26);
  CHECK(tp_compose(&doc, press_metrics(sdk), &layout));
  fprintf(stderr, "%zu pages, %zu boxes\n", layout.pages, layout.n);
  CHECK(tp_lower(&layout, &list));
  CHECK(press_write(sdk, &list, "specimen.pdf"));
  CHECK(press_write(sdk, &list, "specimen.ps"));
  CHECK(press_write(sdk, &list, "specimen.svg"));
  tp_layout_free(&layout);
  tp_document_free(&doc);
  tp_display_free(&list);
  press_close(sdk);
}
