/** @file mulib-avro-schema.h
 * @brief Reflect a standalone flat Avro record schema (primitive fields,
 * arrays of primitives, two-way nullable unions and checked defaults).
 * Define MULIB_IMPL_AVRO_SCHEMA, MULIB_IMPL_RECORD_IDL, JSON dependencies. */
#ifndef MULIB_AVRO_SCHEMA_H
#define MULIB_AVRO_SCHEMA_H
#include "mulib-record-idl.h"
#include "mulib-json.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Fails atomically, rejects unsupported aliases, logical types and named
 * dependencies rather than silently erasing them. */
int mulib_avro_schema_parse(const char *source,size_t length,
 mulib_record_schema_t *out,mulib_record_idl_error_t *error);
/* Writer and reader must designate the same named record. Supports Avro
 * primitive promotions, also within arrays and across nullable unions.
 * Compatibility requires a reader match for every possible writer branch. */
mulib_record_compat_t mulib_avro_schema_resolve(const mulib_record_schema_t *writer,
 const mulib_record_schema_t *reader,mulib_record_compat_error_t *error);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_AVRO_SCHEMA) && !defined(MULIB_AVRO_SCHEMA_IMPLEMENTED)
#define MULIB_AVRO_SCHEMA_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <float.h>
static int mulib_avros_text_(const mulib_json_t*v,const char*s){
 size_t n;const char*p=mulib_json_text(v,&n);return p&&n==strlen(s)&&!memcmp(p,s,n);
}
static int mulib_avros_copy_(const mulib_json_t*v,char*out,size_t cap){
 size_t n;const char*p=mulib_json_text(v,&n);if(!p||n>=cap||memchr(p,0,n))return 0;
 memcpy(out,p,n);out[n]=0;return 1;
}
static int mulib_avros_name_(const char*s,int dotted,int empty){
 if(!*s)return empty;
 int first=1;
 for(;*s;s++){
   unsigned char c=(unsigned char)*s;
   if(dotted&&c=='.'&&!first){first=1;continue;}
   if((c>='A'&&c<='Z')||(c>='a'&&c<='z')||c=='_'||(!first&&c>='0'&&c<='9')){first=0;continue;}
   return 0;
 }return !first;
}
static int mulib_avros_keys_(const mulib_json_t*v,const char*const*keys){
 if(mulib_json_typeof(v)!=MULIB_JSON_OBJECT)return 0;
 for(size_t i=0;i<mulib_json_size(v);i++){
   size_t n;const char*p=mulib_json_key(v,i,&n);int known=0;
   for(size_t j=0;keys[j];j++)if(n==strlen(keys[j])&&!memcmp(p,keys[j],n)){known=1;break;}
   if(!known)return 0;
 }return 1;
}
static int mulib_avros_primitive_(const mulib_json_t*v,char*out,size_t cap){
  static const char*const primitive_keys[]={"type",NULL};
  static const char*const types[]={"null","boolean","int","long","float","double","bytes","string",NULL};
  if(mulib_json_typeof(v)==MULIB_JSON_OBJECT){
    if(!mulib_avros_keys_(v,primitive_keys))return 0;
    v=mulib_json_get(v,"type");
  }
  for(size_t i=0;types[i];i++){
    if(!mulib_avros_text_(v,types[i]))continue;
    if(strlen(types[i])>=cap)return 0;
    strcpy(out,types[i]);return 1;
  }
  return 0;
}
static int mulib_avros_type_(const mulib_json_t*v,mulib_record_field_t*f){
 f->flags=MULIB_RECORD_REQUIRED;
 if(mulib_avros_primitive_(v,f->type,sizeof(f->type)))return 1;
 if(mulib_json_typeof(v)==MULIB_JSON_ARRAY&&mulib_json_size(v)==2){
   const mulib_json_t*a=mulib_json_at(v,0),*b=mulib_json_at(v,1);
    char first[32],second[32];
    if(!mulib_avros_primitive_(a,first,sizeof(first))||!mulib_avros_primitive_(b,second,sizeof(second)))return 0;
    int first_null=!strcmp(first,"null"),second_null=!strcmp(second,"null");
    if(first_null==second_null)return 0;
    strcpy(f->type,first);strcat(f->type,"|");strcat(f->type,second);
   f->flags|=MULIB_RECORD_NULLABLE;return 1;
 }
 static const char*const keys[]={"type","items",NULL};
 if(mulib_avros_keys_(v,keys)&&mulib_avros_text_(mulib_json_get(v,"type"),"array")&&
    mulib_avros_primitive_(mulib_json_get(v,"items"),f->type,sizeof(f->type))){
   f->flags|=MULIB_RECORD_REPEATED;return 1;
 }return 0;
}
static int mulib_avros_scalar_default_(const char*type,const mulib_json_t*v){
 mulib_json_type ty=mulib_json_typeof(v);
 if(!strcmp(type,"null"))return ty==MULIB_JSON_NULL;
 if(!strcmp(type,"boolean"))return ty==MULIB_JSON_BOOL;
 if(!strcmp(type,"string"))return ty==MULIB_JSON_STRING;
 if(!strcmp(type,"bytes")){
   size_t n;const unsigned char*p=(const unsigned char*)mulib_json_text(v,&n);if(!p)return 0;
   /* Avro JSON bytes defaults map code points 0..255 to bytes. */
   for(size_t i=0;i<n;i++){
     if(p[i]<128)continue;
     if((p[i]!=0xc2&&p[i]!=0xc3)||i+1>=n||(p[i+1]&0xc0)!=0x80)return 0;
     ++i;
   }return 1;
 }
 if(ty!=MULIB_JSON_NUMBER)return 0;
 double x=mulib_json_numeric(v);
 if(!isfinite(x))return 0;
 if(!strcmp(type,"int"))return floor(x)==x&&x>=-2147483648.0&&x<=2147483647.0;
 /* JSON uses a double value model. Refuse values beyond exact safe-integer
  * range to avoid turning an integer default into a different number. */
 if(!strcmp(type,"long"))return floor(x)==x&&fabs(x)<=9007199254740991.0;
 if(!strcmp(type,"float"))return fabs(x)<=FLT_MAX;
 return !strcmp(type,"double");
}
static int mulib_avros_default_(mulib_record_field_t*f,const mulib_json_t*v){
 if(!v)return 1;
 if(f->flags&MULIB_RECORD_REPEATED){
   if(mulib_json_typeof(v)!=MULIB_JSON_ARRAY)return 0;
   for(size_t i=0;i<mulib_json_size(v);i++)if(!mulib_avros_scalar_default_(f->type,mulib_json_at(v,i)))return 0;
 }else if(f->flags&MULIB_RECORD_NULLABLE){
   /* Avro 1.12: default must match a branch. Retain union order. */
   char types[128];strcpy(types,f->type);char*p=strchr(types,'|');if(!p)return 0;*p++=0;
   if(!mulib_avros_scalar_default_(types,v)&&!mulib_avros_scalar_default_(p,v))return 0;
 }else if(!mulib_avros_scalar_default_(f->type,v))return 0;
 char*text=mulib_json_stringify(v,0);if(!text)return 0;
 size_t n=strlen(text);
 if(n>=sizeof(f->default_value)){free(text);return 0;}
 memcpy(f->default_value,text,n+1);free(text);f->flags|=MULIB_RECORD_HAS_DEFAULT;return 1;
}
int mulib_avro_schema_parse(const char*src,size_t n,mulib_record_schema_t*out,mulib_record_idl_error_t*e){
 if(e){e->offset=0;e->message=NULL;}
 if(!src||!out||n>1048576){if(e)e->message="invalid argument or schema size limit";return 0;}
 mulib_json_error_t je;mulib_json_t*root=mulib_json_parse(src,n,&je);
 if(!root){if(e){e->offset=je.offset;e->message="invalid JSON schema source";}return 0;}
 mulib_record_schema_t*s=(mulib_record_schema_t*)calloc(1,sizeof(*s));int ok=0;
 static const char*const record_keys[]={"type","name","namespace","doc","fields",NULL};
  static const char*const field_keys[]={"name","type","doc","default","order",NULL};
 if(!s)goto done;
 s->dialect=MULIB_RECORD_AVRO;
 if(!mulib_avros_keys_(root,record_keys)||!mulib_avros_text_(mulib_json_get(root,"type"),"record")||
    !mulib_avros_copy_(mulib_json_get(root,"name"),s->name,sizeof(s->name))||!mulib_avros_name_(s->name,1,0))goto done;
 {
    const mulib_json_t*ns=mulib_json_get(root,"namespace"),*doc=mulib_json_get(root,"doc");
    if((doc&&mulib_json_typeof(doc)!=MULIB_JSON_STRING)||(ns&&mulib_json_typeof(ns)!=MULIB_JSON_STRING))goto done;
    char*p=strrchr(s->name,'.');
    if(p){*p++=0;strcpy(s->scope,s->name);memmove(s->name,p,strlen(p)+1);}
    else if(ns&&(!mulib_avros_copy_(ns,s->scope,sizeof(s->scope))||!mulib_avros_name_(s->scope,1,1)))goto done;
   const mulib_json_t*fs=mulib_json_get(root,"fields");
   if(!fs||mulib_json_typeof(fs)!=MULIB_JSON_ARRAY||mulib_json_size(fs)>MULIB_RECORD_IDL_MAX_FIELDS)goto done;
   for(size_t i=0;i<mulib_json_size(fs);i++){
      const mulib_json_t*v=mulib_json_at(fs,i);mulib_record_field_t*f=&s->fields[s->field_count++];
      const mulib_json_t*order=mulib_json_get(v,"order");
      doc=mulib_json_get(v,"doc");
      if(!mulib_avros_keys_(v,field_keys)||!mulib_avros_copy_(mulib_json_get(v,"name"),f->name,sizeof(f->name))||
        !mulib_avros_name_(f->name,0,0)||(doc&&mulib_json_typeof(doc)!=MULIB_JSON_STRING)||
        (order&&!mulib_avros_text_(order,"ascending")&&!mulib_avros_text_(order,"descending")&&!mulib_avros_text_(order,"ignore"))||
       !mulib_avros_type_(mulib_json_get(v,"type"),f)||!mulib_avros_default_(f,mulib_json_get(v,"default")))goto done;
   }
 }
 ok=mulib_record_schema_check(s);
 if(ok)*out=*s;
done:
 free(s);mulib_json_destroy(root);
 if(!ok&&e)e->message="invalid, unsupported, or oversized Avro record schema";
 return ok;
}
static int mulib_avros_promote_(const char*w,const char*r){
 if(!strcmp(w,r))return 1;
 if(!strcmp(w,"int"))return !strcmp(r,"long")||!strcmp(r,"float")||!strcmp(r,"double");
 if(!strcmp(w,"long"))return !strcmp(r,"float")||!strcmp(r,"double");
 if(!strcmp(w,"float"))return !strcmp(r,"double");
 return (!strcmp(w,"string")&&!strcmp(r,"bytes"))||(!strcmp(w,"bytes")&&!strcmp(r,"string"));
}
static int mulib_avros_types_match_(const mulib_record_field_t*w,const mulib_record_field_t*r){
  if((w->flags^r->flags)&MULIB_RECORD_REPEATED)return 0;
  char writer[MULIB_RECORD_IDL_NAME],reader[MULIB_RECORD_IDL_NAME];
  strcpy(writer,w->type);strcpy(reader,r->type);
  char *w2=strchr(writer,'|'),*r2=strchr(reader,'|');
  if(w2)*w2++=0;
  if(r2)*r2++=0;
  return (mulib_avros_promote_(writer,reader)||(r2&&mulib_avros_promote_(writer,r2)))&&
         (!w2||mulib_avros_promote_(w2,reader)||(r2&&mulib_avros_promote_(w2,r2)));
}
static mulib_record_compat_t mulib_avros_report_(mulib_record_compat_error_t*e,mulib_record_compat_t c,size_t w,size_t r){
 if(e){e->code=c;e->writer_index=w;e->reader_index=r;}return c;
}
mulib_record_compat_t mulib_avro_schema_resolve(const mulib_record_schema_t*w,const mulib_record_schema_t*r,mulib_record_compat_error_t*e){
 if(!mulib_record_schema_check(w)||!mulib_record_schema_check(r)||w->dialect!=MULIB_RECORD_AVRO||r->dialect!=MULIB_RECORD_AVRO)
   return mulib_avros_report_(e,MULIB_RECORD_BAD_SCHEMA,SIZE_MAX,SIZE_MAX);
 if(strcmp(w->name,r->name)||strcmp(w->scope,r->scope))return mulib_avros_report_(e,MULIB_RECORD_CHANGED_IDENTITY,SIZE_MAX,SIZE_MAX);
 for(size_t j=0;j<r->field_count;j++){
   const mulib_record_field_t*g=&r->fields[j];size_t i;
   for(i=0;i<w->field_count&&strcmp(w->fields[i].name,g->name);i++){}
   if(i==w->field_count){
     if(!(g->flags&MULIB_RECORD_HAS_DEFAULT))return mulib_avros_report_(e,MULIB_RECORD_REQUIRED_ADDITION,SIZE_MAX,j);
     continue;
   }
   const mulib_record_field_t*f=&w->fields[i];
    if(!mulib_avros_types_match_(f,g))return mulib_avros_report_(e,MULIB_RECORD_CHANGED_TYPE,i,j);
 }
 return mulib_avros_report_(e,MULIB_RECORD_COMPATIBLE,SIZE_MAX,SIZE_MAX);
}
#endif
