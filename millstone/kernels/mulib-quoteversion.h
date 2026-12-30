/* Validate a captured quote against product version, policy version and expiry.
 * Define MULIB_IMPL_QUOTEVERSION in exactly one C translation unit.
 * See manual/mulib-quoteversion.md for scope and ownership.
 */
#ifndef MULIB_QUOTEVERSION_H
#define MULIB_QUOTEVERSION_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t sku,price,policy,expires;} mulib_quoteversion_quote;
int mulib_quoteversion_valid(mulib_quoteversion_quote q,uint64_t sku,uint64_t price,uint64_t policy,uint64_t now);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_QUOTEVERSION) && !defined(MULIB_QUOTEVERSION_IMPLEMENTED)
#define MULIB_QUOTEVERSION_IMPLEMENTED
int mulib_quoteversion_valid(mulib_quoteversion_quote q,uint64_t sku,uint64_t price,uint64_t policy,uint64_t now){
    return q.sku&&q.price&&q.policy&&q.sku==sku&&q.price==price&&q.policy==policy&&now<q.expires;
}
#endif
