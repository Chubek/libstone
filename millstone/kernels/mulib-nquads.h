/** @file mulib-nquads.h Convenience API for the RDF text profile. */
#ifndef MULIB_NQUADS_H
#define MULIB_NQUADS_H
#include "mulib-rdf-text.h"
#ifdef __cplusplus
extern "C" {
#endif
int mulib_nquads_parse(const char *text,size_t length,mulib_rdf_statement_fn statement,mulib_rdf_prefix_fn prefix,void *user,size_t *error_offset);
char *mulib_nquads_write(const mulib_rdf_statement *statement);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_NQUADS) && !defined(MULIB_NQUADS_IMPLEMENTED)
#define MULIB_NQUADS_IMPLEMENTED
#ifdef __cplusplus
extern "C" {
#endif
int mulib_nquads_parse(const char *t,size_t n,mulib_rdf_statement_fn s,mulib_rdf_prefix_fn p,void *u,size_t *e){return mulib_rdf_text_parse(MULIB_RDF_NQUADS,t,n,s,p,u,e);}
char *mulib_nquads_write(const mulib_rdf_statement *s){return mulib_rdf_text_write(MULIB_RDF_NQUADS,s);}
#ifdef __cplusplus
}
#endif
#endif
