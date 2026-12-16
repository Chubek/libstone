#pragma once
/* Source views; Xtl_Loc itself is public (see <xtl.h>). */
#include <stddef.h>

#include "xtl.h"

typedef struct {
    const char *data;
    size_t length;
    const char *filename;
} Xtl_Source;
