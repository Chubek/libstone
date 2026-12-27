/** @file mulib-wit-schema.h
 * @brief WIT flat record parser. Define MULIB_IMPL_RECORD_IDL.
 * See mulib-record-idl.h for ownership, limits and compatibility checks. */
#ifndef MULIB_WIT_SCHEMA_H
#define MULIB_WIT_SCHEMA_H
#include "mulib-record-idl.h"
static inline int mulib_wit_schema_parse(const char *source,size_t size,
 mulib_record_schema_t*out,mulib_record_idl_error_t*error){
 return mulib_record_idl_parse(MULIB_RECORD_WIT,source,size,out,error);
}
#endif
