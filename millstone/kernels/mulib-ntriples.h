/** @file mulib-ntriples.h Convenience API for the RDF text profile. */
#ifndef MULIB_NTRIPLES_H
#define MULIB_NTRIPLES_H
#include "mulib-rdf-text.h"
#ifdef __cplusplus
extern "C" {
#endif
int mulib_ntriples_parse(const char *text,size_t length,mulib_rdf_statement_fn statement,mulib_rdf_prefix_fn prefix,void *user,size_t *error_offset);
char *mulib_ntriples_write(const mulib_rdf_statement *statement);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_NTRIPLES) && !defined(MULIB_NTRIPLES_IMPLEMENTED)
#define MULIB_NTRIPLES_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
int mulib_ntriples_parse(const char *t,size_t n,mulib_rdf_statement_fn s,mulib_rdf_prefix_fn p,void *u,size_t *e){return mulib_rdf_text_parse(MULIB_RDF_NTRIPLES,t,n,s,p,u,e);}
char *mulib_ntriples_write(const mulib_rdf_statement *s){return mulib_rdf_text_write(MULIB_RDF_NTRIPLES,s);}
#ifdef __cplusplus
}
#endif
#endif
