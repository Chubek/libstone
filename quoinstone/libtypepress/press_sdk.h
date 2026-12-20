#ifndef PRESS_SDK_H
#define PRESS_SDK_H
#include "typepress.h"
typedef struct press press;
press *press_open(const char *dictionary);
void press_close(press *);
tp_sdk press_metrics(press *);
tp_status press_write(press *, const tp_display *, const char *filename);
#endif
