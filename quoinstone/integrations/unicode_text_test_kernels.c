/* Standalone test support only: do not link alongside document/kernels.c. */
#define MULIB_IMPL_DYNLOAD
#define MULIB_IMPL_UTF8
#define MULIB_IMPL_UNIPROC
#define MULIB_IMPL_BIDI
#define MULIB_IMPL_UNIBREAK
#include <mulib-bidi.h>
#include <mulib-unibreak.h>
