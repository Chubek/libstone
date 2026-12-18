/** @file mulib-typeinfer.h
 * @brief Umbrella for type inference, analysis, and type-directed synthesis.
 * Define MULIB_IMPL_TYPEINFER for the status descriptions. Each algorithm
 * retains its own implementation switch.
 */
#include "mulib-typeinfer-core.h"
#include "mulib-typeinfer-bidirectional.h"
#include "mulib-typeinfer-flow.h"
#include "mulib-typeinfer-hm.h"
#include "mulib-typeinfer-inhabit.h"
#include "mulib-typeinfer-subtype.h"
#include "mulib-typeinfer-unify.h"

#ifndef MULIB_TYPEINFER_H
#define MULIB_TYPEINFER_H
#ifdef __cplusplus
extern "C" {
#endif

/** Return a static description of a family status, including unknown values. */
const char *mulib_typeinfer_status_string(mulib_typeinfer_status_t status);

#ifdef __cplusplus
}
#endif
#endif /* MULIB_TYPEINFER_H */

#if defined(MULIB_IMPL_TYPEINFER) && !defined(MULIB_TYPEINFER_IMPLEMENTED)
#define MULIB_TYPEINFER_IMPLEMENTED

const char *mulib_typeinfer_status_string(mulib_typeinfer_status_t status)
{
    switch (status) {
    case MULIB_TYPEINFER_OK: return "success";
    case MULIB_TYPEINFER_INVALID: return "invalid input";
    case MULIB_TYPEINFER_LIMIT: return "resource limit exceeded";
    case MULIB_TYPEINFER_OOM: return "out of memory";
    case MULIB_TYPEINFER_UNBOUND: return "unbound name";
    case MULIB_TYPEINFER_MISMATCH: return "type mismatch";
    case MULIB_TYPEINFER_OCCURS: return "infinite type";
    case MULIB_TYPEINFER_NEEDS_ANNOTATION: return "type annotation required";
    case MULIB_TYPEINFER_NO_SOLUTION: return "no solution";
    default: return "unknown type inference status";
    }
}

#endif /* implementation */
