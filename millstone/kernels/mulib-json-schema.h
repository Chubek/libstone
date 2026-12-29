/** @file mulib-json-schema.h
 * @brief Bounded, fail-closed JSON Schema 2020-12 structural subset.
 * Local references support URI fragment JSON Pointers to the root or
 * directly named root $defs entries.
 * Define MULIB_IMPL_JSON_SCHEMA plus the JSON dependencies. */
#ifndef MULIB_JSON_SCHEMA_H
#define MULIB_JSON_SCHEMA_H
#include "mulib-json.h"
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef enum mulib_jschema_result {
  MULIB_JSCHEMA_VALID=1, MULIB_JSCHEMA_INVALID=0,
  MULIB_JSCHEMA_SCHEMA_ERROR=-1, MULIB_JSCHEMA_LIMIT=-2
} mulib_jschema_result_t;
typedef struct mulib_jschema_limits {
  size_t depth; /* 0: 64 */
  size_t steps; /* 0: 1000000; includes lookups and reference decoding */
} mulib_jschema_limits_t;
typedef struct mulib_jschema_error {
  const char *keyword; /* static string; NULL on success */
  size_t depth;
} mulib_jschema_error_t;
mulib_jschema_result_t mulib_jschema_validate(const mulib_json_t *schema,
    const mulib_json_t *instance, const mulib_jschema_limits_t *limits,
    mulib_jschema_error_t *error);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_JSON_SCHEMA) && !defined(MULIB_JSON_SCHEMA_IMPLEMENTED)
#define MULIB_JSON_SCHEMA_IMPLEMENTED
#include <math.h>
#include <string.h>
#include <stdlib.h>
typedef struct mulib_jschema_context_ {
  const mulib_json_t *root;
  size_t depth, steps;
  mulib_jschema_error_t *error;
} mulib_jschema_context_;
static int mulib_jschema_fail_(mulib_jschema_context_ *c,int code,const char *k,size_t d) {
  if(c->error){c->error->keyword=k;c->error->depth=d;} return code;
}
static int mulib_jschema_tick_(mulib_jschema_context_ *c,size_t d){
  if(d>c->depth || !c->steps) return mulib_jschema_fail_(c,-2,"budget",d);
  --c->steps; return 1;
}
static int mulib_jschema_text_(const mulib_json_t *v,const char *s){
  size_t n; const char *p=mulib_json_text(v,&n);
  return p && n==strlen(s) && !memcmp(p,s,n);
}
static int mulib_jschema_type_(const mulib_json_t *t,const mulib_json_t *v){
  mulib_json_type ty=mulib_json_typeof(v);
  if(mulib_jschema_text_(t,"integer")) {
    if(!v || ty!=MULIB_JSON_NUMBER)return 0;
    double x=mulib_json_numeric(v); return isfinite(x)&& floor(x)==x;
  }
  static const char *const names[]={"null","boolean","number","string","array","object"};
  for(int i=0;i<6;i++) if(mulib_jschema_text_(t,names[i])) return v && ty==(mulib_json_type)i;
  return -1;
}
static int mulib_jschema_count_(const mulib_json_t *v){
  if(!v || mulib_json_typeof(v)!=MULIB_JSON_NUMBER)return 0;
  double n=mulib_json_numeric(v);return isfinite(n)&&n>=0&&floor(n)==n;
}
static int mulib_jschema_lookup_(mulib_jschema_context_ *c,const mulib_json_t *obj,
 const char *key,size_t len,size_t d,const mulib_json_t **out){
  *out=NULL;
  if(mulib_json_typeof(obj)!=MULIB_JSON_OBJECT)return 1;
  for(size_t i=0;i<mulib_json_size(obj);i++){
    if(mulib_jschema_tick_(c,d)<0)return -2;
    size_t n;const char *p=mulib_json_key(obj,i,&n);
    if(n==len&&!memcmp(p,key,n)){*out=mulib_json_at(obj,i);break;}
  }
  return 1;
}
static int mulib_jschema_hex_(unsigned char c){
  if(c>='0'&&c<='9')return c-'0';
  if(c>='A'&&c<='F')return c-'A'+10;
  if(c>='a'&&c<='f')return c-'a'+10;
  return -1;
}
/* Resolve only the root or a direct child of root $defs. Every such target
 * is structurally checked even when it is unused during evaluation. */
static int mulib_jschema_ref_(mulib_jschema_context_ *c,const mulib_json_t *s,
 size_t d,const mulib_json_t **out){
  size_t len;const char *p=mulib_json_text(s,&len);
  if(!p||!len||p[0]!='#')return mulib_jschema_fail_(c,-1,"$ref",d);
  if(len==1){*out=c->root;return 1;}
  if(len-1>c->steps)return mulib_jschema_fail_(c,-2,"budget",d);
  c->steps-=len-1;
  char *fragment=(char*)malloc(len-1);
  if(!fragment)return mulib_jschema_fail_(c,-2,"allocation",d);
  int result=-1;
  size_t n=0;
  for(size_t i=1;i<len;i++){
    if(p[i]=='%'){
      if(len-i<3)goto done;
      int hi=mulib_jschema_hex_((unsigned char)p[i+1]),lo=mulib_jschema_hex_((unsigned char)p[i+2]);
      if(hi<0||lo<0)goto done;
      fragment[n++]=(char)((hi<<4)|lo);
      i+=2;
    }else{
      if(!p[i]||p[i]=='#')goto done;
      fragment[n++]=p[i];
    }
  }
  if(n<7||memcmp(fragment,"/$defs/",7))goto done;
  {
    size_t keylen=0;
    for(size_t i=7;i<n;i++){
      char ch=fragment[i];
      if(ch=='/')goto done;
      if(ch=='~'){
        if(++i==n||(fragment[i]!='0'&&fragment[i]!='1'))goto done;
        ch=fragment[i]=='0'?'~':'/';
      }
      fragment[keylen++]=ch;
    }
    result=mulib_jschema_lookup_(c,mulib_json_get(c->root,"$defs"),fragment,keylen,d,out);
    if(result==1&&!*out)result=-1;
  }
done:
  free(fragment);
  return result==-1?mulib_jschema_fail_(c,-1,"$ref",d):result;
}
/* Returns 1 equal, 0 unequal, -2 exhausted. */
static int mulib_jschema_eq_(mulib_jschema_context_ *c,const mulib_json_t *a,const mulib_json_t *b,size_t d){
  if(mulib_jschema_tick_(c,d)<0)return -2;
  if(!a||!b || mulib_json_typeof(a)!=mulib_json_typeof(b))return 0;
  switch(mulib_json_typeof(a)){
    case MULIB_JSON_NULL:return 1;
    case MULIB_JSON_BOOL:return mulib_json_boolean(a)==mulib_json_boolean(b);
    case MULIB_JSON_NUMBER:return mulib_json_numeric(a)==mulib_json_numeric(b);
    case MULIB_JSON_STRING:{
      size_t n,m;const char *x=mulib_json_text(a,&n),*y=mulib_json_text(b,&m);
      return n==m&&!memcmp(x,y,n);}
    case MULIB_JSON_ARRAY:
    case MULIB_JSON_OBJECT:{
      size_t n=mulib_json_size(a);if(n!=mulib_json_size(b))return 0;
      for(size_t i=0;i<n;i++){
        const mulib_json_t *y;
        if(mulib_json_typeof(a)==MULIB_JSON_ARRAY)y=mulib_json_at(b,i);
        else{
          size_t l;const char*k=mulib_json_key(a,i,&l);
          if(mulib_jschema_lookup_(c,b,k,l,d+1,&y)<0)return -2;
        }
        int r=mulib_jschema_eq_(c,mulib_json_at(a,i),y,d+1);if(r!=1)return r;
      }return 1;}
    default:return 0;
  }
}
static const char *mulib_jschema_kw_(const char *p,size_t n){
  static const char *const ks[]={
    "$schema","$defs","$ref","title","description","$comment","default","examples",
    "deprecated","readOnly","writeOnly","type","enum","const","minimum","maximum",
    "exclusiveMinimum","exclusiveMaximum","multipleOf","minLength","maxLength","minItems","maxItems",
    "minProperties","maxProperties","uniqueItems","properties","required","additionalProperties",
    "items","prefixItems","allOf","anyOf","oneOf","not","if","then","else","contains",
    "minContains","maxContains","dependentRequired","dependentSchemas","propertyNames"
  };
  for(size_t i=0;i<sizeof(ks)/sizeof(*ks);i++) if(strlen(ks[i])==n&&!memcmp(ks[i],p,n))return ks[i];
  return NULL;
}
static int mulib_jschema_names_(mulib_jschema_context_ *c,const mulib_json_t *v,size_t d) {
  if(mulib_json_typeof(v)!=MULIB_JSON_ARRAY)return 0;
  for(size_t i=0;i<mulib_json_size(v);i++){
    if(mulib_json_typeof(mulib_json_at(v,i))!=MULIB_JSON_STRING)return 0;
    for(size_t j=0;j<i;j++){
      int r=mulib_jschema_eq_(c,mulib_json_at(v,j),mulib_json_at(v,i),d);
      if(r<0)return r;
      if(r)return 0;
    }
  } return 1;
}
/* Validate every schema branch before evaluation. No unsupported assertion
 * silently disappears on an unused branch. */
static int mulib_jschema_check_(mulib_jschema_context_ *c,const mulib_json_t *s,size_t d){
  if(mulib_jschema_tick_(c,d)<0)return -2;
  if(s&&mulib_json_typeof(s)==MULIB_JSON_BOOL)return 1;
  if(!s||mulib_json_typeof(s)!=MULIB_JSON_OBJECT)return mulib_jschema_fail_(c,-1,"schema",d);
  for(size_t i=0;i<mulib_json_size(s);i++){
    size_t n;const char *p=mulib_json_key(s,i,&n),*k=mulib_jschema_kw_(p,n);
    const mulib_json_t *v=mulib_json_at(s,i); int good=1;
    if(!k)return mulib_jschema_fail_(c,-1,"unsupported keyword",d);
    mulib_json_type ty=mulib_json_typeof(v);
#define MJS_K(X) (!strcmp(k,(X)))
    if(MJS_K("$schema"))good=d==0&&mulib_jschema_text_(v,"https://json-schema.org/draft/2020-12/schema");
    else if(MJS_K("$ref")){
      const mulib_json_t *t;
      int result=mulib_jschema_ref_(c,v,d,&t);if(result!=1)return result;
      good=mulib_json_typeof(t)==MULIB_JSON_OBJECT||mulib_json_typeof(t)==MULIB_JSON_BOOL;
    }
    else if(MJS_K("type")){
      if(ty==MULIB_JSON_ARRAY){
        good=mulib_json_size(v)>0?mulib_jschema_names_(c,v,d):0;
        if(good<0)return good;
        for(size_t j=0;good&&j<mulib_json_size(v);j++)good=mulib_jschema_type_(mulib_json_at(v,j),NULL)>=0;
      }else good=mulib_jschema_type_(v,NULL)>=0;
    }
    else if(MJS_K("properties")||MJS_K("$defs")||MJS_K("dependentSchemas")){
      good=ty==MULIB_JSON_OBJECT;
      for(size_t j=0;good&&j<mulib_json_size(v);j++){
        int r=mulib_jschema_check_(c,mulib_json_at(v,j),d+1);if(r!=1)return r;
      }
    }
    else if(MJS_K("required")){good=mulib_jschema_names_(c,v,d);if(good<0)return good;}
    else if(MJS_K("dependentRequired")){
      good=ty==MULIB_JSON_OBJECT;
      for(size_t j=0;good&&j<mulib_json_size(v);j++){good=mulib_jschema_names_(c,mulib_json_at(v,j),d);if(good<0)return good;}
    }
    else if(MJS_K("allOf")||MJS_K("anyOf")||MJS_K("oneOf")||MJS_K("prefixItems")){
      good=ty==MULIB_JSON_ARRAY&&mulib_json_size(v)>0;
      for(size_t j=0;good&&j<mulib_json_size(v);j++){int r=mulib_jschema_check_(c,mulib_json_at(v,j),d+1);if(r!=1)return r;}
    }
    else if(MJS_K("not")||MJS_K("if")||MJS_K("then")||MJS_K("else")||MJS_K("contains")||
            MJS_K("items")||MJS_K("additionalProperties")||MJS_K("propertyNames")){
      int r=mulib_jschema_check_(c,v,d+1);if(r!=1)return r;
    }
    else if(MJS_K("minimum")||MJS_K("maximum")||MJS_K("exclusiveMinimum")||MJS_K("exclusiveMaximum"))
      good=ty==MULIB_JSON_NUMBER&&isfinite(mulib_json_numeric(v));
    else if(MJS_K("multipleOf"))good=mulib_jschema_count_(v)&&mulib_json_numeric(v)>0&&mulib_json_numeric(v)<=9007199254740991.0;
    else if(MJS_K("uniqueItems")||MJS_K("deprecated")||MJS_K("readOnly")||MJS_K("writeOnly"))good=ty==MULIB_JSON_BOOL;
    else if(MJS_K("title")||MJS_K("description")||MJS_K("$comment"))good=ty==MULIB_JSON_STRING;
    else if(MJS_K("enum"))good=ty==MULIB_JSON_ARRAY&&mulib_json_size(v)>0;
    else if(MJS_K("examples"))good=ty==MULIB_JSON_ARRAY;
    else if(MJS_K("default")||MJS_K("const"))good=1;
    else good=mulib_jschema_count_(v);
    if(!good)return mulib_jschema_fail_(c,-1,k,d);
#undef MJS_K
  }return 1;
}
static int mulib_jschema_eval_(mulib_jschema_context_ *c,const mulib_json_t *s,const mulib_json_t *v,size_t d){
  if(mulib_jschema_tick_(c,d)<0)return -2;
  if(mulib_json_typeof(s)==MULIB_JSON_BOOL)return mulib_json_boolean(s)?1:mulib_jschema_fail_(c,0,"false schema",d);
  const mulib_json_t *r=mulib_json_get(s,"$ref");
#define MJS_SUB(S,V) do{int z=mulib_jschema_eval_(c,(S),(V),d+1);if(z!=1)return z;}while(0)
#define MJS_BAD(K) return mulib_jschema_fail_(c,0,(K),d)
  if(r){
    const mulib_json_t*t;
    int result=mulib_jschema_ref_(c,r,d,&t);if(result!=1)return result;
    MJS_SUB(t,v);
  }
  const mulib_json_t *t=mulib_json_get(s,"type");
  if(t){
    if(mulib_json_typeof(t)==MULIB_JSON_ARRAY){
      int found=0;for(size_t i=0;i<mulib_json_size(t);i++)if(mulib_jschema_type_(mulib_json_at(t,i),v)==1)found=1;
      if(!found){MJS_BAD("type");}
    }else if(mulib_jschema_type_(t,v)!=1){MJS_BAD("type");}
  }
  const mulib_json_t *a=mulib_json_get(s,"const");
  if(a){int z=mulib_jschema_eq_(c,a,v,d);if(z<0)return z;if(!z){MJS_BAD("const");}}
  a=mulib_json_get(s,"enum");
  if(a){
    int found=0;for(size_t i=0;i<mulib_json_size(a);i++){int z=mulib_jschema_eq_(c,mulib_json_at(a,i),v,d);if(z<0)return z;if(z)found=1;}
    if(!found){MJS_BAD("enum");}
  }
  static const char *const combos[]={"allOf","anyOf","oneOf"};
  for(size_t i=0;i<3;i++)if((a=mulib_json_get(s,combos[i]))){
    size_t passed=0,n=mulib_json_size(a);
    for(size_t j=0;j<n;j++){int z=mulib_jschema_eval_(c,mulib_json_at(a,j),v,d+1);if(z<0)return z;if(z)passed++;}
    if((i==0&&passed!=n)||(i==1&&!passed)||(i==2&&passed!=1)){MJS_BAD(combos[i]);}
  }
  if((a=mulib_json_get(s,"not"))){int z=mulib_jschema_eval_(c,a,v,d+1);if(z<0)return z;if(z){MJS_BAD("not");}}
  if((a=mulib_json_get(s,"if"))){int z=mulib_jschema_eval_(c,a,v,d+1);if(z<0)return z;const mulib_json_t*b=mulib_json_get(s,z?"then":"else");if(b)MJS_SUB(b,v);}
  mulib_json_type ty=mulib_json_typeof(v);
#define MJS_BOUND(K,COND) do{const mulib_json_t *b=mulib_json_get(s,(K));if(b&&(COND)){MJS_BAD(K);}}while(0)
  if(ty==MULIB_JSON_NUMBER){
    double x=mulib_json_numeric(v);
    MJS_BOUND("minimum",x<mulib_json_numeric(b));MJS_BOUND("maximum",x>mulib_json_numeric(b));
    MJS_BOUND("exclusiveMinimum",x<=mulib_json_numeric(b));MJS_BOUND("exclusiveMaximum",x>=mulib_json_numeric(b));
    MJS_BOUND("multipleOf",fmod(x,mulib_json_numeric(b))!=0.0);
  }else if(ty==MULIB_JSON_STRING){
    size_t n,l=0;const char*p=mulib_json_text(v,&n);
    for(size_t i=0;i<n;i++)if(((unsigned char)p[i]&0xc0)!=0x80)l++;
    MJS_BOUND("minLength",(double)l<mulib_json_numeric(b));MJS_BOUND("maxLength",(double)l>mulib_json_numeric(b));
  }else if(ty==MULIB_JSON_ARRAY){
    size_t n=mulib_json_size(v);
    MJS_BOUND("minItems",(double)n<mulib_json_numeric(b));MJS_BOUND("maxItems",(double)n>mulib_json_numeric(b));
    if((a=mulib_json_get(s,"uniqueItems"))&&mulib_json_boolean(a)){
      for(size_t i=0;i<n;i++)for(size_t j=0;j<i;j++){int z=mulib_jschema_eq_(c,mulib_json_at(v,i),mulib_json_at(v,j),d);if(z<0)return z;if(z){MJS_BAD("uniqueItems");}}
    }
    const mulib_json_t*prefix=mulib_json_get(s,"prefixItems"),*items=mulib_json_get(s,"items");
    size_t pn=mulib_json_size(prefix);
    for(size_t i=0,end=items?n:(pn<n?pn:n);i<end;i++){
      const mulib_json_t *sub=i<pn?mulib_json_at(prefix,i):items;if(sub)MJS_SUB(sub,mulib_json_at(v,i));
    }
    if((a=mulib_json_get(s,"contains"))){
      size_t found=0;for(size_t i=0;i<n;i++){int z=mulib_jschema_eval_(c,a,mulib_json_at(v,i),d+1);if(z<0)return z;if(z)found++;}
      const mulib_json_t *min=mulib_json_get(s,"minContains"),*max=mulib_json_get(s,"maxContains");
      if((double)found<(min?mulib_json_numeric(min):1.0)||(max&&(double)found>mulib_json_numeric(max))){MJS_BAD("contains");}
    }
  }else if(ty==MULIB_JSON_OBJECT){
    size_t n=mulib_json_size(v);
    MJS_BOUND("minProperties",(double)n<mulib_json_numeric(b));MJS_BOUND("maxProperties",(double)n>mulib_json_numeric(b));
    if((a=mulib_json_get(s,"required")))for(size_t i=0;i<mulib_json_size(a);i++){
      size_t l;const char*k=mulib_json_text(mulib_json_at(a,i),&l);
      const mulib_json_t *x;
      if(mulib_jschema_lookup_(c,v,k,l,d,&x)<0)return -2;
      if(!x){MJS_BAD("required");}
    }
    const mulib_json_t *props=mulib_json_get(s,"properties"),*additional=mulib_json_get(s,"additionalProperties"),*names=mulib_json_get(s,"propertyNames");
    for(size_t i=0;(props||additional||names)&&i<n;i++){
      size_t l;const char*k=mulib_json_key(v,i,&l);
      const mulib_json_t*p;
      if(mulib_jschema_tick_(c,d)<0||mulib_jschema_lookup_(c,props,k,l,d,&p)<0)return -2;
      if(p)MJS_SUB(p,mulib_json_at(v,i));else if(additional)MJS_SUB(additional,mulib_json_at(v,i));
      if(names){
        mulib_json_t *name=mulib_json_string_n(k,l);if(!name)return mulib_jschema_fail_(c,-2,"allocation",d);
        int z=mulib_jschema_eval_(c,names,name,d+1);mulib_json_destroy(name);if(z!=1)return z;
      }
    }
    const mulib_json_t*ds=mulib_json_get(s,"dependentSchemas"),*dr=mulib_json_get(s,"dependentRequired");
    for(size_t i=0;i<mulib_json_size(ds);i++){
      size_t l;const char*k=mulib_json_key(ds,i,&l);const mulib_json_t *x;
      if(mulib_jschema_lookup_(c,v,k,l,d,&x)<0)return -2;
      if(x)MJS_SUB(mulib_json_at(ds,i),v);
    }
    for(size_t i=0;i<mulib_json_size(dr);i++){
      size_t l;const char*k=mulib_json_key(dr,i,&l);const mulib_json_t *x;
      if(mulib_jschema_lookup_(c,v,k,l,d,&x)<0)return -2;
      if(!x)continue;
      const mulib_json_t*list=mulib_json_at(dr,i);
      for(size_t j=0;j<mulib_json_size(list);j++){
        k=mulib_json_text(mulib_json_at(list,j),&l);
        if(mulib_jschema_lookup_(c,v,k,l,d,&x)<0)return -2;
        if(!x){MJS_BAD("dependentRequired");}
      }
    }
  }
#undef MJS_BOUND
#undef MJS_BAD
#undef MJS_SUB
  return 1;
}
mulib_jschema_result_t mulib_jschema_validate(const mulib_json_t *s,const mulib_json_t *v,
 const mulib_jschema_limits_t *l,mulib_jschema_error_t *e){
  if(e){e->keyword=NULL;e->depth=0;}
  mulib_jschema_context_ c={s,l&&l->depth?l->depth:64,l&&l->steps?l->steps:1000000,e};
  if(c.depth>128)c.depth=128;
  if(!v||!s)return (mulib_jschema_result_t)mulib_jschema_fail_(&c,-1,"null argument",0);
  int r=mulib_jschema_check_(&c,s,0);
  if(r==1)r=mulib_jschema_eval_(&c,s,v,0);
  if(r==1&&e){e->keyword=NULL;e->depth=0;}
  return (mulib_jschema_result_t)r;
}
#endif
