#include "press_sdk.h"
int main(void) {
  press *p = press_open(NULL);
  if (!p)
    return 1;
  tp_node nodes[] = {
      {55, 105, 38, 0x153648, "Input"}, {194, 48, 41, 0x00786f, "Layout"},
      {194, 162, 41, 0x00786f, "Edit"}, {338, 105, 41, 0x153648, "Paint"},
      {474, 48, 34, 0x89501a, "PDF"},   {474, 162, 34, 0x89501a, "SVG"}};
  tp_edge edges[] = {{0, 1, -32}, {1, 2, 34},  {2, 1, 34},
                     {1, 3, -32}, {3, 4, -32}, {3, 5, 32}};
  tp_display a = {0};
  tp_status e = tp_push(&a, (tp_op){.op = TP_BEGIN, .v = {530, 215}});
  if (!e)
    e = tp_graph(&a, press_metrics(p), nodes, 6, edges, 6,
                 (tp_style){2, 13, 16, 0, 0xffffff, 0}, 2, 0x647987);
  if (!e)
    e = tp_push(&a, (tp_op){.op = TP_END});
  if (!e)
    e = press_write(p, &a, "graph.svg");
  tp_display_free(&a);
  press_close(p);
  return e;
}
