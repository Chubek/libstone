/* addzero — C11 ABI declaration for the 8-bit add-zero IR.

   This header is a declaration only; it has no implementation. The
   authoritative semantics of every operation live in addzero.sem.json, and the
   executable pipeline lives in contracts/schedule.json. */

#ifndef DYNAMO_ADDZERO_H
#define DYNAMO_ADDZERO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* (Add 8 (Var 8 "a") (Var 8 "b")) */
uint8_t addzero_add(uint8_t a, uint8_t b);

/* (Xor 8 (Var 8 "a") (Var 8 "b")) */
uint8_t addzero_xor(uint8_t a, uint8_t b);

#ifdef __cplusplus
}
#endif

#endif /* DYNAMO_ADDZERO_H */
