/* Evaluate conjunction of signed integer field predicates.
 * Define MULIB_IMPL_RULEMATCH in exactly one C translation unit.
 * See manual/mulib-rulematch.md for scope and ownership.
 */
#ifndef MULIB_RULEMATCH_H
#define MULIB_RULEMATCH_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef enum {mulib_rulematch_EQ,mulib_rulematch_NE,mulib_rulematch_LT,mulib_rulematch_LE,mulib_rulematch_GT,mulib_rulematch_GE} mulib_rulematch_op;
typedef struct {size_t field;mulib_rulematch_op op;int64_t value;} mulib_rulematch_pred;
int mulib_rulematch_eval(const mulib_rulematch_pred *p,size_t n,const int64_t *fields,size_t nf,int *matched);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_RULEMATCH) && !defined(MULIB_RULEMATCH_IMPLEMENTED)
#define MULIB_RULEMATCH_IMPLEMENTED
int mulib_rulematch_eval(const mulib_rulematch_pred *p,size_t n,const int64_t *fields,size_t nf,int *matched){
    if(!p||!fields||!matched)return 0;
    int m=1;
    for(size_t i=0;i<n;i++){
        if(p[i].field>=nf||p[i].op<mulib_rulematch_EQ||p[i].op>mulib_rulematch_GE)return 0;
        int64_t a=fields[p[i].field],b=p[i].value;
        switch(p[i].op){
            case mulib_rulematch_EQ:m&=a==b;
            break;
            case mulib_rulematch_NE:m&=a!=b;
            break;
            case mulib_rulematch_LT:m&=a<b;
            break;
            case mulib_rulematch_LE:m&=a<=b;
            break;
            case mulib_rulematch_GT:m&=a>b;
            break;
            case mulib_rulematch_GE:m&=a>=b;
            break;
        }
    }
    *matched=m;
    return 1;
}
#endif
