/** @file mulib-asn1-schema.h
 * @brief ASN.1 module containing one SEQUENCE schema. Define MULIB_IMPL_RECORD_IDL.
 * See mulib-record-idl.h for ownership, limits and compatibility checks. */
#ifndef MULIB_ASN1_SCHEMA_H
#define MULIB_ASN1_SCHEMA_H
#include "mulib-record-idl.h"
static inline int mulib_asn1_schema_parse(const char *source,size_t size,
 mulib_record_schema_t*out,mulib_record_idl_error_t*error){
 return mulib_record_idl_parse(MULIB_RECORD_ASN1,source,size,out,error);
}
#endif
