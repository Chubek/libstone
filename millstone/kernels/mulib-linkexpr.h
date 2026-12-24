
/** @file mulib-linkexpr.h
 * @brief Checked unsigned binary linker expression operator.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_LINKEXPR_H
#define MULIB_LINKEXPR_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_linkexpr_eval(char op,uint64_t a,uint64_t b,uint64_t *r){if(!r)return 0;switch(op){case 43:if(b>UINT64_MAX-a)return 0;*r=a+b;break;case 45:if(b>a)return 0;*r=a-b;break;case 42:if(a&&b>UINT64_MAX/a)return 0;*r=a*b;break;case 47:if(!b)return 0;*r=a/b;break;case 38:*r=a&b;break;case 124:*r=a|b;break;default:return 0;}return 1;}
#ifdef __cplusplus
}
#endif
#endif
