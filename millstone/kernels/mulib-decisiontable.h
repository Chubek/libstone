/* First-match decision table with bitmask conditions.
 * Define MULIB_IMPL_DECISIONTABLE in exactly one C translation unit.
 * See manual/mulib-decisiontable.md for scope and ownership.
 */
#ifndef MULIB_DECISIONTABLE_H
#define MULIB_DECISIONTABLE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t required,forbidden;int32_t action;} mulib_decisiontable_rule;
int mulib_decisiontable_eval(const mulib_decisiontable_rule *r,size_t n,uint64_t facts,int32_t *action);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_DECISIONTABLE) && !defined(MULIB_DECISIONTABLE_IMPLEMENTED)
#define MULIB_DECISIONTABLE_IMPLEMENTED
int mulib_decisiontable_eval(const mulib_decisiontable_rule *r,size_t n,uint64_t facts,int32_t *action){
    if(!r||!action)return 0;
    for(size_t i=0;i<n;i++)if(r[i].required&r[i].forbidden)return 0;
    for(size_t i=0;i<n;i++)if((facts&r[i].required)==r[i].required&&!(facts&r[i].forbidden)){
        *action=r[i].action;
        return 1;
    }
    return 0;
}
#endif
