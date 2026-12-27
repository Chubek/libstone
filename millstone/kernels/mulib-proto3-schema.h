/** @file mulib-proto3-schema.h
 * @brief Proto3 single-message scalar field and reservation parser. Define MULIB_IMPL_RECORD_IDL.
 * See mulib-record-idl.h for ownership, limits and compatibility checks. */
#ifndef MULIB_PROTO3_SCHEMA_H
#define MULIB_PROTO3_SCHEMA_H
#include "mulib-record-idl.h"
static inline int mulib_proto3_schema_parse(const char *source,size_t size,
 mulib_record_schema_t*out,mulib_record_idl_error_t*error){
 return mulib_record_idl_parse(MULIB_RECORD_PROTO3,source,size,out,error);
}
#endif
