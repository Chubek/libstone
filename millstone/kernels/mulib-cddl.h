/** @file mulib-cddl.h
 * @brief A CDDL fixed-map subset: scalar entries, optional fields, and
 * validation of the JSON projection. Define MULIB_IMPL_RECORD_IDL;
 * for validation also MULIB_IMPL_CDDL and the JSON dependencies. */
#ifndef MULIB_CDDL_H
#define MULIB_CDDL_H
#include "mulib-record-idl.h"
#include "mulib-json.h"
static inline int mulib_cddl_parse(const char *source,size_t size,
 mulib_record_schema_t*out,mulib_record_idl_error_t*error){
 return mulib_record_idl_parse(MULIB_RECORD_CDDL,source,size,out,error);
}
#ifdef __cplusplus
extern "C" {
#endif
/* 1 matches; 0 doesn't; -1 invalid record or unsupported projection
 * (bytes, explicit float formats, numbers outside exact integer range).
 * Missing/extra names must obey fixed map membership. */
int mulib_cddl_validate_json(const mulib_record_schema_t *schema,const mulib_json_t *value);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_CDDL) && !defined(MULIB_CDDL_IMPLEMENTED)
#define MULIB_CDDL_IMPLEMENTED
#include <string.h>
#include <math.h>
static int mulib_cddl_primitive_(const char*t,const mulib_json_t*v){
 if(!strcmp(t,"any"))return 1;
 mulib_json_type ty=mulib_json_typeof(v);
 if(!strcmp(t,"tstr")||!strcmp(t,"text"))return ty==MULIB_JSON_STRING;
 if(!strcmp(t,"bool"))return ty==MULIB_JSON_BOOL;
 if(!strcmp(t,"null")||!strcmp(t,"nil"))return ty==MULIB_JSON_NULL;
 if(ty!=MULIB_JSON_NUMBER)return 0;
 double x=mulib_json_numeric(v);
 if(!strcmp(t,"number"))return isfinite(x);
 if(!isfinite(x)||floor(x)!=x)return 0;
 if(fabs(x)>9007199254740991.0)return -1;
 if(!strcmp(t,"int"))return 1;
 if(!strcmp(t,"uint"))return x>=0;
 return x<0; /* nint only, enforced before evaluation */
}
int mulib_cddl_validate_json(const mulib_record_schema_t*s,const mulib_json_t*v){
 if(!v||!mulib_record_schema_check(s)||s->dialect!=MULIB_RECORD_CDDL)return -1;
 static const char*const types[]={"any","bool","null","nil","tstr","text","number","int","uint","nint",NULL};
 for(size_t i=0;i<s->field_count;i++){
   const mulib_record_field_t*f=&s->fields[i];int known=0;
   for(size_t j=0;types[j];j++)if(!strcmp(types[j],f->type))known=1;
   if(!known||(f->flags!=MULIB_RECORD_REQUIRED&&f->flags!=MULIB_RECORD_OPTIONAL))return -1;
 }
 if(mulib_json_typeof(v)!=MULIB_JSON_OBJECT)return 0;
 for(size_t i=0;i<s->field_count;i++){
   const mulib_record_field_t*f=&s->fields[i];const mulib_json_t*x=mulib_json_get(v,f->name);
   if(!x){if(f->flags&MULIB_RECORD_REQUIRED)return 0;continue;}
   int rc=mulib_cddl_primitive_(f->type,x);if(rc!=1)return rc;
 }
 for(size_t i=0;i<mulib_json_size(v);i++){
   size_t n;const char*k=mulib_json_key(v,i,&n);int known=0;
   for(size_t j=0;j<s->field_count;j++)if(strlen(s->fields[j].name)==n&&!memcmp(k,s->fields[j].name,n))known=1;
   if(!known)return 0;
 }return 1;
}
#endif
