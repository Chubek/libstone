#include "press_sdk.h"
#include <stdlib.h>
#include <string.h>
/* Tcl 8.6 ABI. One document per command, released by interpreter. */
typedef struct Tcl_Interp Tcl_Interp;
typedef struct Tcl_Obj Tcl_Obj;
typedef struct Tcl_Command_ *Tcl_Command;
extern Tcl_Command Tcl_CreateObjCommand(Tcl_Interp *, const char *,
                                        int (*)(void *, Tcl_Interp *, int,
                                                Tcl_Obj *const[]),
                                        void *, void (*)(void *));
extern char *Tcl_GetString(Tcl_Obj *);
extern int Tcl_GetDoubleFromObj(Tcl_Interp *, Tcl_Obj *, double *);
extern int Tcl_GetIntFromObj(Tcl_Interp *, Tcl_Obj *, int *);
extern void Tcl_SetObjResult(Tcl_Interp *, Tcl_Obj *);
extern Tcl_Obj *Tcl_NewStringObj(const char *, int);
extern Tcl_Obj *Tcl_NewIntObj(int);
static void release(void *d) {
  tp_document_free(d);
  free(d);
}
static int command(void *data, Tcl_Interp *ip, int n, Tcl_Obj *const v[]) {
  tp_document *d = data;
  const char *cmd = n > 1 ? Tcl_GetString(v[1]) : "";
  tp_status e = TP_INVALID;
  if (!strcmp(cmd, "reset") && n == 2) {
    tp_document_free(d);
    d->page = (tp_page){612, 792, 54};
    return 0;
  }
  if (!strcmp(cmd, "paragraph") && n == 4) {
    double z;
    if (Tcl_GetDoubleFromObj(ip, v[2], &z))
      return 1;
    if (z > 0 && z <= 300)
      e = tp_paragraph(d, (tp_style){0, z, z * 1.5, 10, 0x163546, 1},
                       Tcl_GetString(v[3]));
  } else if (!strcmp(cmd, "page") && n == 2)
    e = tp_eject(d);
  else if (!strcmp(cmd, "badness") && n == 4) {
    int t, s;
    if (Tcl_GetIntFromObj(ip, v[2], &t) || Tcl_GetIntFromObj(ip, v[3], &s))
      return 1;
    Tcl_SetObjResult(ip, Tcl_NewIntObj(tp_badness(t, s)));
    return 0;
  } else if (!strcmp(cmd, "arrow") && n == 7) {
    double a[5];
    for (int i = 0; i < 5; i++)
      if (Tcl_GetDoubleFromObj(ip, v[i + 2], a + i))
        return 1;
    tp_display art = {0};
    e = tp_arrow(&art, a[0], a[1], a[2], a[3], 2, 0x00786f);
    if (!e)
      e = tp_figure(d, a[4], &art);
    tp_display_free(&art);
  } else if (!strcmp(cmd, "write") && n == 3) {
    press *p = press_open(NULL);
    tp_layout l = {0};
    tp_display list = {0};
    e = p ? tp_compose(d, press_metrics(p), &l) : TP_MEMORY;
    if (!e)
      e = tp_lower(&l, &list);
    if (!e)
      e = press_write(p, &list, Tcl_GetString(v[2]));
    tp_display_free(&list);
    tp_layout_free(&l);
    press_close(p);
  } else {
    Tcl_SetObjResult(
        ip, Tcl_NewStringObj("tp reset | paragraph size text | page | arrow x "
                             "y X Y height | badness t s | write filename",
                             -1));
    return 1;
  }
  if (e) {
    Tcl_SetObjResult(ip, Tcl_NewIntObj(e));
    return 1;
  }
  return 0;
}
int Typepress_Init(Tcl_Interp *ip) {
  tp_document *d = calloc(1, sizeof *d);
  if (!d)
    return 1;
  d->page = (tp_page){612, 792, 54};
  if (!Tcl_CreateObjCommand(ip, "tp", command, d, release)) {
    free(d);
    return 1;
  }
  return 0;
}
