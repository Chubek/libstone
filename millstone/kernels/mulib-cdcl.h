/* Bounded conflict-driven clause learning with first-UIP resolution. */
#ifndef MULIB_CDCL_H
#define MULIB_CDCL_H
#include "detail/mulib-distro-core.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {const int *lits;size_t n;} mulib_cdcl_clause;
typedef struct {uint64_t decisions, propagations, conflicts, learned, backjumps;} mulib_cdcl_stats;
static inline size_t mulib_cdcl_var_(int l){return (size_t)(l<0?-l:l)-1;}
static inline int mulib_cdcl_validate_(const mulib_cdcl_clause *cs,size_t m,size_t n){
 if((!cs&&m)||n>INT_MAX)return 0;
 for(size_t i=0;i<m;i++){
  if(!cs[i].lits&&cs[i].n)return 0;
  for(size_t j=0;j<cs[i].n;j++){int l=cs[i].lits[j];if(!l||l==INT_MIN||mulib_cdcl_var_(l)>=n)return 0;}
 }return 1;
}
/* Duplicate literals are treated as one literal. */
static inline int mulib_cdcl_eval_(mulib_cdcl_clause c,const int8_t *a,int *unit){
 int u=0;
 for(size_t j=0;j<c.n;j++){
  int l=c.lits[j],v=a[mulib_cdcl_var_(l)];
  if(v&&((v>0)==(l>0)))return 1;
  if(!v){if(u&&u!=l)return 2;u=l;}
 }
 *unit=u;return u?3:0;
}
static inline int mulib_cdcl_propagate(const mulib_cdcl_clause *c,size_t m,size_t n,int8_t *a){
 if(!a||!mulib_cdcl_validate_(c,m,n))return -1;
 for(size_t i=0;i<n;i++)if(a[i]<-1||a[i]>1)return -1;
 int changed;do{
  changed=0;
  for(size_t i=0;i<m;i++){int u,r=mulib_cdcl_eval_(c[i],a,&u);
   if(!r)return 0;
   if(r==3){a[mulib_cdcl_var_(u)]=(int8_t)(u>0?1:-1);changed=1;}
  }
 }while(changed);return 1;
}
/* n <= 256; max_learned is an explicit allocation/learning cap. Status
 * 1 SAT, 0 UNSAT, 2 resource budget exhausted, -1 bad input, -2 allocation. */
static inline int mulib_cdcl_solve_ex(const mulib_cdcl_clause *c,size_t m,size_t n,
 uint64_t budget,size_t max_learned,int8_t *model,mulib_cdcl_stats *stats){
 if(!model||n>256||!mulib_cdcl_validate_(c,m,n)||m>SIZE_MAX-max_learned||
    max_learned>SIZE_MAX/(sizeof(int)*(n?n:1))||
    m+max_learned>SIZE_MAX/sizeof(mulib_cdcl_clause))return -1;
 mulib_cdcl_stats st={0,0,0,0,0};
 mulib_cdcl_clause *db=(mulib_cdcl_clause *)malloc((m+max_learned+(!m&&!max_learned))*sizeof(*db));
 int *bank=(int *)malloc((max_learned?max_learned:1)*(n?n:1)*sizeof(int));
 if(!db||!bank){free(db);free(bank);return -2;}
 if(m)memcpy(db,c,m*sizeof(*c));
 unsigned level[256]={0},depth=0;size_t why[256],trail[256],nt=0,nc=m;
 int8_t seen[256];int learned[256];int result=2;
 memset(model,0,n);
 while(budget){
  budget--;size_t conflict=SIZE_MAX;int change;
  do{
   change=0;
   for(size_t i=0;i<nc;i++){
    int u,r=mulib_cdcl_eval_(db[i],model,&u);
    if(!r){conflict=i;break;}
    if(r==3){
     size_t v=mulib_cdcl_var_(u);model[v]=(int8_t)(u>0?1:-1);level[v]=depth;why[v]=i;trail[nt++]=v;st.propagations++;change=1;
    }
   }
  }while(change&&conflict==SIZE_MAX);
  if(conflict!=SIZE_MAX){
   st.conflicts++;
   if(!depth){result=0;break;}
   if(nc-m==max_learned)break;
   /* Resolve the conflict with reasons in reverse trail order until one
    * literal at the current decision level remains. */
   memset(seen,0,n);size_t open=0,nl=0,at=nt;size_t reason=conflict,pivot=SIZE_MAX;
   for(;;){
    for(size_t j=0;j<db[reason].n;j++){
     int l=db[reason].lits[j];size_t v=mulib_cdcl_var_(l);
     if(v==pivot||seen[v]||!level[v])continue;
     seen[v]=1;
     if(level[v]==depth)open++;
     else learned[nl++]=l;
    }
    while(at&&!seen[trail[at-1]])at--;
    if(!at||!open){result=-1;goto done;}
    pivot=trail[--at];seen[pivot]=0;open--;
    if(!open){learned[nl++]=model[pivot]>0?-(int)(pivot+1):(int)(pivot+1);break;}
    if(why[pivot]==SIZE_MAX){result=-1;goto done;}
    reason=why[pivot];
   }
   unsigned back=0;
   for(size_t j=0;j+1<nl;j++){unsigned l=level[mulib_cdcl_var_(learned[j])];if(l>back)back=l;}
   int *slot=bank+(nc-m)*(n?n:1);memcpy(slot,learned,nl*sizeof(int));
   db[nc].lits=slot;db[nc++].n=nl;st.learned++;
   if(depth>back+1)st.backjumps++;
   while(nt&&level[trail[nt-1]]>back)model[trail[--nt]]=0;
   depth=back;
  }else{
   size_t v=0;while(v<n&&model[v])v++;
   if(v==n){result=1;break;}
   depth++;model[v]=-1;level[v]=depth;why[v]=SIZE_MAX;trail[nt++]=v;st.decisions++;
  }
 }
done:
 if(stats)*stats=st;
 free(bank);free(db);return result;
}
static inline int mulib_cdcl_solve(const mulib_cdcl_clause *c,size_t m,size_t n,uint64_t budget,int8_t *model){
 /* Preserve the original 24-variable contract while exposing the larger API. */
 if(n>24)return -1;
 return mulib_cdcl_solve_ex(c,m,n,budget,budget<4096?(size_t)budget:4096,model,NULL);
}
#ifdef __cplusplus
}
#endif
#endif
