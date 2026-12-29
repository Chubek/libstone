/** @file mulib-record-idl.h
 * @brief Fixed-capacity flat-record reflection for selected IDL dialects.
 * This intentionally retains dialect-specific types and field identity rules;
 * it is not a universal lossy JSON type model. Define MULIB_IMPL_RECORD_IDL. */
#ifndef MULIB_RECORD_IDL_H
#define MULIB_RECORD_IDL_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define MULIB_RECORD_IDL_MAX_FIELDS 128
#define MULIB_RECORD_IDL_MAX_RESERVED 128
#define MULIB_RECORD_IDL_NAME 128
typedef enum mulib_record_idl_dialect {
  MULIB_RECORD_PROTO3=1,MULIB_RECORD_THRIFT,MULIB_RECORD_ASN1,
  MULIB_RECORD_WIT,MULIB_RECORD_CDDL,MULIB_RECORD_AVRO
} mulib_record_idl_dialect_t;
enum { MULIB_RECORD_OPTIONAL=1, MULIB_RECORD_REPEATED=2, MULIB_RECORD_IMPLICIT=4,
       MULIB_RECORD_HAS_DEFAULT=8, MULIB_RECORD_NULLABLE=16, MULIB_RECORD_REQUIRED=32 };
typedef struct mulib_record_field {
  char name[MULIB_RECORD_IDL_NAME];
  char type[MULIB_RECORD_IDL_NAME];
  int32_t number; /* 0 if the dialect has no explicit field number */
  unsigned flags;
  char default_value[256]; /* exact lexical default; used only when HAS_DEFAULT */
} mulib_record_field_t;
typedef struct mulib_record_reserved {
  int32_t first,last; /* inclusive IDs; both 0 for a reserved name */
  char name[MULIB_RECORD_IDL_NAME];
} mulib_record_reserved_t;
typedef struct mulib_record_schema {
  mulib_record_idl_dialect_t dialect;
  char name[MULIB_RECORD_IDL_NAME],scope[MULIB_RECORD_IDL_NAME];
  size_t field_count,reserved_count;
  mulib_record_field_t fields[MULIB_RECORD_IDL_MAX_FIELDS];
  mulib_record_reserved_t reserved[MULIB_RECORD_IDL_MAX_RESERVED];
} mulib_record_schema_t;
typedef struct mulib_record_idl_error {
  size_t offset;
  const char *message;
} mulib_record_idl_error_t;
/* On failure *out is unchanged. Byte spans need no terminator. */
int mulib_record_idl_parse(mulib_record_idl_dialect_t dialect,const char *source,
 size_t length,mulib_record_schema_t *out,mulib_record_idl_error_t *error);
/* Verify fixed-array ABI invariants, unique identities, reserved conflicts.
 * Does not certify a manually constructed record against the source grammar. */
int mulib_record_schema_check(const mulib_record_schema_t *schema);
/* Compare writer to reader. SAME_ID_TYPE=0 means no modeled field mismatch,
 * not general wire compatibility across arbitrary schemas. */
typedef enum mulib_record_compat {
 MULIB_RECORD_COMPATIBLE=0, MULIB_RECORD_BAD_SCHEMA, MULIB_RECORD_CHANGED_IDENTITY,
 MULIB_RECORD_CHANGED_TYPE, MULIB_RECORD_REQUIRED_ADDITION,
 MULIB_RECORD_REMOVED_FIELD, MULIB_RECORD_REUSED_NUMBER, MULIB_RECORD_CHANGED_DEFAULT,
 MULIB_RECORD_ORDER_CHANGED
} mulib_record_compat_t;
enum { MULIB_RECORD_READER_IGNORES_UNKNOWN=1, MULIB_RECORD_REQUIRE_RESERVED_REMOVALS=2 };
typedef struct mulib_record_compat_error {
 mulib_record_compat_t code;
 size_t writer_index, reader_index; /* SIZE_MAX if absent */
} mulib_record_compat_error_t;
mulib_record_compat_t mulib_record_schema_compatible(const mulib_record_schema_t *writer,
 const mulib_record_schema_t *reader,unsigned policy,mulib_record_compat_error_t *error);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_RECORD_IDL) && !defined(MULIB_RECORD_IDL_IMPLEMENTED)
#define MULIB_RECORD_IDL_IMPLEMENTED
#include <stdlib.h>
#include <string.h>
#include <limits.h>
typedef struct mulib_ridl_parser_ {
 const char *p;size_t n,at;mulib_record_idl_dialect_t dialect;mulib_record_idl_error_t *e;int failed;
} mulib_ridl_parser_;
static int mulib_ridl_bad_(mulib_ridl_parser_*p,const char*msg){
 p->failed=1;if(p->e&&!p->e->message){p->e->offset=p->at;p->e->message=msg;}return 0;
}
static int mulib_ridl_alpha_(unsigned c){return(c>='A'&&c<='Z')||(c>='a'&&c<='z')||c=='_';}
static int mulib_ridl_digit_(unsigned c){return c>='0'&&c<='9';}
static int mulib_ridl_ident_(mulib_ridl_parser_*p,unsigned c){
 return mulib_ridl_alpha_(c)||mulib_ridl_digit_(c)||
 ((p->dialect==MULIB_RECORD_WIT||p->dialect==MULIB_RECORD_CDDL||p->dialect==MULIB_RECORD_ASN1)&&c=='-');
}
static int mulib_ridl_ident_at_(mulib_ridl_parser_*p,size_t i){
 return i<p->n&&mulib_ridl_ident_(p,(unsigned char)p->p[i])&&
        !(p->dialect==MULIB_RECORD_ASN1&&p->p[i]=='-'&&i+1<p->n&&p->p[i+1]=='-');
}
static int mulib_ridl_skip_(mulib_ridl_parser_*p){
 if(p->failed)return 0;
 for(;;){
   while(p->at<p->n&&(p->p[p->at]==' '||p->p[p->at]=='\t'||p->p[p->at]=='\r'||p->p[p->at]=='\n'))p->at++;
   if(p->at==p->n)return 1;
   char c=p->p[p->at],next=p->at+1<p->n?p->p[p->at+1]:0;
   if((p->dialect==MULIB_RECORD_CDDL&&c==';')||(p->dialect==MULIB_RECORD_THRIFT&&c=='#')||
      (c=='/'&&next=='/'&&(p->dialect==MULIB_RECORD_WIT||p->dialect==MULIB_RECORD_THRIFT||p->dialect==MULIB_RECORD_PROTO3))){
     while(p->at<p->n&&p->p[p->at]!='\n')p->at++;
   }else if(c=='/'&&next=='*'&&(p->dialect==MULIB_RECORD_PROTO3||p->dialect==MULIB_RECORD_THRIFT||p->dialect==MULIB_RECORD_WIT)){
     p->at+=2;size_t depth=1;
     while(p->at+1<p->n){
       if(p->p[p->at]=='*'&&p->p[p->at+1]=='/'){p->at+=2;if(--depth==0)break;}
       else if(p->dialect==MULIB_RECORD_WIT&&p->p[p->at]=='/'&&p->p[p->at+1]=='*'){p->at+=2;if(++depth>128)return mulib_ridl_bad_(p,"comment depth");}
       else ++p->at;
     }if(depth)return mulib_ridl_bad_(p,"unterminated comment");
   }else if(p->dialect==MULIB_RECORD_ASN1&&c=='-'&&next=='-'){
     p->at+=2;while(p->at<p->n&&p->p[p->at]!='\n'){
       if(p->at+1<p->n&&p->p[p->at]=='-'&&p->p[p->at+1]=='-'){p->at+=2;break;}p->at++;
     }
   }else return 1;
 }
}
static int mulib_ridl_take_(mulib_ridl_parser_*p,const char*s){
 if(!mulib_ridl_skip_(p))return 0;
 size_t n=strlen(s);
 if(n>p->n-p->at||memcmp(p->p+p->at,s,n))return 0;
  if(n&&mulib_ridl_alpha_((unsigned char)s[n-1])&&mulib_ridl_ident_at_(p,p->at+n))return 0;
 p->at+=n;return 1;
}
static int mulib_ridl_need_(mulib_ridl_parser_*p,const char*s){return mulib_ridl_take_(p,s)||mulib_ridl_bad_(p,s);}
static int mulib_ridl_name_(mulib_ridl_parser_*p,char*out,size_t cap){
 if(!mulib_ridl_skip_(p))return 0;
 if(p->dialect==MULIB_RECORD_WIT&&p->at<p->n&&p->p[p->at]=='%')p->at++;
 size_t i=p->at;
 if(i==p->n||!mulib_ridl_alpha_((unsigned char)p->p[i]))return mulib_ridl_bad_(p,"identifier expected");
 p->at++;
  while(mulib_ridl_ident_at_(p,p->at))p->at++;
 size_t n=p->at-i;
 if(n>=cap)return mulib_ridl_bad_(p,"identifier too long");
 if(p->dialect==MULIB_RECORD_WIT){
   /* WIT kebab-case lower identifier segments. */
   int first=1;
   for(size_t j=0;j<n;j++){
     unsigned char c=(unsigned char)p->p[i+j];
     if(c=='-'&&!first){first=1;continue;}
     if((c>='a'&&c<='z')||(!first&&mulib_ridl_digit_(c))){first=0;continue;}
     return mulib_ridl_bad_(p,"unsupported WIT identifier");
   }if(first)return mulib_ridl_bad_(p,"invalid WIT identifier");
 }
 if(p->dialect==MULIB_RECORD_ASN1){
   if(p->p[i]=='_'||p->p[i+n-1]=='-')return mulib_ridl_bad_(p,"invalid ASN.1 identifier");
    for(size_t j=0;j<n;j++)
      if(p->p[i+j]=='_')
       return mulib_ridl_bad_(p,"invalid ASN.1 identifier");
 }
 memcpy(out,p->p+i,n);out[n]=0;return 1;
}
static int mulib_ridl_num_(mulib_ridl_parser_*p,int32_t*out){
 if(!mulib_ridl_skip_(p))return 0;
 uint32_t x=0;
 if(p->at==p->n||!mulib_ridl_digit_((unsigned char)p->p[p->at]))return mulib_ridl_bad_(p,"positive decimal field id expected");
 if(p->p[p->at]=='0')return mulib_ridl_bad_(p,"zero or leading-zero field id");
 while(p->at<p->n&&mulib_ridl_digit_((unsigned char)p->p[p->at])){
   unsigned u=(unsigned)(p->p[p->at++]-'0');
   if(x>((uint32_t)INT32_MAX-u)/10)return mulib_ridl_bad_(p,"field id overflow");
   x=x*10+u;
 }*out=(int32_t)x;return 1;
}
static int mulib_ridl_quoted_(mulib_ridl_parser_*p,char*out,size_t cap){
 if(!mulib_ridl_need_(p,"\""))return 0;
 size_t i=p->at;
 while(p->at<p->n&&p->p[p->at]!='"'){
   unsigned char x=(unsigned char)p->p[p->at++];
   if(x<32||x=='\\'||x>126)return mulib_ridl_bad_(p,"only simple ASCII string literals supported");
 }size_t n=p->at-i;
 if(n>=cap||p->at==p->n)return mulib_ridl_bad_(p,"invalid string literal");
 memcpy(out,p->p+i,n);out[n]=0;p->at++;return 1;
}
static int mulib_ridl_in_(const char*s,const char*const*v){
 for(size_t i=0;v[i];i++)if(!strcmp(s,v[i]))return 1;
 return 0;
}
static int mulib_ridl_declname_(mulib_ridl_parser_*p,char*out,size_t cap){
 if(!mulib_ridl_skip_(p))return 0;
 int escaped=p->at<p->n&&p->p[p->at]=='%';
 if(!mulib_ridl_name_(p,out,cap))return 0;
 if(p->dialect==MULIB_RECORD_WIT&&!escaped){
   static const char *const keywords[]={
     "use","type","resource","func","record","enum","flags","variant","tuple",
     "list","option","result","own","borrow","future","stream","bool","string",
     "char","u8","s8","u16","s16","u32","s32","u64","s64","f32","f64",
     "interface","world","package","include","import","export","as","with",
     "static","constructor","map",NULL
   };
   if(mulib_ridl_in_(out,keywords))return mulib_ridl_bad_(p,"WIT keyword needs percent escape");
 }
 return 1;
}
static int mulib_ridl_type_name_(mulib_ridl_parser_*p,char*out,size_t cap){
 if(!mulib_ridl_skip_(p))return 0;
 if(p->dialect==MULIB_RECORD_WIT&&p->at<p->n&&p->p[p->at]=='%')return mulib_ridl_bad_(p,"named WIT types unsupported");
 return mulib_ridl_name_(p,out,cap);
}
static int mulib_ridl_type_(mulib_ridl_parser_*p,mulib_record_field_t*f) {
 static const char *const proto[]={"double","float","int32","int64","uint32","uint64","sint32","sint64","fixed32","fixed64","sfixed32","sfixed64","bool","string","bytes",NULL};
 static const char *const thrift[]={"bool","byte","i8","i16","i32","i64","double","string","binary",NULL};
 static const char *const wit[]={"bool","u8","s8","u16","s16","u32","s32","u64","s64","f32","f64","char","string",NULL};
 static const char *const cddl[]={"int","uint","nint","number","float","float16","float32","float64","tstr","text","bstr","bytes","bool","null","nil","any",NULL};
 static const char *const asn[]={"INTEGER","BOOLEAN","NULL","REAL","UTF8String","IA5String","PrintableString","NumericString","VisibleString","GeneralizedTime","UTCTime","OCTET STRING","BIT STRING",NULL};
 if(!mulib_ridl_type_name_(p,f->type,sizeof(f->type)))return 0;
 if(p->dialect==MULIB_RECORD_PROTO3)return mulib_ridl_in_(f->type,proto)||mulib_ridl_bad_(p,"unsupported protobuf scalar");
 if(p->dialect==MULIB_RECORD_THRIFT){
   if(!strcmp(f->type,"list")){
     f->flags|=MULIB_RECORD_REPEATED;
     if(!mulib_ridl_need_(p,"<")||!mulib_ridl_type_name_(p,f->type,sizeof(f->type))||!mulib_ridl_need_(p,">"))return 0;
   }return mulib_ridl_in_(f->type,thrift)||mulib_ridl_bad_(p,"unsupported Thrift scalar");
 }
 if(p->dialect==MULIB_RECORD_WIT){
   int opt=0,list=0;
   if(!strcmp(f->type,"option")){
     opt=1;f->flags|=MULIB_RECORD_NULLABLE;
     if(!mulib_ridl_need_(p,"<")||!mulib_ridl_type_name_(p,f->type,sizeof(f->type)))return 0;
   }
   if(!strcmp(f->type,"list")){
     list=1;f->flags|=MULIB_RECORD_REPEATED;
     if(!mulib_ridl_need_(p,"<")||!mulib_ridl_type_name_(p,f->type,sizeof(f->type)))return 0;
   }
   return (mulib_ridl_in_(f->type,wit)&&(!list||mulib_ridl_need_(p,">"))&&(!opt||mulib_ridl_need_(p,">")))||mulib_ridl_bad_(p,"unsupported WIT type");
 }
 if(p->dialect==MULIB_RECORD_CDDL)return mulib_ridl_in_(f->type,cddl)||mulib_ridl_bad_(p,"unsupported CDDL type");
 if(p->dialect==MULIB_RECORD_ASN1){
   if(!strcmp(f->type,"OCTET")||!strcmp(f->type,"BIT")){
     if(!mulib_ridl_need_(p,"STRING"))return 0;
     strcat(f->type," STRING");
   }return mulib_ridl_in_(f->type,asn)||mulib_ridl_bad_(p,"unsupported ASN.1 type");
 }return 0;
}
static int mulib_ridl_reserved_(mulib_ridl_parser_*p,mulib_record_schema_t*s){
 if(!mulib_ridl_skip_(p))return 0;
 int strings=p->at<p->n&&p->p[p->at]=='"';
 do{
   if(s->reserved_count==MULIB_RECORD_IDL_MAX_RESERVED)return mulib_ridl_bad_(p,"reserve count limit");
   mulib_record_reserved_t *r=&s->reserved[s->reserved_count++];
   if(strings){if(!mulib_ridl_quoted_(p,r->name,sizeof(r->name))||!r->name[0])return 0;}
   else{
     if(!mulib_ridl_num_(p,&r->first))return 0;
     r->last=r->first;
     if(mulib_ridl_take_(p,"to")){
       if(mulib_ridl_take_(p,"max"))r->last=536870911;
       else if(!mulib_ridl_num_(p,&r->last))return 0;
     }
   }
 }while(mulib_ridl_take_(p,","));
 return mulib_ridl_need_(p,";");
}
static int mulib_ridl_proto_(mulib_ridl_parser_*p,mulib_record_schema_t*s){
 char version[32];
 if(!mulib_ridl_need_(p,"syntax")||!mulib_ridl_need_(p,"=")||!mulib_ridl_quoted_(p,version,sizeof(version))||
    strcmp(version,"proto3")||!mulib_ridl_need_(p,";"))return mulib_ridl_bad_(p,"explicit proto3 syntax required");
 if(mulib_ridl_take_(p,"package")){
   if(!mulib_ridl_name_(p,s->scope,sizeof(s->scope)))return 0;
   while(mulib_ridl_take_(p,".")){
     size_t n=strlen(s->scope);if(n+2>=sizeof(s->scope))return mulib_ridl_bad_(p,"package too long");
     s->scope[n]='.';if(!mulib_ridl_name_(p,s->scope+n+1,sizeof(s->scope)-n-1))return 0;
   }if(!mulib_ridl_need_(p,";"))return 0;
 }
 if(!mulib_ridl_need_(p,"message")||!mulib_ridl_declname_(p,s->name,sizeof(s->name))||!mulib_ridl_need_(p,"{"))return 0;
 while(!mulib_ridl_take_(p,"}")){
   if(mulib_ridl_take_(p,"reserved")){if(!mulib_ridl_reserved_(p,s))return 0;continue;}
   if(mulib_ridl_take_(p,";"))continue;
   if(s->field_count==MULIB_RECORD_IDL_MAX_FIELDS)return mulib_ridl_bad_(p,"field count limit");
   mulib_record_field_t *f=&s->fields[s->field_count++];
   if(mulib_ridl_take_(p,"optional"))f->flags=MULIB_RECORD_OPTIONAL;
   else if(mulib_ridl_take_(p,"repeated"))f->flags=MULIB_RECORD_REPEATED;
   else f->flags=MULIB_RECORD_IMPLICIT;
   if(!mulib_ridl_type_(p,f)||!mulib_ridl_declname_(p,f->name,sizeof(f->name))||!mulib_ridl_need_(p,"=")||
      !mulib_ridl_num_(p,&f->number)||!mulib_ridl_need_(p,";"))return 0;
 }(void)mulib_ridl_take_(p,";");return 1;
}
static int mulib_ridl_record_(mulib_ridl_parser_*p,mulib_record_schema_t*s){
 if(p->dialect==MULIB_RECORD_THRIFT){if(!mulib_ridl_need_(p,"struct")||!mulib_ridl_declname_(p,s->name,sizeof(s->name)))return 0;}
 else if(p->dialect==MULIB_RECORD_WIT){if(!mulib_ridl_need_(p,"record")||!mulib_ridl_declname_(p,s->name,sizeof(s->name)))return 0;}
 else if(p->dialect==MULIB_RECORD_CDDL){if(!mulib_ridl_declname_(p,s->name,sizeof(s->name))||!mulib_ridl_need_(p,"="))return 0;}
 else if(p->dialect==MULIB_RECORD_ASN1){
   if(!mulib_ridl_name_(p,s->scope,sizeof(s->scope))||!mulib_ridl_need_(p,"DEFINITIONS")||
      !mulib_ridl_need_(p,"::=")||!mulib_ridl_need_(p,"BEGIN")||
      !mulib_ridl_declname_(p,s->name,sizeof(s->name))||!mulib_ridl_need_(p,"::=")||!mulib_ridl_need_(p,"SEQUENCE"))return 0;
   if(!(s->scope[0]>='A'&&s->scope[0]<='Z'&&s->name[0]>='A'&&s->name[0]<='Z'))return mulib_ridl_bad_(p,"ASN.1 module/type names must begin uppercase");
 }
 if(!mulib_ridl_need_(p,"{"))return 0;
 while(!mulib_ridl_take_(p,"}")){
   if(s->field_count==MULIB_RECORD_IDL_MAX_FIELDS)return mulib_ridl_bad_(p,"field count limit");
   mulib_record_field_t*f=&s->fields[s->field_count++];f->flags=MULIB_RECORD_REQUIRED;
   if(p->dialect==MULIB_RECORD_THRIFT){
     if(!mulib_ridl_num_(p,&f->number)||!mulib_ridl_need_(p,":"))return 0;
     if(mulib_ridl_take_(p,"optional"))f->flags=MULIB_RECORD_OPTIONAL;
     else if(!mulib_ridl_need_(p,"required"))return 0;
     if(!mulib_ridl_type_(p,f)||!mulib_ridl_declname_(p,f->name,sizeof(f->name)))return 0;
   }else if(p->dialect==MULIB_RECORD_ASN1){
     if(!mulib_ridl_declname_(p,f->name,sizeof(f->name))||!(f->name[0]>='a'&&f->name[0]<='z')||!mulib_ridl_type_(p,f))return mulib_ridl_bad_(p,"invalid sequence member");
     if(mulib_ridl_take_(p,"OPTIONAL"))f->flags=MULIB_RECORD_OPTIONAL;
   }else{
     if(p->dialect==MULIB_RECORD_CDDL&&mulib_ridl_take_(p,"?"))f->flags=MULIB_RECORD_OPTIONAL;
     if(!mulib_ridl_declname_(p,f->name,sizeof(f->name))||!mulib_ridl_need_(p,":")||!mulib_ridl_type_(p,f))return 0;
   }
   if(mulib_ridl_take_(p,"}"))break;
   if(!mulib_ridl_take_(p,",")&&!(p->dialect==MULIB_RECORD_THRIFT&&mulib_ridl_take_(p,";")))return mulib_ridl_bad_(p,"field separator expected");
   if(p->dialect==MULIB_RECORD_ASN1){
     if(!mulib_ridl_skip_(p))return 0;
     if(p->at<p->n&&p->p[p->at]=='}')return mulib_ridl_bad_(p,"trailing comma in SEQUENCE");
   }
 }
 if(p->dialect==MULIB_RECORD_ASN1&&!mulib_ridl_need_(p,"END"))return 0;
 return 1;
}
static int mulib_ridl_z_(const char*s,size_t n){return memchr(s,0,n)!=NULL;}
static int mulib_ridl_numbered_(mulib_record_idl_dialect_t d){return d==MULIB_RECORD_PROTO3||d==MULIB_RECORD_THRIFT;}
int mulib_record_schema_check(const mulib_record_schema_t*s){
 if(!s||s->dialect<MULIB_RECORD_PROTO3||s->dialect>MULIB_RECORD_AVRO||!s->name[0]||
    !mulib_ridl_z_(s->name,sizeof(s->name))||!mulib_ridl_z_(s->scope,sizeof(s->scope))||
    s->field_count>MULIB_RECORD_IDL_MAX_FIELDS||s->reserved_count>MULIB_RECORD_IDL_MAX_RESERVED||
    (s->reserved_count&&s->dialect!=MULIB_RECORD_PROTO3))return 0;
 for(size_t i=0;i<s->reserved_count;i++){
   const mulib_record_reserved_t*r=&s->reserved[i];
   if(!mulib_ridl_z_(r->name,sizeof(r->name)))return 0;
   if(r->name[0]){if(r->first||r->last)return 0;}
   else if(r->first<=0||r->last<r->first||r->last>536870911)return 0;
   for(size_t j=0;j<i;j++){
     const mulib_record_reserved_t*q=&s->reserved[j];
     if((r->name[0]&&q->name[0]&&!strcmp(r->name,q->name))||
       (!r->name[0]&&!q->name[0]&&r->first<=q->last&&q->first<=r->last))return 0;
   }
 }
 for(size_t i=0;i<s->field_count;i++){
   const mulib_record_field_t*f=&s->fields[i];unsigned presence=f->flags&(MULIB_RECORD_REQUIRED|MULIB_RECORD_OPTIONAL|MULIB_RECORD_IMPLICIT);
   if(!f->name[0]||!f->type[0]||!mulib_ridl_z_(f->name,sizeof(f->name))||!mulib_ridl_z_(f->type,sizeof(f->type))||
      !mulib_ridl_z_(f->default_value,sizeof(f->default_value))||
      (f->flags&~63u)||(presence&&(presence&(presence-1)))||
      (!presence&&!(f->flags&MULIB_RECORD_REPEATED))||
      (!(f->flags&MULIB_RECORD_HAS_DEFAULT)&&f->default_value[0]))return 0;
   if(s->dialect==MULIB_RECORD_PROTO3&&
      (f->number<=0||f->number>536870911||(f->number>=19000&&f->number<=19999)))return 0;
   if(s->dialect==MULIB_RECORD_THRIFT&&(f->number<=0||f->number>32767))return 0;
   if(!mulib_ridl_numbered_(s->dialect)&&f->number)return 0;
   for(size_t j=0;j<i;j++)if(!strcmp(f->name,s->fields[j].name)||(f->number&&f->number==s->fields[j].number))return 0;
   if(s->dialect==MULIB_RECORD_ASN1&&(f->flags&MULIB_RECORD_OPTIONAL)){
     for(size_t j=i+1;j<s->field_count;j++){
       if(!mulib_ridl_z_(s->fields[j].type,sizeof(s->fields[j].type)))return 0;
       if(!strcmp(f->type,s->fields[j].type))return 0;
       if(!(s->fields[j].flags&MULIB_RECORD_OPTIONAL))break;
     }
   }
   for(size_t j=0;j<s->reserved_count;j++){const mulib_record_reserved_t*r=&s->reserved[j];
     if((r->name[0]&&!strcmp(f->name,r->name))||(!r->name[0]&&f->number>=r->first&&f->number<=r->last))return 0;
   }
 }return 1;
}
int mulib_record_idl_parse(mulib_record_idl_dialect_t dialect,const char*src,size_t n,mulib_record_schema_t*out,mulib_record_idl_error_t*e){
 if(e){e->offset=0;e->message=NULL;}
 mulib_ridl_parser_ p={src,n,0,dialect,e,0};
 if(!out||!src||n>1048576||memchr(src,0,n)||dialect<MULIB_RECORD_PROTO3||dialect>MULIB_RECORD_CDDL)return mulib_ridl_bad_(&p,"bad argument or input limit");
 mulib_record_schema_t*s=(mulib_record_schema_t*)calloc(1,sizeof(*s));if(!s)return mulib_ridl_bad_(&p,"allocation failure");
 s->dialect=dialect;
 int ok=dialect==MULIB_RECORD_PROTO3?mulib_ridl_proto_(&p,s):mulib_ridl_record_(&p,s);
 if(ok)ok=mulib_ridl_skip_(&p)&&p.at==n;
 if(ok)ok=mulib_record_schema_check(s);
 if(ok)*out=*s;else mulib_ridl_bad_(&p,"invalid, conflicting, or unsupported declaration");
 free(s);return ok;
}
static mulib_record_compat_t mulib_ridl_diff_(mulib_record_compat_error_t*e,mulib_record_compat_t c,size_t w,size_t r){
 if(e){e->code=c;e->writer_index=w;e->reader_index=r;}return c;
}
static size_t mulib_ridl_find_(const mulib_record_schema_t*s,const mulib_record_field_t*f){
 for(size_t i=0;i<s->field_count;i++)
   if(f->number?f->number==s->fields[i].number:!strcmp(f->name,s->fields[i].name))return i;
 return SIZE_MAX;
}
mulib_record_compat_t mulib_record_schema_compatible(const mulib_record_schema_t*w,const mulib_record_schema_t*r,unsigned policy,mulib_record_compat_error_t*e){
 if(!mulib_record_schema_check(w)||!mulib_record_schema_check(r)||(policy&~3u))return mulib_ridl_diff_(e,MULIB_RECORD_BAD_SCHEMA,SIZE_MAX,SIZE_MAX);
 if(w->dialect!=r->dialect||strcmp(w->name,r->name)||strcmp(w->scope,r->scope))return mulib_ridl_diff_(e,MULIB_RECORD_CHANGED_IDENTITY,SIZE_MAX,SIZE_MAX);
 if(w->dialect==MULIB_RECORD_ASN1||w->dialect==MULIB_RECORD_WIT){
   /* Positional/changing ABI layouts cannot be certified by name matching. */
   if(w->field_count!=r->field_count)return mulib_ridl_diff_(e,MULIB_RECORD_ORDER_CHANGED,SIZE_MAX,SIZE_MAX);
 }
 for(size_t i=0;i<w->field_count;i++){
   const mulib_record_field_t*f=&w->fields[i];size_t j=mulib_ridl_find_(r,f);
   if(j==SIZE_MAX){
     /* Avro readers ignore writer-only fields; map-based IDLs require explicit policy. */
     if(!(policy&MULIB_RECORD_READER_IGNORES_UNKNOWN)&&w->dialect!=MULIB_RECORD_AVRO)
       return mulib_ridl_diff_(e,MULIB_RECORD_REMOVED_FIELD,i,j);
     if((policy&MULIB_RECORD_REQUIRE_RESERVED_REMOVALS)&&w->dialect==MULIB_RECORD_PROTO3){
       int reserved=0;for(size_t k=0;k<r->reserved_count;k++){const mulib_record_reserved_t*x=&r->reserved[k];if(!x->name[0]&&f->number>=x->first&&f->number<=x->last)reserved=1;}
       if(!reserved)return mulib_ridl_diff_(e,MULIB_RECORD_REMOVED_FIELD,i,j);
     }
     continue;
   }
   const mulib_record_field_t*g=&r->fields[j];
   if((w->dialect==MULIB_RECORD_ASN1||w->dialect==MULIB_RECORD_WIT)&&i!=j)return mulib_ridl_diff_(e,MULIB_RECORD_ORDER_CHANGED,i,j);
   /* Deliberately conservative: names and IDs must remain stable. */
   if(strcmp(f->name,g->name))return mulib_ridl_diff_(e,MULIB_RECORD_REUSED_NUMBER,i,j);
   if(strcmp(f->type,g->type)||((f->flags^g->flags)&(MULIB_RECORD_REPEATED|MULIB_RECORD_NULLABLE|MULIB_RECORD_IMPLICIT)))
     return mulib_ridl_diff_(e,MULIB_RECORD_CHANGED_TYPE,i,j);
   if(w->dialect==MULIB_RECORD_ASN1&&((f->flags^g->flags)&(MULIB_RECORD_OPTIONAL|MULIB_RECORD_REQUIRED)))
     return mulib_ridl_diff_(e,MULIB_RECORD_CHANGED_TYPE,i,j);
   if(!(f->flags&MULIB_RECORD_REQUIRED)&&(g->flags&MULIB_RECORD_REQUIRED)&&!(g->flags&MULIB_RECORD_HAS_DEFAULT))
     return mulib_ridl_diff_(e,MULIB_RECORD_REQUIRED_ADDITION,i,j);
   if(((f->flags^g->flags)&MULIB_RECORD_HAS_DEFAULT)||strcmp(f->default_value,g->default_value))
     return mulib_ridl_diff_(e,MULIB_RECORD_CHANGED_DEFAULT,i,j);
 }
 for(size_t j=0;j<r->field_count;j++){
   const mulib_record_field_t*g=&r->fields[j];size_t i=mulib_ridl_find_(w,g);
   if(i!=SIZE_MAX)continue;
   if(g->number)for(size_t k=0;k<w->field_count;k++)if(!strcmp(w->fields[k].name,g->name))return mulib_ridl_diff_(e,MULIB_RECORD_CHANGED_IDENTITY,k,j);
   if(w->dialect==MULIB_RECORD_PROTO3)for(size_t k=0;k<w->reserved_count;k++){
     const mulib_record_reserved_t*x=&w->reserved[k];
     if((x->name[0]&&!strcmp(g->name,x->name))||(!x->name[0]&&g->number>=x->first&&g->number<=x->last))return mulib_ridl_diff_(e,MULIB_RECORD_REUSED_NUMBER,i,j);
   }
   if((g->flags&MULIB_RECORD_REQUIRED)&&!(g->flags&MULIB_RECORD_HAS_DEFAULT))return mulib_ridl_diff_(e,MULIB_RECORD_REQUIRED_ADDITION,i,j);
 }
 return mulib_ridl_diff_(e,MULIB_RECORD_COMPATIBLE,SIZE_MAX,SIZE_MAX);
}
#endif
