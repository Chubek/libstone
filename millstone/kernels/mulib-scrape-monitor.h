/* Exact byte snapshot with a single contiguous change range. */
#ifndef MULIB_SCRAPE_MONITOR_H
#define MULIB_SCRAPE_MONITOR_H
#include "mulib-scrape-documentir.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {char *snapshot;size_t len;uint64_t revision;} mulib_scrape_monitor;
typedef struct {size_t prefix,removed,inserted,suffix;uint64_t revision;} mulib_scrape_change;
static inline void mulib_scrape_monitor_free(mulib_scrape_monitor *m){
    if(m){free(m->snapshot);memset(m,0,sizeof *m);}
}
/* First update (including empty input) creates revision 1. Returns 2 changed,
 * 1 same, 0 error. On error both monitor and change remain unchanged.
 * next may reference the current snapshot, including a subrange of it. */
static inline int mulib_scrape_monitor_update(mulib_scrape_monitor *m,msk_view next,mulib_scrape_change *change){
    if(!m||!change||(!next.p&&next.n)||next.n>=MSK_MAX_BYTES)return 0;
    msk_view old={m->snapshot,m->len};
    if(m->snapshot&&msk_eq(old,next)){
        mulib_scrape_change c={m->len,0,0,0,m->revision};*change=c;return 1;
    }
    if(m->revision==UINT64_MAX)return 0;
    char *s=msk_dup(next);if(!s)return 0;
    size_t p=0,k=0;
    while(p<m->len&&p<next.n&&m->snapshot[p]==s[p])p++;
    while(k<m->len-p&&k<next.n-p&&m->snapshot[m->len-1-k]==s[next.n-1-k])k++;
    mulib_scrape_change c={p,m->len-p-k,next.n-p-k,k,m->revision+1};
    free(m->snapshot);m->snapshot=s;m->len=next.n;m->revision++;*change=c;return 2;
}
static inline int mulib_scrape_monitor_document(mulib_scrape_monitor *m,const mulib_scrape_documentir *d,mulib_scrape_change *change){
    msk_buf b=MSK_ZERO_INIT;
    if(!mulib_scrape_ir_text(d,0,&b)){msk_free(&b);return 0;}
    msk_view text={b.p,b.n};int r=mulib_scrape_monitor_update(m,text,change);msk_free(&b);return r;
}
#ifdef __cplusplus
}
#endif
#endif
