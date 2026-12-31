/* Resolve runtime IDs against an application-owned trusted registry. */
#ifndef MULIB_SHEBANG_REGISTRY_H
#define MULIB_SHEBANG_REGISTRY_H
#include "mulib-shebang-header.h"
#include "mulib-shebang-constraint.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
 const char *name,*version,*path;
 const char *const *fixed_args;size_t fixed_count;
 unsigned modes; /* bitmap 1 << mulib_shebang_mode */
 const char *script_separator; /* e.g. "--" if supported, NULL otherwise */
} mulib_shebang_runtime;
static inline int mulib_shebang_runtime_valid(const mulib_shebang_runtime *r){
 if(!r||!r->name||!r->version||!mulib_sbang_abspath(r->path)||!r->modes||(r->modes&~7u)||
    r->fixed_count>MULIB_SHEBANG_MAX_ARGS||(!r->fixed_args&&r->fixed_count))return 0;
 mulib_shebang_span name={r->name,strlen(r->name)};mulib_semver_full_t ver;
 if(!mulib_sbang_name(name)||!mulib_semver_parse_full(r->version,&ver))return 0;
 for(size_t i=0;i<r->fixed_count;i++)if(!r->fixed_args[i])return 0;
 return !r->script_separator||*r->script_separator;
}
/* Highest matching SemVer wins. Equal highest precedence is ambiguous.
 * No PATH lookup or untrusted interpreter path is ever accepted. */
static inline int mulib_shebang_resolve(const mulib_shebang_header *h,const mulib_shebang_runtime *r,size_t n,size_t *out){
 if(!h||(!r&&n)||!out||!mulib_sbang_name(h->runtime)||(unsigned)h->mode>2)return MULIB_SBANG_INVALID;
 if(mulib_shebang_constraint(h->version,"0.0.0")==MULIB_SBANG_INVALID)return MULIB_SBANG_INVALID;
 size_t best=SIZE_MAX;int tie=0;mulib_semver_full_t highest;
 for(size_t i=0;i<n;i++){
  if(!mulib_shebang_runtime_valid(r+i))return MULIB_SBANG_INVALID;
  if(!mulib_sbang_eq(h->runtime,r[i].name)||!(r[i].modes&(1u<<h->mode)))continue;
  int rc=mulib_shebang_constraint(h->version,r[i].version);if(rc==MULIB_SBANG_INVALID)return rc;
  if(rc)continue;
  mulib_semver_full_t v;if(!mulib_semver_parse_full(r[i].version,&v))return MULIB_SBANG_INVALID;
  int c=best==SIZE_MAX?1:mulib_semver_compare_full(v,highest);
  if(c>0){best=i;highest=v;tie=0;}else if(!c)tie=1;
 }
 if(best==SIZE_MAX)return MULIB_SBANG_NOMATCH;
 if(tie)return MULIB_SBANG_AMBIGUOUS;
 *out=best;return MULIB_SBANG_OK;
}
#ifdef __cplusplus
}
#endif
#endif
