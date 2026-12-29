/** @file mulib-xml-schema.h
 * @brief Optional libxml2 XSD 1.0, Relax NG XML syntax and restricted
 * Schematron validator. In-memory UTF-8, no DTD/import/include processing.
 * Define MULIB_IMPL_XML_SCHEMA and compile with libxml2 flags. */
#ifndef MULIB_XML_SCHEMA_H
#define MULIB_XML_SCHEMA_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef enum mulib_xml_schema_kind {
 MULIB_XML_XSD=1,MULIB_XML_RELAXNG,MULIB_XML_SCHEMATRON
} mulib_xml_schema_kind_t;
typedef enum mulib_xml_schema_result {
 MULIB_XML_SCHEMA_VALID=1,MULIB_XML_SCHEMA_INVALID=0,
 MULIB_XML_SCHEMA_ERROR=-1,MULIB_XML_SCHEMA_DOCUMENT_ERROR=-2,
 MULIB_XML_SCHEMA_LIMIT=-3,MULIB_XML_SCHEMA_BACKEND_ERROR=-4
} mulib_xml_schema_result_t;
typedef struct mulib_xml_schema mulib_xml_schema_t;
typedef struct mulib_xml_schema_error {
 mulib_xml_schema_result_t code;
 const char *message; /* static string */
} mulib_xml_schema_error_t;
/* Compile a standalone schema. No network/filesystem I/O requested. */
mulib_xml_schema_t *mulib_xml_schema_compile(mulib_xml_schema_kind_t kind,
 const char *src,size_t length,mulib_xml_schema_error_t *error);
mulib_xml_schema_result_t mulib_xml_schema_validate(const mulib_xml_schema_t *schema,
 const char *xml,size_t length,mulib_xml_schema_error_t *error);
void mulib_xml_schema_destroy(mulib_xml_schema_t *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_XML_SCHEMA) && !defined(MULIB_XML_SCHEMA_IMPLEMENTED)
#define MULIB_XML_SCHEMA_IMPLEMENTED
#include <libxml/parser.h>
#include <libxml/tree.h>
#include <libxml/xmlschemas.h>
#include <libxml/relaxng.h>
#include <libxml/schematron.h>
#include <libxml/xmlversion.h>
#include <stdlib.h>
#include <string.h>
struct mulib_xml_schema {
 mulib_xml_schema_kind_t kind;
 xmlDocPtr doc;
 union {
#ifdef LIBXML_SCHEMAS_ENABLED
  xmlSchemaPtr xsd;
  xmlRelaxNGPtr rng;
#endif
#ifdef LIBXML_SCHEMATRON_ENABLED
  xmlSchematronPtr sch;
#endif
  void *dummy;
 } impl;
};
static mulib_xml_schema_result_t mulib_xschema_bad_(mulib_xml_schema_error_t*e,mulib_xml_schema_result_t c,const char*m){
 if(e){e->code=c;e->message=m;}return c;
}
/* Do not install or alter libxml2 global callbacks. Reject markup declaring
 * DTDs even in comments (conservative), and reject non-UTF-8/NUL input. No
 * LOADDTD, NOENT, DTDVALID, XINCLUDE, HUGE, or RECOVER parser options. */
static xmlDocPtr mulib_xschema_xml_(const char*s,size_t n,mulib_xml_schema_error_t*e,mulib_xml_schema_result_t bad){
 if(n>4u*1024u*1024u){mulib_xschema_bad_(e,MULIB_XML_SCHEMA_LIMIT,"4 MiB XML limit");return NULL;}
 if(!s||!n||memchr(s,0,n)){mulib_xschema_bad_(e,bad,"invalid UTF-8 XML span");return NULL;}
 for(size_t i=0;n>=9&&i<=n-9;i++)if(!memcmp(s+i,"<!DOCTYPE",9)){
   mulib_xschema_bad_(e,bad,"DOCTYPE prohibited");return NULL;
 }
 xmlDocPtr d=xmlReadMemory(s,(int)n,NULL,"UTF-8",XML_PARSE_NONET|XML_PARSE_NOERROR|XML_PARSE_NOWARNING);
 if(!d||d->intSubset||d->extSubset||!xmlDocGetRootElement(d)){
   if(d)xmlFreeDoc(d);
   mulib_xschema_bad_(e,bad,"malformed XML or prohibited DTD");return NULL;
 }return d;
}
static int mulib_xschema_local_(xmlNodePtr n,const char*s){return xmlStrEqual(n->name,BAD_CAST s);}
static int mulib_xschema_ns_(xmlNodePtr n,const char*s){return n->ns&&xmlStrEqual(n->ns->href,BAD_CAST s);}
static int mulib_xschema_hasattr_(xmlNodePtr n,const char*s){
 xmlChar*v=xmlGetNoNsProp(n,BAD_CAST s);
 int ok=v&&v[0];if(v)xmlFree(v);return ok;
}
static int mulib_xschema_child_(xmlNodePtr n,const char*s){
 for(xmlNodePtr c=n->children;c;c=c->next)
   if(c->type==XML_ELEMENT_NODE&&mulib_xschema_local_(c,s))return 1;
 return 0;
}
static int mulib_xschema_sch_shape_(xmlNodePtr n){
 xmlNodePtr p=n->parent;
 if(mulib_xschema_local_(n,"schema"))
   return p&&p->type==XML_DOCUMENT_NODE&&mulib_xschema_child_(n,"pattern");
 if(!p||p->type!=XML_ELEMENT_NODE)return 0;
 if(mulib_xschema_local_(n,"pattern"))
   return mulib_xschema_local_(p,"schema")&&(mulib_xschema_hasattr_(n,"id")||mulib_xschema_hasattr_(n,"name"))&&mulib_xschema_child_(n,"rule");
 if(mulib_xschema_local_(n,"rule"))
   return mulib_xschema_local_(p,"pattern")&&mulib_xschema_hasattr_(n,"context")&&
      (mulib_xschema_child_(n,"assert")||mulib_xschema_child_(n,"report"));
 if(mulib_xschema_local_(n,"assert")||mulib_xschema_local_(n,"report"))
   return mulib_xschema_local_(p,"rule")&&mulib_xschema_hasattr_(n,"test");
 if(mulib_xschema_local_(n,"ns"))
   return mulib_xschema_local_(p,"schema")&&mulib_xschema_hasattr_(n,"prefix")&&mulib_xschema_hasattr_(n,"uri");
 if(mulib_xschema_local_(n,"title"))
   return mulib_xschema_local_(p,"schema")||mulib_xschema_local_(p,"pattern");
 return 0;
}
static int mulib_xschema_scan_(xmlNodePtr n,int schema,mulib_xml_schema_kind_t kind,size_t d,size_t*count){
 if(d>128)return 0;
 for(;n;n=n->next){
   if(++*count>100000)return 0;
   if(n->type==XML_ENTITY_REF_NODE||n->type==XML_DTD_NODE)return 0;
   if(schema&&n->type==XML_ELEMENT_NODE){
      if(kind==MULIB_XML_XSD&&mulib_xschema_ns_(n,"http://www.w3.org/2001/XMLSchema")&&
         (mulib_xschema_local_(n,"include")||mulib_xschema_local_(n,"import")||
          mulib_xschema_local_(n,"redefine")||mulib_xschema_local_(n,"override")))return 0;
      if(kind==MULIB_XML_RELAXNG&&mulib_xschema_ns_(n,"http://relaxng.org/ns/structure/1.0")&&
         (mulib_xschema_local_(n,"include")||mulib_xschema_local_(n,"externalRef")))return 0;
     if(kind==MULIB_XML_SCHEMATRON){
       if(!mulib_xschema_ns_(n,"http://purl.oclc.org/dsdl/schematron"))return 0;
       /* Restrict to implemented XPath 1.0 assertions, reports, and ns.
        * No abstract patterns, phases, XSLT extensions or rule inclusion. */
       int allowed=mulib_xschema_local_(n,"schema")||mulib_xschema_local_(n,"pattern")||
         mulib_xschema_local_(n,"rule")||mulib_xschema_local_(n,"assert")||
         mulib_xschema_local_(n,"report")||mulib_xschema_local_(n,"ns")||mulib_xschema_local_(n,"title");
       if(!allowed||!mulib_xschema_sch_shape_(n))return 0;
       for(xmlAttrPtr a=n->properties;a;a=a->next){
         if(a->ns)return 0;
         const char *k=(const char*)a->name;
         if(mulib_xschema_local_(n,"schema")&&!strcmp(k,"queryBinding")){
           xmlChar *v=xmlNodeListGetString(n->doc,a->children,1);
           int ok=v&&xmlStrEqual(v,BAD_CAST "xslt");if(v)xmlFree(v);if(!ok)return 0;
         }else if(!strcmp(k,"id"))continue;
         else if(mulib_xschema_local_(n,"rule")&&!strcmp(k,"context"))continue;
         else if((mulib_xschema_local_(n,"assert")||mulib_xschema_local_(n,"report"))&&!strcmp(k,"test"))continue;
         else if(mulib_xschema_local_(n,"ns")&&(!strcmp(k,"prefix")||!strcmp(k,"uri")))continue;
         else if(mulib_xschema_local_(n,"pattern")&&!strcmp(k,"name"))continue;
         else return 0;
       }
     }
   }
   if(n->children&&!mulib_xschema_scan_(n->children,schema,kind,d+1,count))return 0;
 }return 1;
}
#if defined(LIBXML_SCHEMAS_ENABLED)
static void mulib_xschema_quiet_(void*data,const char*fmt,...){(void)data;(void)fmt;}
#endif
#if defined(LIBXML_SCHEMATRON_ENABLED)
/* xmlStructuredErrorFunc changed const qualification in libxml2 2.12. */
#if LIBXML_VERSION >= 21200
static void mulib_xschema_quiet_struct_(void*data,const xmlError*error)
#else
static void mulib_xschema_quiet_struct_(void*data,xmlErrorPtr error)
#endif
{(void)data;(void)error;}
#endif
mulib_xml_schema_t *mulib_xml_schema_compile(mulib_xml_schema_kind_t kind,const char*src,size_t n,mulib_xml_schema_error_t*e){
 if(kind<MULIB_XML_XSD||kind>MULIB_XML_SCHEMATRON){mulib_xschema_bad_(e,MULIB_XML_SCHEMA_ERROR,"unknown schema language");return NULL;}
 xmlDocPtr d=mulib_xschema_xml_(src,n,e,MULIB_XML_SCHEMA_ERROR);if(!d)return NULL;
 xmlNodePtr root=xmlDocGetRootElement(d);size_t count=0;
 int root_ok=kind==MULIB_XML_XSD?(mulib_xschema_ns_(root,"http://www.w3.org/2001/XMLSchema")&&mulib_xschema_local_(root,"schema")):
      kind==MULIB_XML_RELAXNG?mulib_xschema_ns_(root,"http://relaxng.org/ns/structure/1.0"):
      (mulib_xschema_ns_(root,"http://purl.oclc.org/dsdl/schematron")&&mulib_xschema_local_(root,"schema"));
 if(!root_ok||!mulib_xschema_scan_(root,1,kind,0,&count)){
   xmlFreeDoc(d);mulib_xschema_bad_(e,MULIB_XML_SCHEMA_ERROR,"unsupported schema root, feature, or structural limit");return NULL;
 }
 mulib_xml_schema_t*s=(mulib_xml_schema_t*)calloc(1,sizeof(*s));
 if(!s){xmlFreeDoc(d);mulib_xschema_bad_(e,MULIB_XML_SCHEMA_BACKEND_ERROR,"allocation failure");return NULL;}
 s->kind=kind;s->doc=d;int ok=0,supported=0;
#ifdef LIBXML_SCHEMAS_ENABLED
 if(kind==MULIB_XML_XSD){
   supported=1;xmlSchemaParserCtxtPtr p=xmlSchemaNewDocParserCtxt(d);
   if(p){xmlSchemaSetParserErrors(p,mulib_xschema_quiet_,mulib_xschema_quiet_,NULL);
     s->impl.xsd=xmlSchemaParse(p);xmlSchemaFreeParserCtxt(p);ok=s->impl.xsd!=NULL;}
 }else if(kind==MULIB_XML_RELAXNG){
   supported=1;xmlRelaxNGParserCtxtPtr p=xmlRelaxNGNewDocParserCtxt(d);
   if(p){xmlRelaxNGSetParserErrors(p,mulib_xschema_quiet_,mulib_xschema_quiet_,NULL);
     s->impl.rng=xmlRelaxNGParse(p);xmlRelaxNGFreeParserCtxt(p);ok=s->impl.rng!=NULL;}
 }
#endif
#ifdef LIBXML_SCHEMATRON_ENABLED
 if(kind==MULIB_XML_SCHEMATRON){
   supported=1;xmlSchematronParserCtxtPtr p=xmlSchematronNewDocParserCtxt(d);
   if(p){s->impl.sch=xmlSchematronParse(p);xmlSchematronFreeParserCtxt(p);ok=s->impl.sch!=NULL;}
 }
#endif
 if(!ok){mulib_xml_schema_destroy(s);mulib_xschema_bad_(e,supported?MULIB_XML_SCHEMA_ERROR:MULIB_XML_SCHEMA_BACKEND_ERROR,
      supported?"schema compilation failed":"libxml2 feature disabled");return NULL;}
 mulib_xschema_bad_(e,MULIB_XML_SCHEMA_VALID,NULL);return s;
}
mulib_xml_schema_result_t mulib_xml_schema_validate(const mulib_xml_schema_t*s,const char*src,size_t n,mulib_xml_schema_error_t*e){
 if(!s)return mulib_xschema_bad_(e,MULIB_XML_SCHEMA_ERROR,"NULL schema");
 mulib_xml_schema_error_t temp;
 xmlDocPtr d=mulib_xschema_xml_(src,n,&temp,MULIB_XML_SCHEMA_DOCUMENT_ERROR);
 if(!d)return mulib_xschema_bad_(e,temp.code,temp.message);
 size_t count=0;
 if(!mulib_xschema_scan_(xmlDocGetRootElement(d),0,s->kind,0,&count)){
   xmlFreeDoc(d);return mulib_xschema_bad_(e,MULIB_XML_SCHEMA_LIMIT,"XML tree limit");
 }
 int rc=-1;
#ifdef LIBXML_SCHEMAS_ENABLED
 if(s->kind==MULIB_XML_XSD){
   xmlSchemaValidCtxtPtr v=xmlSchemaNewValidCtxt(s->impl.xsd);
   if(v){xmlSchemaSetValidErrors(v,mulib_xschema_quiet_,mulib_xschema_quiet_,NULL);
     rc=xmlSchemaValidateDoc(v,d);xmlSchemaFreeValidCtxt(v);}
 }else if(s->kind==MULIB_XML_RELAXNG){
   xmlRelaxNGValidCtxtPtr v=xmlRelaxNGNewValidCtxt(s->impl.rng);
   if(v){xmlRelaxNGSetValidErrors(v,mulib_xschema_quiet_,mulib_xschema_quiet_,NULL);
     rc=xmlRelaxNGValidateDoc(v,d);xmlRelaxNGFreeValidCtxt(v);}
 }
#endif
#ifdef LIBXML_SCHEMATRON_ENABLED
 if(s->kind==MULIB_XML_SCHEMATRON){
   xmlSchematronValidCtxtPtr v=xmlSchematronNewValidCtxt(s->impl.sch,XML_SCHEMATRON_OUT_ERROR);
   if(v){xmlSchematronSetValidStructuredErrors(v,mulib_xschema_quiet_struct_,NULL);
     rc=xmlSchematronValidateDoc(v,d);xmlSchematronFreeValidCtxt(v);}
 }
#endif
 xmlFreeDoc(d);
 if(rc<0)return mulib_xschema_bad_(e,MULIB_XML_SCHEMA_BACKEND_ERROR,"validation backend error");
 return mulib_xschema_bad_(e,rc?MULIB_XML_SCHEMA_INVALID:MULIB_XML_SCHEMA_VALID,rc?"instance does not conform":NULL);
}
void mulib_xml_schema_destroy(mulib_xml_schema_t*s){
 if(!s)return;
#ifdef LIBXML_SCHEMAS_ENABLED
 if(s->kind==MULIB_XML_XSD&&s->impl.xsd)xmlSchemaFree(s->impl.xsd);
 if(s->kind==MULIB_XML_RELAXNG&&s->impl.rng)xmlRelaxNGFree(s->impl.rng);
#endif
#ifdef LIBXML_SCHEMATRON_ENABLED
 if(s->kind==MULIB_XML_SCHEMATRON&&s->impl.sch)xmlSchematronFree(s->impl.sch);
#endif
 xmlFreeDoc(s->doc);free(s);
}
#endif
