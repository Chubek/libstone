/** @file mulib-thrift-idl.h
 * @brief Thrift struct field parser. Define MULIB_IMPL_RECORD_IDL.
 * See mulib-record-idl.h for ownership, limits and compatibility checks. */
#ifndef MULIB_THRIFT_IDL_H
#define MULIB_THRIFT_IDL_H
#include "mulib-record-idl.h"
static inline int mulib_thrift_idl_parse(const char *source,size_t size,
 mulib_record_schema_t*out,mulib_record_idl_error_t*error){
 return mulib_record_idl_parse(MULIB_RECORD_THRIFT,source,size,out,error);
}
#endif
