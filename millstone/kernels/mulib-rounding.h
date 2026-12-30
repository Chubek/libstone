/* Integer ratio rounding with explicit signed tie rules.
 * Define MULIB_IMPL_ROUNDING in exactly one C translation unit.
 * See manual/mulib-rounding.md for scope and ownership.
 */
#ifndef MULIB_ROUNDING_H
#define MULIB_ROUNDING_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef enum { mulib_rounding_FLOOR, mulib_rounding_CEIL, mulib_rounding_TRUNC, mulib_rounding_AWAY, mulib_rounding_HALF_UP, mulib_rounding_HALF_DOWN, mulib_rounding_HALF_EVEN, mulib_rounding_EXACT } mulib_rounding_mode;
int mulib_rounding_div(int64_t n,int64_t d,mulib_rounding_mode m,int64_t *out);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_ROUNDING) && !defined(MULIB_ROUNDING_IMPLEMENTED)
#define MULIB_ROUNDING_IMPLEMENTED
int mulib_rounding_div(int64_t n,int64_t d,mulib_rounding_mode m,int64_t *out) {
    if(!out||d<=0||m<mulib_rounding_FLOOR||m>mulib_rounding_EXACT)return 0;
    int64_t q=n/d,r=n%d, u=r<0?-r:r;
    int inc=0;
    if(r){
        switch(m){
            case mulib_rounding_FLOOR:inc=r<0;
            break;
            case mulib_rounding_CEIL:inc=r>0;
            break;
            case mulib_rounding_AWAY:inc=1;
            break;
            case mulib_rounding_HALF_UP:inc=u>d-u||(u==d-u&&r>0);
            break;
            case mulib_rounding_HALF_DOWN:inc=u>d-u||(u==d-u&&r<0);
            break;
            case mulib_rounding_HALF_EVEN:inc=u>d-u||(u==d-u&&q%2!=0);
            break;
            case mulib_rounding_EXACT:return 0;
            default:break;
        }
    }
    *out=q+(inc?(r>0?1:-1):0);
    return 1;
}
#endif
