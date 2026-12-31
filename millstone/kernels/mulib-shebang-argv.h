/* Construct exact interpreter argv without shell expansion. */
#ifndef MULIB_SHEBANG_ARGV_H
#define MULIB_SHEBANG_ARGV_H
#include "mulib-shebang-registry.h"
#include "mulib-shebang-policy.h"
#include "mulib-shebang-split.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Normalize binfmt_misc invocation layout. Original argv[0] is retained as
 * data only when P was registered. O's file argument remains opaque. */
typedef struct {const char *script,*original_argv0;const char *const *user;size_t count;} mulib_shebang_invocation;
static inline int mulib_shebang_invocation_parse(const char *const *argv,size_t argc,int preserve,mulib_shebang_invocation *out){
 size_t off=preserve?3:2;
 if(!argv||!out||argc<off)return MULIB_SBANG_INVALID;
 for(size_t i=0;i<argc;i++)if(!argv[i])return MULIB_SBANG_INVALID;
 if(!*argv[1])return MULIB_SBANG_INVALID;
 mulib_shebang_invocation v={argv[1],preserve?argv[2]:NULL,argv+off,argc-off};*out=v;return 0;
}
/* Fixed host arguments precede approved script-header options; separator
 * then absolute script path, then original user arguments. Never treats
 * original argv[0] as options. All pointers borrowed from inputs/scratch. */
static inline int mulib_shebang_make_argv(const mulib_shebang_runtime *r,const mulib_shebang_header *h,
 const mulib_shebang_policy *policy,const mulib_shebang_invocation *inv,char *scratch,size_t cap,
 const char **argv,size_t slots,size_t *argc){
 if(!mulib_shebang_runtime_valid(r)||!h||!policy||!inv||!mulib_sbang_abspath(inv->script)||
    (!inv->user&&inv->count)||!scratch||!argv||!argc)return MULIB_SBANG_INVALID;
 const char *extra[MULIB_SHEBANG_MAX_ARGS+1];size_t ne=0;
 if(h->args.n){int rc=mulib_shebang_split(h->args,scratch,cap,extra,MULIB_SHEBANG_MAX_ARGS+1,&ne);if(rc)return rc;}
 if(ne&&(!policy->allow_args||policy->allow_args(policy->arg_context,extra,ne)!=1))return MULIB_SBANG_DENIED;
 size_t overhead=3+r->fixed_count+ne+!!r->script_separator;
 if(slots<overhead||inv->count>slots-overhead)return MULIB_SBANG_LIMIT;
 for(size_t i=0;i<inv->count;i++)if(!inv->user[i])return MULIB_SBANG_INVALID;
 size_t k=0;argv[k++]=r->path;
 for(size_t i=0;i<r->fixed_count;i++)argv[k++]=r->fixed_args[i];
 for(size_t i=0;i<ne;i++)argv[k++]=extra[i];
 if(r->script_separator)argv[k++]=r->script_separator;
 argv[k++]=inv->script;
 for(size_t i=0;i<inv->count;i++)argv[k++]=inv->user[i];
 argv[k]=NULL;*argc=k;return 0;
}
#ifdef __cplusplus
}
#endif
#endif
