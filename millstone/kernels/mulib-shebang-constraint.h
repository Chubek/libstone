/* SemVer conjunctions for interpreter selection. */
#ifndef MULIB_SHEBANG_CONSTRAINT_H
#define MULIB_SHEBANG_CONSTRAINT_H
#include "detail/mulib-shebang-core.h"
#include "mulib-semver.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Comma-separated conjunction of =, ==, !=, >=, <=, >, < or bare exact
 * versions. Empty constraint means any version. No caret/tilde/wildcards.
 * Returns OK on match, NOMATCH otherwise, INVALID on malformed input. */
static inline int mulib_shebang_constraint(mulib_shebang_span expr,const char *candidate){
 mulib_semver_full_t have;if(!mulib_semver_parse_full(candidate,&have)||(!expr.p&&expr.n))return MULIB_SBANG_INVALID;
 if(!expr.n)return MULIB_SBANG_OK;
 size_t at=0;int matched=1;
 while(at<expr.n){
  size_t end=at;while(end<expr.n&&expr.p[end]!=',')end++;
  mulib_shebang_span x={expr.p+at,end-at};x=mulib_sbang_trim(x);
  if(!x.n)return MULIB_SBANG_INVALID;
  unsigned op=0; /* 0 eq, 1 ne, 2 gt, 3 ge, 4 lt, 5 le */
  if(x.p[0]=='='||x.p[0]=='!'||x.p[0]=='>'||x.p[0]=='<'){
   char c=x.p[0];x.p++;x.n--;int eq=x.n&&x.p[0]=='=';
   if(eq){x.p++;x.n--;}
   if(c=='!'&&!eq)return MULIB_SBANG_INVALID;
   op=c=='='?0:c=='!'?1:c=='>'?(eq?3:2):(eq?5:4);
  }
  x=mulib_sbang_trim(x);char ver[257];mulib_semver_full_t need;
  if(mulib_sbang_copy(x,ver,sizeof ver)||!mulib_semver_parse_full(ver,&need))return MULIB_SBANG_INVALID;
  int c=mulib_semver_compare_full(have,need);
  int yes=op==0?c==0:op==1?c!=0:op==2?c>0:op==3?c>=0:op==4?c<0:c<=0;
  matched&=yes;
  if(end==expr.n)break;
  at=end+1;if(at==expr.n)return MULIB_SBANG_INVALID;
 }
 return matched?MULIB_SBANG_OK:MULIB_SBANG_NOMATCH;
}
#ifdef __cplusplus
}
#endif
#endif
