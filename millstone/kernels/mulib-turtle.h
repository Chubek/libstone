/** @file mulib-turtle.h Convenience API for the RDF text profile. */
#ifndef MULIB_TURTLE_H
#define MULIB_TURTLE_H
#include "mulib-rdf-text.h"
#ifdef __cplusplus
extern "C" {
#endif
int mulib_turtle_parse(const char *text,size_t length,mulib_rdf_statement_fn statement,mulib_rdf_prefix_fn prefix,void *user,size_t *error_offset);
char *mulib_turtle_write(const mulib_rdf_statement *statement);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_TURTLE) && !defined(MULIB_TURTLE_IMPLEMENTED)
#define MULIB_TURTLE_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
int mulib_turtle_parse(const char *t,size_t n,mulib_rdf_statement_fn s,mulib_rdf_prefix_fn p,void *u,size_t *e){return mulib_rdf_text_parse(MULIB_RDF_TURTLE,t,n,s,p,u,e);}
char *mulib_turtle_write(const mulib_rdf_statement *s){return mulib_rdf_text_write(MULIB_RDF_TURTLE,s);}
#ifdef __cplusplus
}
#endif
#endif
