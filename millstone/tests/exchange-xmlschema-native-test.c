#define MULIB_IMPL_XML_SCHEMA
#include "mulib-xml-schema.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
static void check(mulib_xml_schema_kind_t k,const char*s,const char *good,const char *bad){
 mulib_xml_schema_error_t e;
 mulib_xml_schema_t*p=mulib_xml_schema_compile(k,s,strlen(s),&e);
 if(!p)fprintf(stderr,"Compilation failed: %s\n",e.message);
 assert(p);
 int rc=mulib_xml_schema_validate(p,good,strlen(good),&e); if(rc!=1)fprintf(stderr,"kind %d: %s (%d)\n",k,e.message,rc); assert(rc==MULIB_XML_SCHEMA_VALID);
 assert(mulib_xml_schema_validate(p,bad,strlen(bad),&e)==MULIB_XML_SCHEMA_INVALID);
 const char*dtd="<!DOCTYPE x SYSTEM 'file:///etc/passwd'><x/>";
 assert(mulib_xml_schema_validate(p,dtd,strlen(dtd),&e)==MULIB_XML_SCHEMA_DOCUMENT_ERROR);
 mulib_xml_schema_destroy(p);
}
int main(void){
 check(MULIB_XML_XSD,"<xs:schema xmlns:xs='http://www.w3.org/2001/XMLSchema'><xs:element name='x' type='xs:int'/></xs:schema>","<x>42</x>","<x>a</x>");
 check(MULIB_XML_RELAXNG,"<element xmlns='http://relaxng.org/ns/structure/1.0' name='x'><element name='y'><text/></element></element>","<x><y>42</y></x>","<x/>");
 check(MULIB_XML_SCHEMATRON,"<schema xmlns='http://purl.oclc.org/dsdl/schematron'><pattern id='p'><rule context='x'><assert test='@a'>attribute a required</assert></rule></pattern></schema>","<x a='ok'/>","<x/>");
 const char *external="<xs:schema xmlns:xs='http://www.w3.org/2001/XMLSchema'><xs:include schemaLocation='file:///etc/passwd'/></xs:schema>";
 assert(!mulib_xml_schema_compile(MULIB_XML_XSD,external,strlen(external),NULL));
 const char*ng="<externalRef xmlns='http://relaxng.org/ns/structure/1.0' href='file:///etc/passwd'/>";
 assert(!mulib_xml_schema_compile(MULIB_XML_RELAXNG,ng,strlen(ng),NULL));
 const char*sc="<schema xmlns='http://purl.oclc.org/dsdl/schematron'><phase id='p'/></schema>";
 assert(!mulib_xml_schema_compile(MULIB_XML_SCHEMATRON,sc,strlen(sc),NULL));
 puts("XSD, Relax NG, Schematron: 12 cases");
}
