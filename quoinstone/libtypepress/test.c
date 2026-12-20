#include "typepress.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
static double mono(void *u, tp_style s, const char *t) {
  (void)u;
  (void)s;
  return strlen(t);
}
static void split(void *u, const char *t, unsigned char *m) {
  (void)u;
  if (!strcmp(t, "abcdef"))
    m[3] = 1;
}
static int count(void *u, const tp_op *o) {
  (void)o;
  (*(int *)u)++;
  return 0;
}
static int fail(void *u, const tp_op *o) {
  (void)o;
  (void)u;
  return 1;
}
int main(void) {
  assert(tp_badness(0, 0) == 0 && tp_badness(1, 0) == 10000 &&
         tp_badness(10, 10) == 100 && tp_badness(100, 1) == 10000);
  tp_sdk sdk = {NULL, mono, split};
  tp_document d = {.page = {6, 6, 1}};
  tp_layout l = {0};
  tp_display list = {0};
  tp_style style = {0, 1, 2, 0, 0, 1};
  assert(!tp_paragraph(&d, style, "abcdef"));
  assert(!tp_eject(&d));
  assert(!tp_paragraph(&d, style,
                       "abc\xc2\xad"
                       "def"));
  assert(!tp_compose(&d, sdk, &l));
  assert(l.n == 4 && l.pages == 2);
  assert(!strcmp(l.lines[0].runs[0].text, "abc-") &&
         !strcmp(l.lines[3].runs[0].text, "def"));
  d.page.width = 8;
  assert(!tp_compose(&d, sdk, &l));
  assert(l.n == 2 && !strcmp(l.lines[1].runs[0].text, "abcdef"));
  d.page.width = 3;
  assert(tp_compose(&d, sdk, &l) == TP_OVERFLOW && l.n == 2);
  tp_document_free(&d);
  l.lines[0].style.rgb = 123;
  assert(!tp_lower(&l, &list));
  tp_layout_free(&l);
  assert(list.ops[3].style.rgb == 123);
  int n = 0;
  assert(!tp_emit(&list, count, &n) && n == (int)list.n);
  assert(tp_emit(&list, fail, NULL) == TP_OUTPUT);
  list.ops[1].op = TP_RESTORE;
  assert(tp_emit(&list, count, &n) == TP_INVALID);
  tp_display_free(&list);
  d.page = (tp_page){9, 6, 1};
  assert(!tp_paragraph(&d, style, "aa  bb cc dd ee ff gg hh"));
  assert(!tp_compose(&d, sdk, &l));
  assert(l.n == 4 && l.pages == 2 && l.lines[0].runs[1].x == 5);
  tp_layout_free(&l);
  tp_document_free(&d);
  puts("Core checks passed");
}
